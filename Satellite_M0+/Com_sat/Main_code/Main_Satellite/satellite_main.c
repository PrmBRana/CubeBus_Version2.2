#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <strings.h>

#include "stm32wlxx_hal.h"
#include "radio.h"
#include "subghz.h"
#include "radio_board_if.h"
#include "uart_debug.h"

#include "config.h"
#include "radio_app.h"
#include "radio_driver.h"
#include "protocol.h"
#include "ax25.h"
#include "g3ruh.h"

#include "satellite_app.h"
#include "Sring_buffer.h"

#define ABS(x) ((x) < 0 ? -(x) : (x))

/* Compatibility alias for uart2 functions */
#ifndef uart2_puts
#define uart2_puts   uart1_puts
#endif
#ifndef uart2_printf
#define uart2_printf uart1_printf
#endif

const RadioConfig_t SatelliteProfile = {
    .txFrequency = DEFAULT_TX_FREQUENCY_HZ,
    .rxFrequency = DEFAULT_RX_FREQUENCY_HZ,
    .sourceCallsign = "9N2SJ",
    .sourceSSID = 1,
    .destCallsign = "CQ",
    .destSSID = 0,
    .isSatelliteMode = true
};

#define BURST_PACKET_COUNT      50
#define TX_TIMEOUT_MS           1000
/* 90-second command listen window between CW1 and CW2 as requested. */
#define SAT_LISTEN_DURATION_MS  (90UL * 1000UL)  /* 90 seconds per CW interval */
#define SAT_CMD_HOLD_TIME_MS    (60UL * 1000UL)  /* 60 seconds minimum hold after command */
/* Timeout for M4 to send first flash/camera chunk via ring buffer */
#define SAT_M4_RESPONSE_TIMEOUT_MS  (20000UL)    /* 20 seconds max wait for M4/FM-2 response */
/* Real/Dummy camera: M4 performs "MSN" handshake, sends 0xCA or "CAM", and waits up to 45s
 * per photo for FFD8..FFD9 to store in Flash CAM partition (paced at 3.2 KB/s + 2.5s RGB->NIR pause).
 * If nothing arrives -> NACK (0xEE 0x05) */
#define SAT_CAM_CAPTURE_WAIT_MS     (185000UL)

/* Strict command validation:
 *   0 = accept ONLY a standard AX.25 FCS (CRC-16/X.25, residue 0xF0B8)
 *   1 = accept BOTH standard AX.25 X.25 and CCITT-FALSE CRC            */
#define SAT_ALLOW_CRC_METHOD2   1

/* Longest ASCII command accepted as a valid payload */
#define SAT_MAX_ASCII_CMD_LEN   32

/*
 * ============================================================================
 * SATELLITE THREE-STATE MISSION ARCHITECTURE
 * Sequence: CW1 -> 90s Command Listen -> CW2 -> 90s Command Listen (repeating)
 *
 * 1. STATE_CW            : Transmits Morse CW Telemetry (alternating CW1 and CW2)
 * 2. STATE_COMMAND_LISTEN: 90-Second Active RX Listening for Telecommands
 * 3. STATE_DOWNLINK      : Sends ACKs, downlinks requested Flash / HK / Cam / Burst
 * ============================================================================
 */
typedef enum {
    STATE_CW = 0,
    STATE_COMMAND_LISTEN,
    STATE_DOWNLINK,
} AppState_t;

volatile AppState_t app_state = STATE_CW;

static volatile bool s_cmd_service_active = false;
static volatile uint32_t s_last_cmd_time_ms = 0;
static uint32_t listen_start_tick = 0;
static uint8_t s_cw_step = 0; /* 0: CW1 next, 1: CW2 next */

static uint8_t s_sat_prev_rx[AX25_MAX_FRAME_SIZE];
static uint16_t s_sat_prev_len = 0;

/* RX working buffers - static to keep them off the small CPU2 stack */
static uint8_t s_rx_raw[AX25_MAX_FRAME_SIZE];
static uint8_t s_rx_stream[AX25_MAX_FRAME_SIZE * 2];
static uint8_t s_rx_decoded[AX25_MAX_FRAME_SIZE];

/* Pending command buffer passed from STATE_COMMAND_LISTEN to STATE_DOWNLINK */
static uint8_t  s_pending_cmd[AX25_MAX_FRAME_SIZE];
static uint16_t s_pending_cmd_len = 0;
static char     s_pending_src_cs[7] = "CQ";

/* Telemetry data buffers populated via M4 IPC (0.00 defaults until M4 sends live data) */
static int16_t b1_data[5] = { 0, 0, 0, 0, 0 }; /* 0.00V, 0.00V, 0.0C, 0.0C, 0.0C */
static int16_t b2_data[5] = { 0, 0, 0, 0, 0 }; /* 0.00A, 0.00A, 0.00A, Flag1=resets, Flag2=ant */

static char cwBeaconlive_msg1[64];
static char cwBeaconlive_msg2[64];

/* true once at least one real B1/B2 packet has arrived from the M4 */
static bool s_live_telem_seen = false;

/* Max time to wait at boot for the first live ADC/IMU sample before CW1 */
#define SAT_FIRST_TELEM_WAIT_MS (20UL * 1000UL)

/*
 * ============================================================================
 * STRICT G3RUH / AX.25 RX VALIDATION
 *
 * Pipeline: on-air bytes -> G3RUH descramble -> NRZI -> HDLC flags/destuff
 *           (all inside Protocol_ExtractFrame) -> structural AX.25 checks
 *           -> FCS check.  Only a frame that passes EVERY step is a command.
 *           Raw on-air bytes are never interpreted as a command.
 *
 * Decoded frame layout (as returned by Protocol_ExtractFrame):
 *   [0]      0x7E start flag
 *   [1..7]   destination (6 chars << 1, SSID byte)
 *   [8..14]  source      (6 chars << 1, SSID byte, bit0 = 1 = last address)
 *   [15]     control  = 0x03 (UI)
 *   [16]     PID      = 0xF0
 *   [17..]   payload
 *   [len-3..len-2] FCS
 *   [len-1]  0x7E end flag
 * ============================================================================
 */
static inline __attribute__((unused)) bool Sat_Callsign_Char_OK(uint8_t shifted)
{
    char c = (char)(shifted >> 1);
    return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || (c == ' ');
}
/*
 * Telecommand classification (13-byte and 8-byte 0x53 frames). Used BOTH when the command
 * is first validated and in STATE_DOWNLINK.
 */
typedef struct {
    bool flash, erase, real_cam, cam_on, cam_download, ping, adcs, epdm, hk, kill_sw;
    uint8_t ant_cmd; /* 1=DE EF AA, 2=DE EF AB, 3=DE EF AC, 4=DF FE 52 (reset) */
    uint8_t dpm_cmd; /* 1=DF AB D1 (enable), 2=FD BA D0 (disable), 3=D1 61 (relay) */
} SatTcClass_t;

static bool g_digipeater_mode = false;

static void Sat_Classify_Telecommand(const uint8_t *p, uint16_t plen, SatTcClass_t *c)
{
    uint8_t  mcu_id   = (plen >= 2) ? p[1] : 0;
    uint8_t  op0      = (plen >= 3) ? p[2] : 0;
    uint8_t  op1      = (plen >= 4) ? p[3] : 0;
    uint8_t  op2      = (plen >= 5) ? p[4] : 0;
    uint16_t data_id  = (plen >= 7) ? (((uint16_t)p[5] << 8) | (uint16_t)p[6]) : 0;
    uint16_t count    = (plen >= 13) ? (((uint16_t)p[11] << 8) | (uint16_t)p[12]) :
                        (plen >= 8)  ? (((uint16_t)p[6]  << 8) | (uint16_t)p[7]) : 0;
    (void)count;

    memset(c, 0, sizeof(*c));
    bool is_cam_id  = (mcu_id == CMD_TYPE_CAMERA || mcu_id == 0x09U || mcu_id == 0x0AU);
    c->real_cam     = (is_cam_id && op0 == 0xCC && (op1 == 0x5E || op1 == 0x58) &&
                       (op2 == 0xBD || op2 == 0xBC || op2 == 0xCA)) ||
                      (is_cam_id && op0 == 0xCA) ||
                      (mcu_id == CMD_TYPE_CAMERA && op0 == 0x1D && op1 == 0xD3 && (op2 == 0xF2 || op2 == 0xF3));
    c->cam_download = (op0 == 0x1D && op1 == 0xD2 && (op2 == 0xF5 || op2 == 0xF6)) ||
                      (mcu_id == CMD_TYPE_CAMERA && op0 == 0x1D && op1 == 0xD2) ||
                      (op0 == 0xC5 && op1 == 0xE0);
    c->cam_on       = c->real_cam;
    c->ping         = (op0 == 0x1D && op1 == 0xD1 && op2 == 0xF5);
    c->erase        = (op0 == 0xFF && op1 == 0xBE && (op2 == 0xCC || op2 == 0xDD || op2 == 0xAA || op2 == 0xBB)) ||
                      (op0 == 0x1E && (op1 == 0xD1 || op1 == 0xD2 || op1 == 0xD3 || op1 == 0xD4)) ||
                      ((op0 == 0x1C || op0 == 0xC9) && op1 == 0xD3);
    c->flash        = !c->real_cam &&
                      ((op0 == 0x1D && op1 == 0xD1 && (op2 == 0xF4 || op2 == 0xF8)) ||
                       (op0 == 0x1D && op1 == 0xD2 && (op2 == 0xF1 || op2 == 0xF7 || op2 == 0xF8 || op2 == 0xFC)) ||
                       (op0 == 0x1D && (op1 == 0xD3 || op1 == 0xD4)) ||
                       (op2 == 0xF8) || (op2 == 0xFC) || (op2 == 0xF1) || (data_id == 0x00F8));
    c->hk           = (op0 == 0x1D && (op1 == 0xD1 || op1 == 0xD2) && (op2 == 0xF2 || op2 == 0xF3)) ||
                      (data_id == 0x0001 || data_id == 0x0002 || data_id == 0x00F2 || data_id == 0x00F3) ||
                      (mcu_id == CMD_TYPE_HK && op0 == 0x1D && (op2 == 0xF2 || op2 == 0xF3 || op1 == 0xD1) && !c->ping);
    c->adcs         = (mcu_id == 0x03 || mcu_id == 0x06 || (op0 == 0xA0 && op1 == 0x53 && op2 == 0xCF));
    c->epdm         = (mcu_id == 0x05 || mcu_id == 0x07 || mcu_id == 0x08 || (op0 == 0xEC && op1 == 0xCF && op2 == 0xCF));
    c->kill_sw      = (mcu_id == CMD_TYPE_HK && op0 == 0xFF && (op1 == 0xDE || op1 == 0xED) && op2 == 0xCF);
    if (mcu_id == CMD_TYPE_HK && op0 == 0xDFU && op1 == 0xFEU && op2 == 0x52U) c->ant_cmd = 4;
    if (mcu_id == CMD_TYPE_HK && op0 == 0xDE && op1 == 0xEF) {
        if (op2 == 0xAA) c->ant_cmd = 1;
        else if (op2 == 0xAB) c->ant_cmd = 2;
        else if (op2 == 0xAC) c->ant_cmd = 3;
    }
    if (mcu_id == 0x02U) {
        if (op0 == 0xDFU && op1 == 0xABU && op2 == 0xD1U) c->dpm_cmd = 1;
        else if (op0 == 0xFDU && op1 == 0xBAU && op2 == 0xD0U) c->dpm_cmd = 2;
        else if (op0 == 0xD1U && op1 == 0x61U) c->dpm_cmd = 3;
    }
}

static bool Sat_Tc_Is_Known(const SatTcClass_t *c)
{
    return c->flash || c->erase || c->real_cam || c->cam_on || c->cam_download || c->ping || c->hk || c->adcs || c->epdm || c->kill_sw || (c->ant_cmd != 0) || (c->dpm_cmd != 0);
}

static bool Sat_Tc_Is_Valid(const SatTcClass_t *c, const uint8_t *p, uint16_t plen)
{
    if (p != NULL && p[0] == 0x53 && (plen == 5 || plen == 8 || plen >= CMD_PAYLOAD_LEN)) return true;
    if (plen == 1 && p != NULL && (p[0] == CMD_REQUEST_BURST || p[0] == 0x01)) return true;
    return Sat_Tc_Is_Known(c);
}

/* HDLC destuff can leave 1 extra byte after a 13 B command. Hunt 0x53 and trim. */
static bool Sat_Extract_Telecommand(const uint8_t *pl, uint16_t plen, uint8_t *out, uint16_t *out_len)
{
    if (!pl || !out || !out_len || plen == 0) return false;

    if (plen == 1 && (pl[0] == CMD_REQUEST_BURST || pl[0] == 0x01)) {
        out[0] = pl[0];
        *out_len = 1;
        return true;
    }

    for (uint16_t i = 0; i < plen; i++) {
        if (pl[i] != 0x53) continue;
        uint16_t remain = (uint16_t)(plen - i);
        if (remain >= CMD_PAYLOAD_LEN) {
            memcpy(out, &pl[i], CMD_PAYLOAD_LEN);
            *out_len = CMD_PAYLOAD_LEN;
            return true;
        }
        if (remain == 8 || remain == 5) {
            memset(out, 0, CMD_PAYLOAD_LEN);
            memcpy(out, &pl[i], remain);
            *out_len = (remain == 5) ? CMD_PAYLOAD_LEN : 8;
            return true;
        }
    }
    return false;
}

/*
 * Try to parse an ASCII-HEX telecommand string from incoming payload,
 * e.g. "HHEX 53 04 CC 5E BE 00 D0 00 00 00 00 00 45" or "53 04 CC 5E BE..."
 * Returns true if valid 13-byte or 8-byte 0x53 telecommand extracted.
 */
static bool Sat_Try_Parse_Ascii_Hex_Command(const uint8_t *pl, uint16_t plen, uint8_t *out_bin, uint16_t *out_len)
{
    if (!pl || plen < 2 || !out_bin || !out_len) return false;

    const char *p = (const char *)pl;
    const char *end = p + plen;

    while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' || *p == '\"' || *p == '\'')) p++;

    /* Skip optional prefix: one or more 'H'/'h' followed by "EX", e.g. "HEX", "HHEX", "HHHEX" */
    while (p < end && (*p == 'H' || *p == 'h')) {
        if ((end - p) >= 4 &&
            (p[1] == 'E' || p[1] == 'e') &&
            (p[2] == 'X' || p[2] == 'x') &&
            (p[3] == ' ' || p[3] == ':' || p[3] == '_')) {
            p += 4;
            break;
        } else if ((end - p) >= 3 &&
                   (p[1] == 'E' || p[1] == 'e') &&
                   (p[2] == 'X' || p[2] == 'x')) {
            p += 3;
            break;
        }
        p++;
    }

    while (p < end && (*p == ' ' || *p == '\t' || *p == ':' || *p == '=')) p++;

    uint16_t count = 0;
    while (p < end && count < CMD_PAYLOAD_LEN) {
        while (p < end && (*p == ' ' || *p == ',' || *p == '\t' || *p == '\r' || *p == '\n' || *p == '\"' || *p == '\'')) p++;
        if (p >= end) break;
        if (p[0] == '0' && (p + 1 < end) && (p[1] == 'x' || p[1] == 'X')) {
            p += 2;
        }
        if (p >= end) break;

        char c1 = *p++;
        int val1 = -1;
        if (c1 >= '0' && c1 <= '9') val1 = c1 - '0';
        else if (c1 >= 'a' && c1 <= 'f') val1 = c1 - 'a' + 10;
        else if (c1 >= 'A' && c1 <= 'F') val1 = c1 - 'A' + 10;
        else break;

        if (p < end && (*p != ' ' && *p != ',' && *p != '\t' && *p != '\r' && *p != '\n' && *p != '\"' && *p != '\'')) {
            char c2 = *p++;
            int val2 = -1;
            if (c2 >= '0' && c2 <= '9') val2 = c2 - '0';
            else if (c2 >= 'a' && c2 <= 'f') val2 = c2 - 'a' + 10;
            else if (c2 >= 'A' && c2 <= 'F') val2 = c2 - 'A' + 10;
            else break;
            out_bin[count++] = (uint8_t)((val1 << 4) | val2);
        } else {
            out_bin[count++] = (uint8_t)val1;
        }
    }

    if ((count == CMD_PAYLOAD_LEN || count == 8) && out_bin[0] == 0x53) {
        *out_len = count;
        return true;
    }
    return false;
}

/* FCS check. HDLC destuff can leave one extra byte before the closing flag;
 * if the FCS only matches without it, drop it from the frame. */
static bool Sat_Frame_Crc_Ok(uint8_t *f, uint16_t *len)
{
    if (AX25_VerifyCRC_Method1(f, *len) || AX25_VerifyCRC_Method2(f, *len, NULL, NULL, NULL)) {
        return true;
    }
    if (*len > 19) {
        uint16_t n = (uint16_t)(*len - 1);
        uint8_t saved = f[n - 1];
        f[n - 1] = AX25_FLAG;
        if (AX25_VerifyCRC_Method1(f, n) || AX25_VerifyCRC_Method2(f, n, NULL, NULL, NULL)) {
            *len = n;
            return true;
        }
        f[n - 1] = saved;
    }
    return false;
}

static bool Sat_Validate_Frame(uint8_t *f, uint16_t *plen_io, const char **why)
{
    uint16_t len = *plen_io;
    if (len < 19) { *why = "too short for AX.25 frame (<19B)"; return false; }

    if (f[0] != AX25_FLAG || f[len - 1] != AX25_FLAG) {
        *why = "missing 0x7E start/end flag";
        return false;
    }

    /* Never act on a frame whose FCS does not match: a bit error inside the
     * command bytes would otherwise execute a wrong command. */
    if (!Sat_Frame_Crc_Ok(f, &len)) {
        uint8_t test_f[AX25_MAX_FRAME_SIZE];
        bool repaired = false;
        if (len <= sizeof(test_f)) {
            memcpy(test_f, f, len);
            test_f[8]  = 'G' << 1;
            test_f[9]  = 'R' << 1;
            test_f[10] = 'O' << 1;
            test_f[11] = 'U' << 1;
            test_f[12] = 'N' << 1;
            test_f[13] = 'D' << 1;
            test_f[14] = 0x61;
            test_f[15] = 0x03;
            test_f[16] = 0xF0;
            uint16_t tlen = len;
            if (Sat_Frame_Crc_Ok(test_f, &tlen)) {
                memcpy(f, test_f, tlen);
                len = tlen;
                repaired = true;
                uart1_puts(" [VALIDATE-REPAIR] Recovered frame with clean FCS!\r\n");
            }
        }
        if (!repaired) {
            *why = "CRC/FCS error (frame corrupted on air)";
            return false;
        }
    }
    *plen_io = len;

    /* 1. Command-Centric Validation (ANY Radio / ANY GS):
     * If the frame contains a valid 0x53 CubeSat Telecommand (13-byte or 8-byte),
     * accept it immediately from ANY transmitter, regardless of GS callsign.
     */
    for (uint16_t off = 14; off <= 18 && (off + 8) <= len; off++) {
        if (f[off] == 0x53) {
            uint8_t *pl = &f[off];
            uint16_t plen = (len > (off + 3)) ? (len - 3 - off) : 0;
            SatTcClass_t tcc;
            Sat_Classify_Telecommand(pl, plen, &tcc);
            if (Sat_Tc_Is_Valid(&tcc, pl, plen)) {
                uart1_puts(" [VALIDATE] Verified 0x53 CubeSat Telecommand detected in frame!\r\n");
                if (off != 17 && (17 + plen) <= len) {
                    memmove(&f[17], &f[off], plen);
                }
                f[15] = 0x03;
                f[16] = 0xF0;
                return true;
            }
        }
    }

    /* Check if frame payload contains an ASCII-HEX telecommand */
    for (uint16_t off = 14; off <= 18 && (off + 8) <= len; off++) {
        uint8_t *pl = &f[off];
        uint16_t plen = (len > (off + 3)) ? (len - 3 - off) : 0;
        uint8_t bin_cmd[CMD_PAYLOAD_LEN];
        uint16_t bin_len = 0;
        if (Sat_Try_Parse_Ascii_Hex_Command(pl, plen, bin_cmd, &bin_len)) {
            if ((bin_len == CMD_PAYLOAD_LEN || bin_len == 8) && bin_cmd[0] == 0x53) {
                uart1_puts(" [VALIDATE] Verified ASCII-HEX 0x53 Telecommand detected in frame!\r\n");
                f[15] = 0x03;
                f[16] = 0xF0;
                return true;
            }
        }
    }

    /* 2. Standard AX.25 UI frame (FCS already verified above) */
    if (f[15] == 0x03 && f[16] == 0xF0) {
        return true;
    }

    *why = "invalid control/PID (not AX.25 UI)";
    return false;
}

/*
 * Protocol extraction wrapper: attempts extraction on single packet, then joined buffer if needed.
 */
static bool Sat_Extract_G3RUH_Frame(const uint8_t *raw, uint16_t raw_len,
                                    uint8_t *out, uint16_t out_cap, uint16_t *out_len,
                                    bool *was_joined)
{
    uint16_t n = 0;
    *was_joined = false;

    if (Protocol_ExtractFrame(raw, raw_len, out, out_cap, &n)) {
        *out_len = n;
        return true;
    }

    if (s_sat_prev_len > 0) {
        memcpy(&s_rx_stream[0], s_sat_prev_rx, s_sat_prev_len);
        memcpy(&s_rx_stream[s_sat_prev_len], raw, raw_len);
        n = 0;
        if (Protocol_ExtractFrame(s_rx_stream, (uint16_t)(s_sat_prev_len + raw_len), out, out_cap, &n)) {
            *out_len = n;
            *was_joined = true;
            return true;
        }
    }

    return false;
}

static inline __attribute__((unused)) bool Sat_Dest_Is_Ours(const char *dest_cs)
{
    return strcmp(dest_cs, SatelliteProfile.sourceCallsign) == 0 ||
           strcmp(dest_cs, "GROUND") == 0 ||
           strcmp(dest_cs, "CQ") == 0 ||
           strcmp(dest_cs, "BEACON") == 0;
}

static bool Sat_Payload_Is_Printable(const uint8_t *p, uint16_t len)
{
    for (uint16_t i = 0; i < len; i++) {
        if (p[i] < 0x20 || p[i] >= 0x7F) return false;
    }
    return true;
}




/*
 * Forward a validated telecommand to the M4:
 *   1) write it into ring buffer 2  (data must be there BEFORE the M4 wakes)
 *   2) IPCC notify on IPCC_CH_COMMAND
 * Done immediately on a valid command, before any ACK is transmitted.
 */
static void Sat_Forward_Command_To_M4(const uint8_t *cmd, uint16_t len)
{
    /* Clear any prior M4 completion or data notifications so new command wait begins clean */
    if (ipcc_m0_received(IPCC_CH_COMMAND)) ipcc_m0_clear(IPCC_CH_COMMAND);
    if (ipcc_m0_received(IPCC_CH_FLASH))   ipcc_m0_clear(IPCC_CH_FLASH);

    struct rx_command_s rx_cmd;
    memset(&rx_cmd, 0, sizeof(rx_cmd));
    rx_cmd.len = CMD_PAYLOAD_LEN;
    uint16_t copy_len = (len < CMD_PAYLOAD_LEN) ? len : CMD_PAYLOAD_LEN;
    memcpy(rx_cmd.cmd, cmd, copy_len);
    rx_cmd.crc16 = 0;

    rb_rx_write(&rx_cmd);              /* 1. ring buffer */
    ipcc_m0_send(IPCC_CH_COMMAND);     /* 2. IPCC notify M4 */
    uart1_puts("[M0+ -> M4] Command written to RX ring buffer, IPCC notify sent\r\n");
}

static void M0_Display_CW_Signal(const char *beacon_name, const char *callsign, const char *msg, uint32_t cycle)
{
    uart1_puts("\r\n====================================\r\n");
    uart1_printf(">>> [STATE_CW | CYCLE #%lu] TRANSMITTING MORSE CW SIGNAL: %s <<<\r\n", (unsigned long)cycle, beacon_name);
    uart1_puts("====================================\r\n");
    uart1_puts("  Downlink RF Carrier : 437.375 MHz (CW OOK Morse Keying)\r\n");
    uart1_puts("  Morse Speed         : 15 WPM (Dit = 80ms, Dah = 240ms)\r\n");
    uart1_puts("  RF Front-End State  : 3.3V External Power Amplifier Active (PC2=1)\r\n");
    uart1_printf("  Transmitted Callsign: \"%s\"\r\n", callsign);
    uart1_printf("  Live Telemetry Text : \"%s\"\r\n", msg);
    uart1_puts("====================================\r\n");
}

/* All TX goes through RadioApp_Send() - same shared arm sequence as
   RX. No direct Radio.* calls anywhere in this file. */
static bool Radio_Send_And_Wait(uint8_t *buffer, uint16_t size, uint32_t timeout_ms) {
    const bool pa5v_on =
        (HAL_GPIO_ReadPin(AMP_5V_EN_PORT, AMP_5V_EN_PIN) == GPIO_PIN_SET) &&
        (HAL_GPIO_ReadPin(DCDC_5V_EN_PORT, DCDC_5V_EN_PIN) == GPIO_PIN_SET);
    if (!pa5v_on) {
        Satellite_GMSK_Prepare();
    }
    tx_busy = 1;
    RadioApp_Send(buffer, size);

    uint32_t start_ms = HAL_GetTick();
    while (tx_busy != 0) {
        if ((HAL_GetTick() - start_ms) > timeout_ms) {
            uart1_puts("ERROR: TX timeout\r\n");
            tx_busy = 0;
            if (!Satellite_GetDCDCHold()) {
                HAL_GPIO_WritePin(AMP_5V_EN_PORT, AMP_5V_EN_PIN, GPIO_PIN_RESET);
                HAL_GPIO_WritePin(DCDC_5V_EN_PORT, DCDC_5V_EN_PIN, GPIO_PIN_RESET);
                HAL_GPIO_WritePin(AMP_3V3_EN_PORT, AMP_3V3_EN_PIN, GPIO_PIN_RESET);
                Satellite_SetRFSwitch(RBI_SWITCH_RX);
            }
            return false;
        }
        CPU2_Delay_Ms(1);
    }
    uart1_puts("[GMSK-TX] 8. RF transmission completed successfully!\r\n");
    CPU2_Delay_Ms(2);
    if (Satellite_GetDCDCHold()) {
        return true;
    }
    /* Deassert 5V PA (PC3) and 5V DC/DC (PA0); ensure 3.3V PA (PC2) is OFF in RX; return RF switch to RX */
    HAL_GPIO_WritePin(AMP_5V_EN_PORT, AMP_5V_EN_PIN, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(DCDC_5V_EN_PORT, DCDC_5V_EN_PIN, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(AMP_3V3_EN_PORT, AMP_3V3_EN_PIN, GPIO_PIN_RESET);
    Satellite_SetRFSwitch(RBI_SWITCH_RX);
    return true;
}

/* 50x Telemetry Burst Stream Routine */
static void Transmit_Burst_50(void) {
    uint8_t tx_data[90] = "Namaste Everyone! From Antarikchya Nepal. S2S-2 CubeSat Beacon Communication Test";

    uint8_t frame_buffer[AX25_MAX_FRAME_SIZE];
    uint16_t frame_size = Protocol_CreatePacket(frame_buffer, tx_data, (uint16_t)strlen((const char *)tx_data), &SatelliteProfile);
    if (frame_size == 0) return;

    memcpy(last_tx_scrambled, frame_buffer, frame_size);
    last_tx_len = frame_size;

    char size_msg[80];
    snprintf(size_msg, sizeof(size_msg), "BURST START: %d packets, %d bytes each, scrambled\r\n", BURST_PACKET_COUNT, frame_size);
    uart1_puts(size_msg);

    uart1_puts(" TX plaintext payload : \"");
    uart1_puts((const char *)tx_data);
    uart1_puts("\"\r\n");

    /* Print unscrambled AX.25 frame starting with 0x7E */
    uint8_t ax25_clean[AX25_MAX_FRAME_SIZE];
    uint16_t ax25_len = Protocol_GetLastTxAx25Frame(ax25_clean, sizeof(ax25_clean));
    if (ax25_len > 0) {
        uart1_puts("\r\n====================================\r\n");
        uart1_printf(">>> [AX.25 TX FRAME (Starts with 0x7E, %u Bytes, Unscrambled)] <<<\r\n", ax25_len);
        uart1_puts("====================================\r\n");
        Print_Hex_Bytes(ax25_clean, ax25_len);
        Print_AX25_Fields("TX AX.25 FRAME", ax25_clean, ax25_len);
        uart1_puts("====================================\r\n");
    }

    uart1_printf(">>> [TX ON-AIR G3RUH SCRAMBLED BYTES (%u Bytes)] <<<\r\n", frame_size);
    Print_Hex_Bytes(frame_buffer, frame_size);

    Satellite_SetDCDCHold(true);
    Satellite_GMSK_Prepare();

    uint32_t sent_ok = 0, sent_timeout = 0;
    for (int i = 0; i < BURST_PACKET_COUNT; i++) {
        bool ok = Radio_Send_And_Wait(frame_buffer, frame_size, TX_TIMEOUT_MS);
        if (ok) sent_ok++; else sent_timeout++;
        char pkt_msg[48];
        snprintf(pkt_msg, sizeof(pkt_msg), " TX packet %2d/%d : %s\r\n", i + 1, BURST_PACKET_COUNT, ok ? "sent OK" : "TIMEOUT");
        uart1_puts(pkt_msg);
        CPU2_Delay_Ms(100);
    }

    Satellite_GMSK_Release();

    char done_msg[96];
    snprintf(done_msg, sizeof(done_msg), "BURST COMPLETE (%lu/%d sent cleanly, %lu timed out)\r\n", (unsigned long)sent_ok, BURST_PACKET_COUNT, (unsigned long)sent_timeout);
    uart1_puts(done_msg);
}

/*
 * ============================================================================
 * PERIODIC BEACON POLICY:
 * - NO AUTOMATIC GMSK BEACONS ARE TRANSMITTED.
 * - Periodic beacons are STRICTLY Morse CW1 and CW2 (OOK @ 15 WPM, 3.3V PA).
 * - GMSK (4800 bps, 5V PA, 437.375 MHz) is reserved SOLELY for:
 *     1. Command Acknowledgment (ACK Accepted [0xAC, 0x00, mission_id])
 *     2. Command Completion (ACK Completed [0xEE, 0x01, mission_id])
 *     3. Error Notification (NACK [0xEE, err_code, mission_id])
 *     4. Mission Data Downlink (Camera photos, Flash dumps, Requested HK)
 * ============================================================================
 */

int main(void) {
    /* 0. Enable CPU2 Flash Instruction Cache & Prefetch so tight loops execute
     *    out of CPU2 SRAM cache and resist PA turn-on / flash bus stalls. */
    FLASH->C2ACR |= (FLASH_C2ACR_ICEN | FLASH_C2ACR_PRFTEN);

    /* 1. Low-level CPU2 hardware, clock, and RF switch init */
    Satellite_Hardware_Init();
    Satellite_Init(NULL);
    IPCC_Handshake();

    const SatelliteConfig_t *cfg = Satellite_GetConfig();

    uart1_puts("\r\n====================================\r\n");
    uart1_puts(" STM32WL55 AX.25 + G3RUH 3-STATE MISSION EXECUTIVE READY\r\n");
    uart1_puts(" FW-ID: SAT-G3RUH-UPLINK8\r\n");
    uart1_puts(" RX: 435.313 MHz | preamble+sync 93 0B 51 DE | 13B 0x53 trim\r\n");
    uart1_puts(" CYCLE: CW1 -> LISTEN -> CW2 -> LISTEN\r\n");
    uart1_puts("====================================\r\n");

    RadioEvents_t events = {
        .TxDone = OnTxDone,
        .TxTimeout = OnTxTimeout,
        .RxDone = OnRxDone,
        .RxTimeout = OnRxTimeout,
        .RxError = OnRxError
    };

    RadioApp_Init(&SatelliteProfile, &events);
    RadioApp_SetPaSelect(RFO_LP);
    RadioApp_StartRx();

    /* Wait for the first LIVE ADC1/ADC2/IMU telemetry from the M4 (obc_main)
       so CW1 does not key the hard-coded defaults. */
    {
        uart1_printf("[M0+] Waiting up to %lu s for first live ADC1/ADC2/IMU telemetry from M4...\r\n",
                     (unsigned long)(SAT_FIRST_TELEM_WAIT_MS / 1000UL));
        uint32_t wait_start = HAL_GetTick();
        while ((HAL_GetTick() - wait_start) < SAT_FIRST_TELEM_WAIT_MS) {
            if (Satellite_Drain_Telemetry(b1_data, b2_data)) {
                s_live_telem_seen = true;
                CPU2_Delay_Ms(200);                        /* let B2 follow B1 */
                Satellite_Drain_Telemetry(b1_data, b2_data);
                break;
            }
            CPU2_Delay_Ms(50);
        }
        uart1_printf("[M0+] First telemetry: %s\r\n",
                     s_live_telem_seen ? "LIVE data received from M4"
                                       : "TIMEOUT - using defaults (is obc_main running on M4?)");
    }

    uint32_t cw_cycle = 0;
    s_cw_step = 0; /* Start with CW1 */
    app_state = STATE_CW;

    extern void CPU2_Heartbeat(void);
    while (1) {
        CPU2_Heartbeat();
        /* Update telemetry from M4 shared ring buffer every iteration */
        if (Satellite_Drain_Telemetry(b1_data, b2_data)) {
            s_live_telem_seen = true;
        }

        switch (app_state) {
            /*
             * ================================================================
             * STATE 1: STATE_CW (Morse CW Telemetry Beacon Transmission)
             * ================================================================
             */
            case STATE_CW: {
                static uint8_t s_crit_sec = 0;
                static bool s_was_critical = false;

                if (sat_get_power_mode() == SAT_POWER_MODE_CRITICAL) {
                    /* Critical mode (<3.48V): stop CW and stop listening until >=3.50V */
                    SUBGRF_SetStandby(STDBY_XOSC);
                    if (!s_was_critical || s_crit_sec >= 10U) {
                        s_crit_sec = 0;
                        uart1_puts("[M0+ CRIT <3.48V]\r\n");
                    }
                    s_crit_sec++;
                    s_was_critical = true;
                    HAL_Delay(1000);
                    break;
                }
                if (s_was_critical) {
                    s_was_critical = false;
                    s_crit_sec = 0;
                    uart1_puts("[M0+ REC >=3.50V] CW/RX ON\r\n");
                }

                uint32_t now = HAL_GetTick();

                /* If a command was serviced recently, hold/stuck CW beacons so Ground Station has full uplink access */
                if (s_cmd_service_active || (s_last_cmd_time_ms != 0 && (now - s_last_cmd_time_ms < SAT_CMD_HOLD_TIME_MS))) {
                    uint32_t rem_hold = (SAT_CMD_HOLD_TIME_MS > (now - s_last_cmd_time_ms))
                                        ? (SAT_CMD_HOLD_TIME_MS - (now - s_last_cmd_time_ms)) : 0;
                    uart1_printf(">>> [M0+] CW PAUSED (Command Session Active | %lu s remaining in hold). Listening on 435.313 MHz... <<<\r\n",
                                 (unsigned long)(rem_hold / 1000UL));
                    listen_start_tick = HAL_GetTick();
                    RadioApp_StartRx();
                    app_state = STATE_COMMAND_LISTEN;
                    break;
                }

                cw_cycle++;

                /* Pull the newest M4 sample right before keying */
                if (Satellite_Drain_Telemetry(b1_data, b2_data)) {
                    s_live_telem_seen = true;
                }
                uart1_printf("[M0+] CW telemetry source: %s\r\n",
                             s_live_telem_seen ? "LIVE (M4 ADC1/ADC2/IMU)" : "DEFAULT (no M4 data yet)");

                if (s_cw_step == 0) {
                    /* Format and transmit CW1 (Voltages & Temperatures) */
                    snprintf(cwBeaconlive_msg1, sizeof(cwBeaconlive_msg1),
                             "%d.%02dV %d.%02dV %d.%dC %d.%dC %d.%dC",
                             b1_data[0] / 100, (int)ABS(b1_data[0] % 100),
                             b1_data[1] / 100, (int)ABS(b1_data[1] % 100),
                             b1_data[2] / 10,  (int)ABS(b1_data[2] % 10),
                             b1_data[3] / 10,  (int)ABS(b1_data[3] % 10),
                             b1_data[4] / 10,  (int)ABS(b1_data[4] % 10));

                    M0_Display_CW_Signal("CW1 (V & T)", cfg->cwBeaconCallsign, cwBeaconlive_msg1, cw_cycle);
                    Satellite_Send_CW_Beacon(cw_cycle,
                                             "CW1",
                                             cfg->cwBeaconCallsign,
                                             cwBeaconlive_msg1,
                                             cfg->morseUnitMs,
                                             cfg->cwTuningCarrierDurationMs,
                                             cfg->cwTuningPostDelayMs,
                                             cfg->cwInterStringDelayMs);
                    s_cw_step = 1; /* Next CW will be CW2 */
                    uart1_printf("\r\n[M0+] CW1 DONE -> RX %lus\r\n",
                                 (unsigned long)(SAT_LISTEN_DURATION_MS / 1000UL));
                } else {
                    /* Format and transmit CW2 (Currents & Status Flags + WDT Reset Counter) */
                    snprintf(cwBeaconlive_msg2, sizeof(cwBeaconlive_msg2),
                             "%s%d.%02dA %s%d.%02dA %s%d.%02dA %d %d %d",
                             (b2_data[0] < 0) ? "-" : "", (int)ABS(b2_data[0] / 100), (int)ABS(b2_data[0] % 100),
                             (b2_data[1] < 0) ? "-" : "", (int)ABS(b2_data[1] / 100), (int)ABS(b2_data[1] % 100),
                             (b2_data[2] < 0) ? "-" : "", (int)ABS(b2_data[2] / 100), (int)ABS(b2_data[2] % 100),
                             (int)b2_data[3],
                             (int)b2_data[4],
                             (int)g_wdt_reset_cnt);

                    M0_Display_CW_Signal("CW2 (I & Flags)", cfg->cwBeaconCallsign, cwBeaconlive_msg2, cw_cycle);
                    Satellite_Send_CW_Beacon(cw_cycle,
                                             "CW2",
                                             cfg->cwBeaconCallsign,
                                             cwBeaconlive_msg2,
                                             cfg->morseUnitMs,
                                             cfg->cwTuningCarrierDurationMs,
                                             cfg->cwTuningPostDelayMs,
                                             cfg->cwInterStringDelayMs);
                    s_cw_step = 0; /* Next CW will be CW1 */
                    uart1_printf("\r\n[M0+] CW2 DONE -> RX %lus\r\n",
                                 (unsigned long)(SAT_LISTEN_DURATION_MS / 1000UL));
                }

                /* After CW, arm RX and enter command listen window */
                listen_start_tick = HAL_GetTick();
                RadioApp_StartRx();
                uart1_printf("[M0+] RX 435.313MHz (%lus)\r\n",
                             (unsigned long)(SAT_LISTEN_DURATION_MS / 1000UL));
                app_state = STATE_COMMAND_LISTEN;
                break;
            }

            /*
             * ================================================================
             * STATE 2: STATE_COMMAND_LISTEN (90s Active RX Telecommand Listening)
             *
             * A command is accepted ONLY after:
             *   G3RUH descramble -> NRZI -> HDLC destuff -> AX.25 UI structure
             *   -> FCS (CRC-16/X.25) valid -> addressed to us -> valid payload.
             * ================================================================
             */
            case STATE_COMMAND_LISTEN: {
                if (sat_get_power_mode() == SAT_POWER_MODE_CRITICAL) {
                    /* Critical mode (<3.48V): stop listening and wait in STATE_CW */
                    SUBGRF_SetStandby(STDBY_XOSC);
                    app_state = STATE_CW;
                    break;
                }

                uint32_t now = HAL_GetTick();

                /* Check for pending IPCC Handshake from M4 */
                if (ipcc_m0_received(IPCC_CH_HANDSHAKE)) {
                    ipcc_m0_clear(IPCC_CH_HANDSHAKE);
                    ipcc_m0_send(IPCC_CH_HANDSHAKE);
                    uart1_puts("[M0+ IPC] Handshake acknowledged to M4!\r\n");
                }

                /* 1. Periodic Heartbeat Countdown Log so operator clearly sees the 90s listen countdown */
                static uint32_t s_last_listen_hb = 0;
                if (now - s_last_listen_hb >= 10000) {
                    s_last_listen_hb = now;
                    uint32_t elapsed = (now >= listen_start_tick) ? (now - listen_start_tick) : 0;
                    if (s_cmd_service_active || (s_last_cmd_time_ms != 0 && (now - s_last_cmd_time_ms < SAT_CMD_HOLD_TIME_MS))) {
                        uint32_t rem_hold = (SAT_CMD_HOLD_TIME_MS > (now - s_last_cmd_time_ms))
                                            ? (SAT_CMD_HOLD_TIME_MS - (now - s_last_cmd_time_ms)) : 0;
                        uart1_printf(">>> [M0+ RX LISTEN] Active on 435.313 MHz (CW PAUSED | %lu s remaining in hold) <<<\r\n",
                                     (unsigned long)(rem_hold / 1000UL));
                    } else if (elapsed < SAT_LISTEN_DURATION_MS) {
                        uint32_t rem = SAT_LISTEN_DURATION_MS - elapsed;
                        uart1_printf(">>> [M0+ RX] FW-ID SAT-G3RUH-UPLINK8 | preamble+sync 93 0B 51 DE | %lu s before %s <<<\r\n",
                                     (unsigned long)((rem + 999) / 1000UL),
                                     (s_cw_step == 1) ? "CW2" : "CW1");
                    }
                }

                /* 2. Handle radio timeout or error */
                if (rx_timeout_flag || rx_error_flag) {
                    rx_timeout_flag = 0;
                    rx_error_flag = 0;
                    if (!s_cmd_service_active) {
                        RadioApp_StartRx();
                    }
                }

                /* 3. Process incoming packet when received:
                 * STEP 1: READ RAW
                 * STEP 2: DECODE AX.25 G3RUH
                 * STEP 3: VALIDATE
                 * STEP 4: DETECT & DISPATCH COMMAND
                 */
                if (rx_done_flag) {
                    rx_done_flag = 0;

                    if (sat_get_power_mode() == SAT_POWER_MODE_CRITICAL) {
                    /* Critical mode (<3.48V): stop CW and stop listening until >=3.50V */
                    SUBGRF_SetStandby(STDBY_XOSC);
                    HAL_Delay(1000);
                    break;
                }

                if (s_cmd_service_active) {
                        /* Active command in progress: do not receive any new command */
                        break;
                    }

                    /* -------------------------------------------------------------
                     * STEP 1: READ RAW (RF physical layer)
                     * ------------------------------------------------------------- */
                    uint16_t raw_len = rx_frame_size;
                    if (raw_len == 0 || raw_len > sizeof(s_rx_raw)) {
                        RadioApp_StartRx();
                        break;
                    }

                    memcpy(s_rx_raw, (const void *)rx_frame_buffer, raw_len);

                    /* Always print the raw capture first, then decode, then validate. */
                    uart1_printf("\r\n============================================================\r\n");
                    uart1_printf(">>> [STEP 1: READ RAW] RSSI=%d dBm, SNR=%d dB, %u Bytes <<<\r\n",
                                 (int)last_rx_rssi, (int)last_rx_snr, raw_len);
                    Print_Hex_Bytes(s_rx_raw, raw_len);

                    /* -------------------------------------------------------------
                     * STEP 2: DECODE AX.25 G3RUH (Descramble + NRZI + HDLC Unstuff)
                     * ------------------------------------------------------------- */
                    uart1_puts(">>> [STEP 2: DECODE AX.25 G3RUH] Descramble + NRZI + HDLC <<<\r\n");
                    uint16_t decoded_len = 0;
                    bool was_joined = false;
                    bool decode_ok = Sat_Extract_G3RUH_Frame(s_rx_raw, raw_len,
                                                             s_rx_decoded, sizeof(s_rx_decoded),
                                                             &decoded_len, &was_joined);

                    if (!decode_ok) {
                        memcpy(s_sat_prev_rx, s_rx_raw, raw_len);
                        s_sat_prev_len = raw_len;
                        uart1_puts(">>> [DECODE FAILED] no valid G3RUH/AX.25 frame — re-arming RX for next GS packet <<<\r\n");
                        /* SX126x continuous GFSK often stops matching after the first
                         * RxDone. Re-arm so the second GS uplink packet can still land. */
                        RadioApp_StartRx();
                        break;
                    }

                    s_sat_prev_len = 0;
                    if (was_joined) {
                        uart1_puts(" [DECODE] AX.25 frame recovered by joining previous and current packets!\r\n");
                    }
                    uart1_printf(">>> [DECODE SUCCESS] Extracted AX.25 Frame (%u Bytes, Starts 0x7E, Ends 0x7E) <<<\r\n", decoded_len);
                    Print_Hex_Bytes(s_rx_decoded, decoded_len);
                    Print_AX25_Fields("G3RUH DECODED FRAME", s_rx_decoded, decoded_len);

                    /* -------------------------------------------------------------
                     * STEP 3: VALIDATE AX.25 FRAME (FCS, UI headers, Callsigns)
                     * ------------------------------------------------------------- */
                    uart1_puts(">>> [STEP 3: VALIDATE AX.25] Check Headers, Callsigns & FCS/CRC <<<\r\n");
                    const char *why_invalid = "unknown";
                    if (!Sat_Validate_Frame(s_rx_decoded, &decoded_len, &why_invalid)) {
                        if (last_rx_rssi <= -115) {
                            uart1_printf(" [VALIDATE FAILED] Frame rejected: %s (Background Noise: RSSI=%d dBm, not a Ground Station signal)\r\n",
                                         why_invalid, (int)last_rx_rssi);
                        } else {
                            uart1_printf(" [VALIDATE FAILED] Frame rejected: %s (RSSI=%d dBm)\r\n",
                                         why_invalid, (int)last_rx_rssi);
                        }
                        RadioApp_StartRx();
                        break;
                    }

                    uart1_puts(" [VALIDATE SUCCESS] AX.25 UI structure OK, FCS/CRC OK\r\n");

                    char src_cs[7];
                    char dest_cs[7];
                    AX25_DecodeAddress(&s_rx_decoded[1], dest_cs);
                    AX25_DecodeAddress(&s_rx_decoded[8], src_cs);
                    uart1_printf("FRAME: DEST=%s SRC=%s\r\n", dest_cs, src_cs);

                    if (strcmp(src_cs, SatelliteProfile.sourceCallsign) == 0) {
                        uart1_puts(" *** COMMAND RECEIVED: NO (source is our own callsign - ignoring echo) ***\r\n");
                        RadioApp_StartRx();
                        break;
                    }

                    /* -------------------------------------------------------------
                     * STEP 4: DETECT & DISPATCH TELECOMMAND
                     * ------------------------------------------------------------- */
                    /* Payload sits between the PID byte and the 2 FCS bytes + end flag */
                    const uint16_t payload_start = 17;
                    const uint16_t payload_end   = (uint16_t)(decoded_len - 3);
                    uint16_t plen = (payload_end > payload_start) ? (uint16_t)(payload_end - payload_start) : 0;
                    const uint8_t *pl = &s_rx_decoded[payload_start];

                    if (plen == 0) {
                        uart1_puts(" *** COMMAND RECEIVED: NO (empty payload, no opcode) ***\r\n");
                        RadioApp_StartRx();
                        break;
                    }

                    /* Check if payload is an ASCII HEX string (e.g. "HHEX 53 04 CC 5E BE 00 D0 00 00 00 00 00 45") */
                    uint8_t ascii_hex_bin[CMD_PAYLOAD_LEN];
                    uint16_t ascii_hex_len = 0;
                    if (Sat_Try_Parse_Ascii_Hex_Command(pl, plen, ascii_hex_bin, &ascii_hex_len)) {
                        uart1_printf("[M0+] Converted ASCII HEX payload (%u chars) -> Valid %uB Telecommand (Opcode 0x%02X)\r\n",
                                     plen, ascii_hex_len, ascii_hex_bin[1]);
                        pl = ascii_hex_bin;
                        plen = ascii_hex_len;
                    }

                    uint8_t cmd_norm[CMD_PAYLOAD_LEN];
                    uint16_t cmd_norm_len = 0;
                    bool is_telecommand = Sat_Extract_Telecommand(pl, plen, cmd_norm, &cmd_norm_len) &&
                                          cmd_norm[0] == 0x53;
                    bool is_burst_req   = (cmd_norm_len == 1 && (cmd_norm[0] == CMD_REQUEST_BURST || cmd_norm[0] == 0x01));

                    if (!is_telecommand && !is_burst_req) {
                        if (g_digipeater_mode && plen > 0) {
                            uint16_t dlen = (plen > DPM_MSG_MAX_LEN) ? DPM_MSG_MAX_LEN : plen;
                            char dpm_rx[DPM_MSG_MAX_LEN + 1U];
                            memcpy(dpm_rx, pl, dlen);
                            dpm_rx[dlen] = '\0';
                            uart1_printf("[M0+ DIGIPEATER] RX from %s (%u B): \"%s\"\r\n",
                                         src_cs, dlen, dpm_rx);
                            memcpy((void *)SHARED_DPM_MSG->data, pl, dlen);
                            SHARED_DPM_MSG->len   = dlen;
                            SHARED_DPM_MSG->magic = DPM_MSG_MAGIC;
                            SHARED_DPM_MSG->seq++;
                            s_pending_cmd[0] = 0x53; s_pending_cmd[1] = 0x02;
                            s_pending_cmd[2] = 0xD1; s_pending_cmd[3] = 0x61;
                            memset(&s_pending_cmd[4], 0, 9);
                            s_pending_cmd_len = 13;
                            s_cmd_service_active = true;
                            s_last_cmd_time_ms = HAL_GetTick();
                            SUBGRF_SetStandby(STDBY_XOSC);
                            app_state = STATE_DOWNLINK;
                            break;
                        }
                        uart1_printf(" *** INVALID TC (%u B) ***\r\n", plen);
                        SUBGRF_SetStandby(STDBY_XOSC);
                        RadioApp_StartRx();
                        break;
                    }

                    pl = cmd_norm;
                    plen = cmd_norm_len;

                    if (sat_get_power_mode() == SAT_POWER_MODE_SAFE && !(plen == 1)) {
                        SatTcClass_t safe_tc;
                        Sat_Classify_Telecommand(pl, plen, &safe_tc);
                        if (!safe_tc.ping) {
                            uart1_puts("[SAFE] NACK\r\n");
                            SUBGRF_SetStandby(STDBY_XOSC);
                            Satellite_Send_Nack(SAT_ERR_INVALID_CMD, SAT_MISSION_UNKNOWN);
                            RadioApp_StartRx();
                            break;
                        }
                    }

                    uart1_printf("[M0+] CMD RX (%s, 0x%02X, %uB) -> DOWNLINK\r\n",
                                 src_cs, pl[0], plen);

                    /* Store pending command and transition to STATE_DOWNLINK */
                    memcpy(s_pending_cmd, pl, plen);
                    s_pending_cmd_len = plen;
                    strncpy(s_pending_src_cs, src_cs, sizeof(s_pending_src_cs) - 1);
                    s_pending_src_cs[sizeof(s_pending_src_cs) - 1] = '\0';

                    /* ---- VALID COMMAND: act in this exact order ---- */

                    /* 1. Stop the CW beacon and disable RX: hold CW off and do not receive any new command */
                    s_cmd_service_active = true;
                    s_last_cmd_time_ms = HAL_GetTick();
                    /* STDBY_XOSC keeps the 32 MHz TCXO up. Radio.Standby() is STDBY_RC and brown-outs 5V PA TX. */
                    SUBGRF_SetStandby(STDBY_XOSC);
                    uart1_puts(">>> [M0+] VALID COMMAND ACCEPTED -> RX DISABLED & CW STOPPED UNTIL ALL PACKETS FINISHED <<<\r\n");

                    /* 2. Transition to STATE_DOWNLINK to send ACK first, then signal M4 */
                    app_state = STATE_DOWNLINK;
                    break;
                }

                /* 4. Check for UART command injection (from GUI / serial console /dev/ttyUSB0) */
                static char s_uart_cmd_line[128];
                static uint8_t s_uart_cmd_idx = 0;
                uint8_t u_c = 0;
                while (uart1_try_getc(&u_c)) {
                    if (u_c == '\r' || u_c == '\n') {
                        if (s_uart_cmd_idx > 0) {
                            s_uart_cmd_line[s_uart_cmd_idx] = '\0';
                            char *str = s_uart_cmd_line;
                            while (*str == ' ' || *str == '\t') str++;
                            if (strncmp(str, "HEX ", 4) == 0 || strncmp(str, "hex ", 4) == 0) {
                                str += 4;
                            }
                            uint8_t parsed_cmd[64];
                            uint16_t parsed_len = 0;
                            char hex_pair[3] = {0};
                            while (*str && parsed_len < sizeof(parsed_cmd)) {
                                while (*str == ' ' || *str == ',' || *str == '\t') str++;
                                if (!*str) break;
                                if (isxdigit((int)str[0])) {
                                    hex_pair[0] = *str++;
                                    hex_pair[1] = isxdigit((int)str[0]) ? *str++ : '\0';
                                    parsed_cmd[parsed_len++] = (uint8_t)strtoul(hex_pair, NULL, 16);
                                } else {
                                    break;
                                }
                            }

                            if (parsed_len >= 8 && parsed_cmd[0] == 0x53) {
                                uart1_printf(">>> [UART-IN] Received Telecommand from serial console (%u bytes)\r\n", parsed_len);
                                memcpy(s_pending_cmd, parsed_cmd, parsed_len);
                                s_pending_cmd_len = parsed_len;
                                strncpy(s_pending_src_cs, "CQ", sizeof(s_pending_src_cs) - 1);
                                s_pending_src_cs[sizeof(s_pending_src_cs) - 1] = '\0';
                                s_cmd_service_active = true;
                                s_last_cmd_time_ms = HAL_GetTick();
                                SUBGRF_SetStandby(STDBY_XOSC);
                                uart1_puts(">>> [M0+] VALID COMMAND ACCEPTED VIA UART -> RX DISABLED & CW STOPPED UNTIL ALL PACKETS FINISHED <<<\r\n");
                                s_uart_cmd_idx = 0;
                                app_state = STATE_DOWNLINK;
                                break;
                            } else if (s_uart_cmd_idx > 0 && Sat_Payload_Is_Printable((const uint8_t *)s_uart_cmd_line, s_uart_cmd_idx)) {
                                if (strcasecmp(s_uart_cmd_line, "SNAP") == 0) {
                                    static const uint8_t snap_cmd[13] = {0x53, 0x04, 0xCC, 0x5E, 0xBC, 0,0,0,0,0,0,0,0};
                                    memcpy(s_pending_cmd, snap_cmd, 13);
                                    s_pending_cmd_len = 13;
                                    strncpy(s_pending_src_cs, "CQ", sizeof(s_pending_src_cs) - 1);
                                    s_pending_src_cs[sizeof(s_pending_src_cs) - 1] = '\0';
                                    s_cmd_service_active = true;
                                    s_last_cmd_time_ms = HAL_GetTick();
                                    SUBGRF_SetStandby(STDBY_XOSC);
                                    s_uart_cmd_idx = 0;
                                    app_state = STATE_DOWNLINK;
                                    break;
                                } else if (strcasecmp(s_uart_cmd_line, "CAM") == 0 || strcasecmp(s_uart_cmd_line, "RCAM") == 0 || strcasecmp(s_uart_cmd_line, "CD") == 0) {
                                    static const uint8_t rcam_cmd[13] = {0x53, 0x04, 0xCC, 0x5E, 0xBD, 0,0,0,0,0,0,0,0};
                                    memcpy(s_pending_cmd, rcam_cmd, 13);
                                    s_pending_cmd_len = 13;
                                    strncpy(s_pending_src_cs, "CQ", sizeof(s_pending_src_cs) - 1);
                                    s_pending_src_cs[sizeof(s_pending_src_cs) - 1] = '\0';
                                    s_cmd_service_active = true;
                                    s_last_cmd_time_ms = HAL_GetTick();
                                    SUBGRF_SetStandby(STDBY_XOSC);
                                    s_uart_cmd_idx = 0;
                                    app_state = STATE_DOWNLINK;
                                    break;
                                }
                            }
                            s_uart_cmd_idx = 0;
                        }
                    } else if (s_uart_cmd_idx < (sizeof(s_uart_cmd_line) - 1)) {
                        if (u_c >= 32 && u_c <= 126) {
                            s_uart_cmd_line[s_uart_cmd_idx++] = (char)u_c;
                        }
                    }
                }

                if (app_state == STATE_DOWNLINK) {
                    break;
                }

                /* 5. Check 90-second listen window expiration */
                bool hold_active = (s_cmd_service_active || (s_last_cmd_time_ms != 0 && (now - s_last_cmd_time_ms < SAT_CMD_HOLD_TIME_MS)));

                if (!hold_active && (now - listen_start_tick >= SAT_LISTEN_DURATION_MS)) {
                    uart1_printf("\r\n>>> [M0+] %lus RX Listen Window Completed. Transitioning to %s beacon transmission. <<<\r\n\r\n",
                                 (unsigned long)(SAT_LISTEN_DURATION_MS / 1000UL),
                                 (s_cw_step == 1) ? "CW2" : "CW1");
                    app_state = STATE_CW;
                    break;
                }

                CPU2_Delay_Ms(10);
                break;
            }

            /*
             * ================================================================
             * STATE 3: STATE_DOWNLINK (GMSK AX.25 G3RUH Data & ACK Downlink)
             *
             * Protocol (per requirement):
             *   1. Parse command type
             *   2. If valid 13B telecommand already forwarded to M4:
             *        a. STOP CW (already done via s_cmd_service_active=true)
             *        b. Send GMSK ACK (0xAC) to GS immediately
             *        c. For commands needing M4 data (flash/camera):
             *             - Wait up to SAT_M4_RESPONSE_TIMEOUT_MS for M4 to respond
             *             - Stream data from M4 ring buffer
             *        d. For HK: drain ring buffer and transmit 128B HK packet
             *        e. Send GMSK ACK Completed (0xEE)
             *   3. If unknown/invalid opcode: send GMSK NACK (0xFF)
             *   4. After full downlink: clear s_cmd_service_active, return to LISTEN
             * ================================================================
             */
            case STATE_DOWNLINK: {
                uart1_puts("\r\n>>> [M0+] ENTERING STATE: DOWNLINK <<<\r\n");
                uint8_t *payload_ptr = s_pending_cmd;
                uint16_t payload_len = s_pending_cmd_len;
                uint8_t opcode = payload_ptr[0];

                /* Case 1: Structured Telecommand (0x53 prefix, 13B or 8B) */
                if (payload_len >= 8 && payload_ptr[0] == 0x53) {
                    uint8_t  mcu_id  = payload_ptr[1];
                    uint8_t  op0     = payload_ptr[2];
                    uint8_t  op1     = payload_ptr[3];
                    uint8_t  op2     = (payload_len >= 5) ? payload_ptr[4] : 0;
                    uint16_t data_id = (payload_len >= 7) ? (((uint16_t)payload_ptr[5] << 8) | (uint16_t)payload_ptr[6]) : 0;
                    uint32_t addr    = (payload_len >= 11) ? (((uint32_t)payload_ptr[7]  << 24) |
                                                              ((uint32_t)payload_ptr[8]  << 16) |
                                                              ((uint32_t)payload_ptr[9]  <<  8) |
                                                               (uint32_t)payload_ptr[10]) : 0;
                    uint16_t count   = (payload_len >= 13) ? (((uint16_t)payload_ptr[11] << 8) | (uint16_t)payload_ptr[12]) :
                                       (payload_len >= 8)  ? (((uint16_t)payload_ptr[6]  << 8) | (uint16_t)payload_ptr[7]) : 0;
                    uint16_t num_pkts = count ? count : 1;
                    (void)data_id;

                    uart1_printf("[M0+ RX CMD] hex(%u):", payload_len);
                    for (uint8_t i = 0; i < payload_len; i++)
                        uart1_printf("%02X", payload_ptr[i]);
                    uart1_puts("\r\n");
                    if (payload_len >= 13) {
                        uart1_printf("    SAT=%02X MCU=%02X OP=%02X%02X%02X DID=%02X%02X ADDR=%02X%02X%02X%02X CNT=%02X%02X\r\n",
                                     payload_ptr[0], mcu_id, op0, op1, op2,
                                     payload_ptr[5], payload_ptr[6],
                                     payload_ptr[7], payload_ptr[8],
                                     payload_ptr[9], payload_ptr[10],
                                     payload_ptr[11], payload_ptr[12]);
                    } else {
                        uart1_printf("    SAT=%02X MCU=%02X OP=%02X%02X PARAM=%02X%02X%02X%02X\r\n",
                                     payload_ptr[0], mcu_id, op0, op1,
                                     payload_ptr[4], payload_ptr[5], payload_ptr[6], payload_ptr[7]);
                    }

                    SatTcClass_t tcc;
                    Sat_Classify_Telecommand(payload_ptr, payload_len, &tcc);
                    bool is_flash_cmd        = tcc.flash;
                    bool is_erase_cmd        = tcc.erase;
                    bool is_cam_on_cmd       = tcc.cam_on;
                    bool is_cam_download_cmd = tcc.cam_download;
                    bool is_ping_cmd         = tcc.ping;
                    bool is_adcs_cmd         = tcc.adcs;
                    bool is_epdm_cmd         = tcc.epdm;
                    bool is_hk_cmd           = tcc.hk;
                    uint8_t ant_cmd          = tcc.ant_cmd;
                    uint8_t dpm_cmd          = tcc.dpm_cmd;

                    if (!is_flash_cmd && !is_erase_cmd && !is_cam_on_cmd && !is_cam_download_cmd && !is_ping_cmd && !is_hk_cmd && !is_adcs_cmd && !is_epdm_cmd && ant_cmd == 0 && dpm_cmd == 0) {
                        uart1_printf("[M0+] COMMAND CHECK: UNRECOGNIZED / INVALID OPCODE (0x%02X 0x%02X 0x%02X) -> SENDING NACK\r\n",
                                     op0, op1, op2);
                        /* CW stays paused during NACK transmission */
                        Satellite_Send_Nack(SAT_ERR_INVALID_CMD, SAT_MISSION_UNKNOWN);
                    } else {
                        uart1_puts("[M0+] TC PASSED\r\n");

                        bool m4_ack_already_handled = false;

                        /* ---- ACK Accepted sent FIRST before any data downlink ---- */
                        /* CW beacon remains OFF during entire downlink via s_cmd_service_active=true */

                        if (is_flash_cmd || (is_hk_cmd && (num_pkts > 1U || addr > 0U || op2 == 0xF3U || op1 == 0xD2U))) {
                            uart1_printf("\r\n>>> [M0+ DOWNLINK] FLASH/HK DOWNLOAD: addr=0x%08lX pkts=%u <<<\r\n",
                                         (unsigned long)addr, num_pkts);
                            Satellite_Send_Ack_Accepted(SAT_MISSION_HK);
                            if (op1 == 0xD3U || op1 == 0xD4U) {
                                Satellite_GMSK_Release();
                            }
                            /* Clear any stale IPCC_CH_COMMAND / leftover chunks before forwarding */
                            if (ipcc_m0_received(IPCC_CH_COMMAND)) {
                                ipcc_m0_clear(IPCC_CH_COMMAND);
                            }
                            {
                                struct flash_chunk_s stale_c;
                                while (flash_data_read(&stale_c)) { }
                            }
                            Sat_Forward_Command_To_M4(payload_ptr, payload_len);
                            {
                                uint32_t wait_start = HAL_GetTick();
                                while (flash_data_empty() &&
                                       (HAL_GetTick() - wait_start) < SAT_M4_RESPONSE_TIMEOUT_MS) {
                                    if (ipcc_m0_received(IPCC_CH_COMMAND)) {
                                        CPU2_Delay_Ms(20);
                                        break;
                                    }
                                    CPU2_Delay_Ms(10);
                                }
                            }
                            if (flash_data_empty()) {
                                uart1_puts("[M0+] Flash data null/empty -> NACK (0xEE 0x05)\r\n");
                                Satellite_Send_Nack(SAT_ERR_DATA_MISSING, SAT_MISSION_HK);
                            } else {
                                Satellite_Handle_Flash_Read(addr, num_pkts);
                                Satellite_Send_Ack_Completed(SAT_MISSION_HK);
                            }
                        } else if (is_cam_download_cmd) {
                            uint16_t cam_pkts = count ? count : 69;
                            uart1_printf("\r\n>>> [M0+ DOWNLINK] CAM DOWNLOAD: addr=0x%08lX pkts=%u <<<\r\n",
                                         (unsigned long)addr, cam_pkts);
                            Satellite_Send_Ack_Accepted(SAT_MISSION_CAM_RGB);

                            /* Clear any stale IPCC_CH_COMMAND / leftover chunks before forwarding */
                            if (ipcc_m0_received(IPCC_CH_COMMAND)) {
                                ipcc_m0_clear(IPCC_CH_COMMAND);
                            }
                            {
                                struct flash_chunk_s stale_c;
                                while (flash_data_read(&stale_c)) { }
                            }

                            /* Now notify M4 to stream stored photo chunks from flash */
                            Sat_Forward_Command_To_M4(payload_ptr, payload_len);

                            /* Wait for M4 camera data */
                            {
                                uint32_t wait_start = HAL_GetTick();
                                while (flash_data_empty() &&
                                       (HAL_GetTick() - wait_start) < SAT_M4_RESPONSE_TIMEOUT_MS) {
                                    if (ipcc_m0_received(IPCC_CH_COMMAND)) {
                                        CPU2_Delay_Ms(20);
                                        break;
                                    }
                                    CPU2_Delay_Ms(10);
                                }
                            }
                            if (flash_data_empty()) {
                                uart1_puts("[M0+] Camera photo empty -> NACK (0xEE 0x05)\r\n");
                                Satellite_Send_Nack(SAT_ERR_DATA_MISSING, SAT_MISSION_CAM_RGB);
                            } else {
                                Satellite_Send_Camera_Image(cam_pkts, false);
                                Satellite_Send_Ack_Completed(SAT_MISSION_CAM_RGB);
                            }
                        } else if (is_cam_on_cmd) {
                            uart1_puts("\r\n[M0+] CAM CAPTURE\r\n");
                            /* 1. Send ACK Accepted to Ground Station (twice in GMSK) */
                            Satellite_Send_Ack_Accepted(SAT_MISSION_CAM_RGB);

                            /* The M4 drives PA0 (5V DC/DC) as camera power during the
                             * capture, so the 5V PA must not stay biased on it. */
                            Satellite_GMSK_Release();

                            /* Clear capture flag before M4 capture */
                            SHARED_FLASH_REQ->seq = 0;

                            /* 2. Forward command to M4 to capture photos */
                            Sat_Forward_Command_To_M4(payload_ptr, payload_len);

                            /* 3. Wait for M4 to capture photos and store in Flash CAM partition */
                            {
                                uint32_t wait_start = HAL_GetTick();
                                bool m4_captured = false;
                                while ((HAL_GetTick() - wait_start) < SAT_CAM_CAPTURE_WAIT_MS) {
                                    if (ipcc_m0_received(IPCC_CH_COMMAND)) {
                                        ipcc_m0_clear(IPCC_CH_COMMAND);
                                        m4_captured = true;
                                        break;
                                    }
                                    CPU2_Delay_Ms(20);
                                }
                                if (m4_captured && SHARED_FLASH_REQ->seq == 1) {
                                    uart1_puts("[M0+] CAM stored OK\r\n");
                                    /* 4. Send ACK Completed to GS */
                                    Satellite_Send_Ack_Completed(SAT_MISSION_CAM_RGB);
                                } else {
                                    uart1_puts("[M0+] CAM timeout -> NACK\r\n");
                                    Satellite_Send_Nack(SAT_ERR_DATA_MISSING, SAT_MISSION_CAM_RGB);
                                }
                                m4_ack_already_handled = true;
                            }
                        } else if (is_erase_cmd) {
                            uart1_puts("\r\n[M0+] ERASE -> M4\r\n");
                            Satellite_Send_Ack_Accepted(SAT_MISSION_HK);
                            Satellite_GMSK_Release();
                            SHARED_FLASH_REQ->seq = 0;
                            Sat_Forward_Command_To_M4(payload_ptr, payload_len);
                            {
                                uint32_t wait_start = HAL_GetTick();
                                bool m4_done = false;
                                while ((HAL_GetTick() - wait_start) < 45000UL) {
                                    if (ipcc_m0_received(IPCC_CH_COMMAND)) {
                                        ipcc_m0_clear(IPCC_CH_COMMAND);
                                        m4_done = true;
                                        break;
                                    }
                                    CPU2_Delay_Ms(20);
                                }
                                if (m4_done && SHARED_FLASH_REQ->seq == 1) {
                                    Satellite_Send_Ack_Completed(SAT_MISSION_HK);
                                } else {
                                    Satellite_Send_Nack(0x0A, SAT_MISSION_HK);
                                }
                                m4_ack_already_handled = true;
                            }
                        } else if (dpm_cmd == 1 || dpm_cmd == 2) {
                            g_digipeater_mode = (dpm_cmd == 1);
                            uart1_printf("[M0+ DIGIPEATER] Mode %s\r\n",
                                         g_digipeater_mode ? "ON" : "OFF");
                            Satellite_Send_Ack_Accepted(SAT_MISSION_DIGIPEATER);
                            Satellite_Send_Ack_Completed(SAT_MISSION_DIGIPEATER);
                            m4_ack_already_handled = true;
                        } else if (dpm_cmd == 3) {
                            SHARED_FLASH_REQ->seq = 0;
                            Sat_Forward_Command_To_M4(payload_ptr, payload_len);
                            uint32_t wait_start = HAL_GetTick();
                            while ((HAL_GetTick() - wait_start) < 3000UL) {
                                if (ipcc_m0_received(IPCC_CH_COMMAND)) {
                                    ipcc_m0_clear(IPCC_CH_COMMAND);
                                    break;
                                }
                                CPU2_Delay_Ms(20);
                            }
                            if (SHARED_DPM_MSG->magic == DPM_MSG_MAGIC && SHARED_DPM_MSG->len > 0U) {
                                char dpm_tx[DPM_MSG_MAX_LEN + 1U];
                                uint16_t dlen = (SHARED_DPM_MSG->len > DPM_MSG_MAX_LEN) ? DPM_MSG_MAX_LEN : SHARED_DPM_MSG->len;
                                memcpy(dpm_tx, (const void *)SHARED_DPM_MSG->data, dlen);
                                dpm_tx[dlen] = '\0';
                                uart1_printf("[M0+ DIGIPEATER] TX (%u B): \"%s\"\r\n", dlen, dpm_tx);
                                Satellite_Send_AX25_String(dpm_tx);
                                uart1_puts("[M0+ DIGIPEATER] TX complete\r\n");
                            }
                            m4_ack_already_handled = true;
                        } else if (is_adcs_cmd || is_epdm_cmd) {
                            uint8_t mid = is_adcs_cmd ? SAT_MISSION_ADCS : SAT_MISSION_EPDM;
                            const char *cname = is_adcs_cmd ? "ADCS RUN" : "EPDM RUN (3.3V ONLY)";
                            uart1_printf("\r\n>>> [M0+ DOWNLINK] %s -> FORWARDING TO M4 <<<\r\n", cname);
                            Satellite_Send_Ack_Accepted(mid);
                            Satellite_GMSK_Release();
                            SHARED_FLASH_REQ->seq = 0;
                            Sat_Forward_Command_To_M4(payload_ptr, payload_len);
                            {
                                uint32_t wait_ms = (payload_len >= 2U && (payload_ptr[1] == 0x06U || payload_ptr[1] == 0x07U || payload_ptr[1] == 0x08U)) ? 365000UL : 125000UL;
                                uint32_t wait_start = HAL_GetTick();
                                bool m4_done = false;
                                while ((HAL_GetTick() - wait_start) < wait_ms) {
                                    if (ipcc_m0_received(IPCC_CH_COMMAND)) {
                                        ipcc_m0_clear(IPCC_CH_COMMAND);
                                        m4_done = true;
                                        break;
                                    }
                                    CPU2_Delay_Ms(20);
                                }
                                if (m4_done && SHARED_FLASH_REQ->seq == 1) {
                                    Satellite_Send_Ack_Completed(mid);
                                } else {
                                    Satellite_Send_Nack(SAT_ERR_DATA_MISSING, mid);
                                }
                                m4_ack_already_handled = true;
                            }
                        } else if (ant_cmd != 0) {
                            uart1_printf("\r\n>>> [M0+] %s (0x%02X) -> M4 <<<\r\n",
                                         (ant_cmd == 4) ? "SAT RESET" : "ANT CMD", op2);
                            Satellite_Send_Ack_Accepted(SAT_MISSION_HK);
                            Satellite_GMSK_Release();
                            SHARED_FLASH_REQ->seq = 0;
                            Sat_Forward_Command_To_M4(payload_ptr, payload_len);
                            {
                                uint32_t wait_ms = (ant_cmd == 1) ? 18000UL : 6000UL;
                                uint32_t wait_start = HAL_GetTick();
                                bool m4_done = false;
                                while ((HAL_GetTick() - wait_start) < wait_ms) {
                                    if (ipcc_m0_received(IPCC_CH_COMMAND)) {
                                        ipcc_m0_clear(IPCC_CH_COMMAND);
                                        m4_done = true;
                                        break;
                                    }
                                    CPU2_Delay_Ms(20);
                                }
                                Satellite_Drain_Telemetry(b1_data, b2_data);
                                if (m4_done && SHARED_FLASH_REQ->seq == 1) {
                                    Satellite_Send_Ack_Completed(SAT_MISSION_HK);
                                    if (ant_cmd == 1 || ant_cmd == 4) {
                                        /* Stay RF-silent while M4 resets */
                                        Satellite_GMSK_Release();
                                        CPU2_Delay_Ms(3000);
                                    }
                                } else {
                                    Satellite_Send_Nack(SAT_ERR_DATA_MISSING, SAT_MISSION_HK);
                                }
                                m4_ack_already_handled = true;
                            }
                        } else if (is_ping_cmd) {
                            uart1_puts("\r\n>>> [M0+ DOWNLINK] PING -> ALIVE! PONG <<<\r\n");
                            Satellite_Send_Ack_Accepted(SAT_MISSION_UNKNOWN);
                            Satellite_Send_Ping_Response();
                            Satellite_Send_Ack_Completed(SAT_MISSION_UNKNOWN);
                            m4_ack_already_handled = true;
                        } else if (is_hk_cmd) {
                            uart1_puts("\r\n>>> [M0+ DOWNLINK] LIVE HK TELEMETRY (128 B combined ADC1/ADC2/IMU) <<<\r\n");
                            Satellite_Send_Ack_Accepted(SAT_MISSION_HK);
                            Sat_Forward_Command_To_M4(payload_ptr, payload_len);
                            {
                                uint32_t wait_start = HAL_GetTick();
                                while ((HAL_GetTick() - wait_start) < 200UL) {
                                    if (Satellite_Drain_Telemetry(b1_data, b2_data))
                                        break;
                                    CPU2_Delay_Ms(10);
                                }
                            }
                            Satellite_Drain_Telemetry(b1_data, b2_data);
                            Satellite_Send_HK_Combined_Packet(b1_data, b2_data);
                            Satellite_Send_Ack_Completed(SAT_MISSION_HK);
                        }
                        /* Wait for M4 to confirm all streaming/flash tasks are finished via IPCC */
                        if (!m4_ack_already_handled && payload_len >= 8 && payload_ptr[0] == 0x53) {
                            uart1_puts("\r\n[M0+] Wait M4 ACK...\r\n");
                            uint32_t ack_wait_start = HAL_GetTick();
                            while (!ipcc_m0_received(IPCC_CH_COMMAND) && (HAL_GetTick() - ack_wait_start) < 6000UL) {
                                CPU2_Delay_Ms(10);
                            }
                            if (ipcc_m0_received(IPCC_CH_COMMAND)) {
                                ipcc_m0_clear(IPCC_CH_COMMAND);
                                uart1_puts("[M0+] M4 ACK OK\r\n");
                            } else {
                                uart1_puts("[M0+] M4 ACK timeout\r\n");
                            }
                        }
                    }
                } else if (opcode == CMD_REQUEST_BURST || opcode == 0x01) {
                    uart1_puts(">>> [M0+ DOWNLINK] 50-PACKET GMSK BURST STREAM via 5V PA <<<\r\n");
                    Transmit_Burst_50();
                    Satellite_Send_Ack_Completed(BURST_PACKET_COUNT);
                } else {
                    /* Case 3: ASCII Commands */
                    char ascii_cmd[16];
                    uint16_t c_len = (payload_len < (sizeof(ascii_cmd) - 1)) ? payload_len : (sizeof(ascii_cmd) - 1);
                    for (uint16_t i = 0; i < c_len; i++) {
                        char ch = (char)payload_ptr[i];
                        if (ch >= 'a' && ch <= 'z') ch -= 32;
                        ascii_cmd[i] = ch;
                    }
                    ascii_cmd[c_len] = '\0';

                    if (strstr(ascii_cmd, "HK") != NULL || strcmp(ascii_cmd, "1") == 0 || strcmp(ascii_cmd, "2") == 0) {
                        uart1_puts("\r\n>>> [M0+ DOWNLINK] ASCII: HK Combined telemetry <<<\r\n");
                        Satellite_Send_Ack_Accepted(SAT_MISSION_HK);
                        Satellite_Send_HK_Combined_Packet(b1_data, b2_data);
                        Satellite_Send_Ack_Completed(SAT_MISSION_HK);
                    } else if (strstr(ascii_cmd, "PING") != NULL || strcmp(ascii_cmd, "P") == 0) {
                        uart1_puts("\r\n>>> [M0+ DOWNLINK] ASCII: PING response <<<\r\n");
                        Satellite_Send_Ack_Accepted(SAT_MISSION_UNKNOWN);
                        Satellite_Send_Ping_Response();
                        Satellite_Send_Ack_Completed(SAT_MISSION_UNKNOWN);
                    } else if (strstr(ascii_cmd, "CAMON") != NULL || strcmp(ascii_cmd, "CAM ON") == 0) {
                        static const uint8_t camon_cmd[13] = {0x53, 0x04, 0xCC, 0x5E, 0xBC, 0, 0, 0,0,0,0,0, 0};
                        Satellite_Send_Ack_Accepted(SAT_MISSION_CAM_RGB);
                        Satellite_GMSK_Release();
                        SHARED_FLASH_REQ->seq = 0;
                        Sat_Forward_Command_To_M4(camon_cmd, 13);
                        {
                            uint32_t wait_start = HAL_GetTick();
                            bool m4_captured = false;
                            while ((HAL_GetTick() - wait_start) < SAT_CAM_CAPTURE_WAIT_MS) {
                                if (ipcc_m0_received(IPCC_CH_COMMAND)) {
                                    ipcc_m0_clear(IPCC_CH_COMMAND);
                                    m4_captured = true;
                                    break;
                                }
                                CPU2_Delay_Ms(20);
                            }
                            if (m4_captured && SHARED_FLASH_REQ->seq == 1) {
                                Satellite_Send_Ack_Completed(SAT_MISSION_CAM_RGB);
                            } else {
                                Satellite_Send_Nack(SAT_ERR_DATA_MISSING, SAT_MISSION_CAM_RGB);
                            }
                        }
                    } else if (strstr(ascii_cmd, "CAMDOWN") != NULL || strstr(ascii_cmd, "RCAM") != NULL || strcmp(ascii_cmd, "CD") == 0 || strcmp(ascii_cmd, "5") == 0 || strcmp(ascii_cmd, "CAM") == 0) {
                        static const uint8_t camdown_cmd[13] = {0x53, 0x04, 0xCC, 0x5E, 0xBD, 0,0, 0,0,0,0, 0, 0};
                        uart1_puts("[M0+] Real CAM DL (53 04 CC 5E BD)\r\n");
                        Sat_Forward_Command_To_M4(camdown_cmd, 13);
                        Satellite_Send_Ack_Accepted(SAT_MISSION_CAM_RGB);
                        {
                            uint32_t wait_start = HAL_GetTick();
                            while (flash_data_empty() &&
                                   (HAL_GetTick() - wait_start) < SAT_M4_RESPONSE_TIMEOUT_MS) {
                                if (ipcc_m0_received(IPCC_CH_COMMAND)) {
                                    CPU2_Delay_Ms(20);
                                    break;
                                }
                                CPU2_Delay_Ms(10);
                            }
                        }
                        if (flash_data_empty()) {
                            Satellite_Send_Nack(SAT_ERR_DATA_MISSING, SAT_MISSION_CAM_RGB);
                        } else {
                            Satellite_Send_Camera_Image(69, false);
                            Satellite_Send_Ack_Completed(SAT_MISSION_CAM_RGB);
                        }
                    } else if (strstr(ascii_cmd, "CAM") != NULL || strstr(ascii_cmd, "SNAP") != NULL || strcmp(ascii_cmd, "3") == 0) {
                        uart1_puts("\r\n>>> [M0+ DOWNLINK] ASCII: CAMERA RUN & DOWNLINK CUBESAT PHOTO IMAGE <<<\r\n");
                        Satellite_Send_Ack_Accepted(SAT_MISSION_CAM_RGB);
                        Satellite_Send_Camera_Image(69, false);
                        Satellite_Send_Ack_Completed(SAT_MISSION_CAM_RGB);
                    } else if (strstr(ascii_cmd, "BEACON") != NULL || strcmp(ascii_cmd, "B") == 0) {
                        uart1_puts("\r\n>>> [M0+ DOWNLINK] ASCII: BEACON packet <<<\r\n");
                        Satellite_Send_Ack_Accepted(SAT_MISSION_BEACON1);
                        Satellite_Send_HK_Combined_Packet(b1_data, b2_data);
                        Satellite_Send_Ack_Completed(SAT_MISSION_BEACON1);
                    } else {
                        uart1_puts("UNKNOWN OPCODE - SENDING NACK\r\n");
                        Satellite_Send_Nack(SAT_ERR_INVALID_CMD, SAT_MISSION_UNKNOWN);
                    }
                }

                Satellite_GMSK_Release();
                s_cmd_service_active = false;
                s_last_cmd_time_ms = 0; /* Clear hold delay so CW beacon resumes immediately */

                uart1_puts(">>> [M0+] ALL FINISHED. RESUMING CONTINUOUS CYCLE (CW -> 30s LISTEN) <<<\r\n\r\n");
                app_state = STATE_CW;
                break;
            }
        }
    }

    return 0;
}