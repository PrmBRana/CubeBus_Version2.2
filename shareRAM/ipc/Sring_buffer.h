#ifndef __SRING_BUFFER_H
#define __SRING_BUFFER_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

/*
 * STM32WL55 SHARED SRAM2 RING BUFFERS
 * CPU1 = Cortex-M4 (NuttX OBC), CPU2 = Cortex-M0+ (Radio)
 *
 *   0x20008300: Ring TX  (M4 -> M0+)  beacon id + 5 scaled int16
 *   0x20008500: Ring RX  (M0+ -> M4)  ground commands
 *   0x20008900: Radio event log (M0+ -> M4)
 */

/* ------------------------------------------------------------
 * Ring TX: M4 -> M0+ (beacon id + 5 scaled integers per packet)
 *
 *   Beacon 1 (id = 1): batt V x100, solar V x100, ant temp x10,
 *                      batt temp x10, BPB temp x10
 *   Beacon 2 (id = 2): 3V3 I x100, solar I x100, batt I x100,
 *                      flag1, flag2
 * ------------------------------------------------------------ */
#define IPC_RING_TX_BASE      0x20008300UL
#define RING_TX_MAGIC         0x54585242UL  /* "TXRB" */
#define RING_TX_DEPTH         8U            /* holds DEPTH-1 packets */
#define TELEM_VALUE_COUNT     5U

#define TELEM_ID_B1           1U
#define TELEM_ID_B2           2U
#define TELEM_ID_B2_EXT       3U            /* data[0] = watch_dog_reset_counter */

struct tx_packet_s
{
  int16_t  data[TELEM_VALUE_COUNT];   /* 5 scaled integers */
  uint16_t id;                        /* beacon id: 1 = B1, 2 = B2 */
  uint16_t seq;                       /* increments on every update call */
  uint16_t crc16;                     /* CRC-16 over all bytes before it */
};

_Static_assert(sizeof(struct tx_packet_s) == 16, "tx_packet_s size");

struct shared_ring_tx
{
  volatile uint32_t magic;
  volatile uint32_t write_index;      /* written by M4 only */
  volatile uint32_t read_index;       /* written by M0+ only */
  struct tx_packet_s slots[RING_TX_DEPTH];
};

#define SHARED_RING_TX \
  ((volatile struct shared_ring_tx *)IPC_RING_TX_BASE)

/* float -> scaled int16, rounded and clamped (safe for negatives) */
static inline int16_t telem_to_i16(float v, float scale)
{
  float x = v * scale;
  x += (x >= 0.0f) ? 0.5f : -0.5f;
  if (x > 32767.0f)  x = 32767.0f;
  if (x < -32768.0f) x = -32768.0f;
  return (int16_t)x;
}

/* ------------------------------------------------------------
 * Ring RX: M0+ -> M4 (ground commands)
 * ------------------------------------------------------------ */
#define IPC_RING_RX_BASE      0x20008500UL
#define RING_RX_MAGIC         0x52585242UL  /* "RXRB" */
#define RING_RX_DEPTH         4U
#define CMD_PAYLOAD_LEN       13U

#define CMD_TYPE_HK           0x01
#define CMD_TYPE_ADCS         0x03
#define CMD_TYPE_CAMERA       0x04
#define CMD_TYPE_EPDM         0x05

struct rx_command_s
{
  uint8_t  len;
  uint8_t  cmd[CMD_PAYLOAD_LEN];
  uint16_t crc16;
};

struct shared_ring_rx
{
  volatile uint32_t magic;
  volatile uint32_t write_index;      /* written by M0+ only */
  volatile uint32_t read_index;       /* written by M4 only */
  struct rx_command_s slots[RING_RX_DEPTH];
};

#define SHARED_RING_RX \
  ((volatile struct shared_ring_rx *)IPC_RING_RX_BASE)

/* ------------------------------------------------------------
 * Shared Satellite Status (M0+ <-> M4)
 * Located at 0x20008200 in shared SRAM2
 * ------------------------------------------------------------ */
#define IPC_SHARED_STATUS_BASE 0x20008200UL
#define SHARED_STATUS_MAGIC    0x53544154UL /* "STAT" */

#define SAT_POWER_MODE_NORMAL    0U  /* V_bat > 3.66 V (recover >= 3.68 V) */
#define SAT_POWER_MODE_SAFE      1U  /* 3.48 V <= V_bat <= 3.66 V (recover from CRIT >= 3.50 V) */
#define SAT_POWER_MODE_CRITICAL  2U  /* V_bat < 3.48 V */

struct shared_status_s
{
  volatile uint32_t magic;
  volatile uint32_t downlink_active; /* 1 = M0+ RF TX active; M4 pauses heavy workload */
  volatile uint32_t m4_paused;       /* 1 = M4 confirmed paused */
  volatile uint32_t power_mode;      /* SAT_POWER_MODE_* */
  volatile uint32_t batt_mv;         /* Total battery voltage in mV */
};

#define SHARED_STATUS \
  ((volatile struct shared_status_s *)IPC_SHARED_STATUS_BASE)

static inline void sat_set_downlink_active(bool active)
{
  if (SHARED_STATUS->magic != SHARED_STATUS_MAGIC)
    {
      SHARED_STATUS->m4_paused = 0U;
      SHARED_STATUS->power_mode = SAT_POWER_MODE_NORMAL;
      SHARED_STATUS->batt_mv = 0U;
    }
  SHARED_STATUS->magic = SHARED_STATUS_MAGIC;
  SHARED_STATUS->downlink_active = active ? 1U : 0U;
  __asm__ volatile ("dmb" ::: "memory");
}

static inline bool sat_is_downlink_active(void)
{
  if (SHARED_STATUS->magic == SHARED_STATUS_MAGIC)
    {
      return (SHARED_STATUS->downlink_active != 0U);
    }
  return false;
}

static inline void sat_set_power_mode(uint32_t mode, uint32_t batt_mv)
{
  if (SHARED_STATUS->magic != SHARED_STATUS_MAGIC)
    {
      SHARED_STATUS->downlink_active = 0U;
      SHARED_STATUS->m4_paused = 0U;
    }
  SHARED_STATUS->magic = SHARED_STATUS_MAGIC;
  SHARED_STATUS->power_mode = mode;
  SHARED_STATUS->batt_mv = batt_mv;
  __asm__ volatile ("dmb" ::: "memory");
}

static inline uint32_t sat_get_power_mode(void)
{
  if (SHARED_STATUS->magic == SHARED_STATUS_MAGIC &&
      SHARED_STATUS->power_mode <= SAT_POWER_MODE_CRITICAL)
    {
      return SHARED_STATUS->power_mode;
    }
  return SAT_POWER_MODE_NORMAL;
}

static inline uint32_t sat_get_batt_mv(void)
{
  if (SHARED_STATUS->magic == SHARED_STATUS_MAGIC)
    {
      return SHARED_STATUS->batt_mv;
    }
  return 0U;
}

/* ------------------------------------------------------------
 * IPCC doorbells
 * ------------------------------------------------------------ */
#ifndef IPCC_BASE
#  define IPCC_BASE           0x58000C00UL
#endif
#define IPCC_C1SCR_OFFSET     0x0008UL
#define IPCC_C1TOC2SR_OFFSET  0x000CUL
#define IPCC_C2SCR_OFFSET     0x0018UL
#define IPCC_C2TOC1SR_OFFSET  0x001CUL

#define IPCC_C1SCR     (*(volatile uint32_t *)(IPCC_BASE + IPCC_C1SCR_OFFSET))
#define IPCC_C1TOC2SR  (*(volatile uint32_t *)(IPCC_BASE + IPCC_C1TOC2SR_OFFSET))
#define IPCC_C2SCR     (*(volatile uint32_t *)(IPCC_BASE + IPCC_C2SCR_OFFSET))
#define IPCC_C2TOC1SR  (*(volatile uint32_t *)(IPCC_BASE + IPCC_C2TOC1SR_OFFSET))

#define IPCC_CH_HANDSHAKE     1U
#define IPCC_CH_BEACON        2U  /* M4 -> M0+ : TX ring notify */
#define IPCC_CH_COMMAND       3U  /* M0+ -> M4 : RX ring notify */
#define IPCC_CH_FLASH         4U  /* bidirectional: flash download */

#define IPCC_RX_BIT(ch)       (1UL << ((ch) - 1U))
#define IPCC_TX_BIT(ch)       (1UL << (((ch) - 1U) + 16U))

static inline void ipcc_m4_send(uint32_t ch)
{
  IPCC_C1SCR = IPCC_TX_BIT(ch);
  __asm__ volatile ("dmb" ::: "memory");
}

static inline bool ipcc_m4_received(uint32_t ch)
{
  return (IPCC_C2TOC1SR & IPCC_RX_BIT(ch)) != 0U;
}

static inline void ipcc_m4_clear(uint32_t ch)
{
  IPCC_C1SCR = IPCC_RX_BIT(ch);
  __asm__ volatile ("dmb" ::: "memory");
}

static inline void ipcc_m0_send(uint32_t ch)
{
  IPCC_C2SCR = IPCC_TX_BIT(ch);
  __asm__ volatile ("dmb" ::: "memory");
}

static inline bool ipcc_m0_received(uint32_t ch)
{
  return (IPCC_C1TOC2SR & IPCC_RX_BIT(ch)) != 0U;
}

static inline void ipcc_m0_clear(uint32_t ch)
{
  IPCC_C2SCR = IPCC_RX_BIT(ch);
  __asm__ volatile ("dmb" ::: "memory");
}

/* ------------------------------------------------------------
 * Radio event log (M0+ -> M4)
 * ------------------------------------------------------------ */
#define IPC_RADIO_LOG_BASE    0x20008600UL
#define RADIO_LOG_MAGIC       0x524C4F47UL  /* "RLOG" */
#define RADIO_LOG_DEPTH       4U
#define RADIO_LOG_TEXT_MAX    88U

#define RADIO_EVT_CW          0x01
#define RADIO_EVT_B1          0x02
#define RADIO_EVT_B2          0x03
#define RADIO_EVT_RX_CMD      0x04
#define RADIO_EVT_TX_ACK      0x05
#define RADIO_EVT_TX_NACK     0x06
#define RADIO_EVT_INFO        0x07

struct radio_log_msg_s
{
  uint32_t timestamp_ms;
  uint8_t  event_type;
  char     text[RADIO_LOG_TEXT_MAX];
};

struct shared_radio_log_s
{
  volatile uint32_t magic;
  volatile uint32_t write_index;      /* written by M0+ only */
  volatile uint32_t read_index;       /* written by M4 only */
  struct radio_log_msg_s slots[RADIO_LOG_DEPTH];
};

#define SHARED_RADIO_LOG \
  ((volatile struct shared_radio_log_s *)IPC_RADIO_LOG_BASE)

/* ------------------------------------------------------------
 * Flash Download IPC  (M0+ <-> M4 bidirectional)
 *
 * M0+ -> M4 : Flash Read Request
 *   Located at 0x20008800
 *   M0+ writes start_addr + num_chunks, signals IPCC_CH_FLASH
 *   M4 reads NOR flash and fills the Flash Data ring.
 *
 * M4 -> M0+ : Flash Data Chunks
 *   Located at 0x20008840
 *   Each slot holds 128 bytes of raw flash data + metadata.
 * ------------------------------------------------------------ */

#define FLASH_DATA_LEN        128U          /* bytes of raw flash per packet */

/* M0+ -> M4: one-shot flash read request */
struct flash_req_s
{
  uint32_t start_addr;   /* byte address in NOR flash */
  uint16_t num_chunks;   /* how many FLASH_DATA_LEN chunks to read */
  uint16_t seq;          /* request sequence number */
  uint32_t magic;        /* 0xFLSH = 0x464C5348 */
};

#define IPC_FLASH_REQ_BASE    0x20008800UL
#define FLASH_REQ_MAGIC       0x464C5348UL  /* "FLSH" */

#define SHARED_FLASH_REQ \
  ((volatile struct flash_req_s *)IPC_FLASH_REQ_BASE)

/* M0+ -> M4: Digipeater message buffer (up to 128 bytes, strictly after SHARED_STATUS @ 0x20008200) */
#define IPC_DPM_MSG_BASE      0x20008220UL
#define DPM_MSG_MAGIC         0x44504D31UL  /* "DPM1" */
#define DPM_MSG_MAX_LEN       128U

struct dpm_msg_ipc_s
{
  uint32_t magic;
  uint16_t len;
  uint16_t seq;
  uint8_t  data[DPM_MSG_MAX_LEN];
};

#define SHARED_DPM_MSG \
  ((volatile struct dpm_msg_ipc_s *)IPC_DPM_MSG_BASE)

/* M4 -> M0+: ring of flash data chunks */
#define IPC_FLASH_DATA_BASE   0x20008840UL
#define FLASH_DATA_MAGIC      0x46445442UL  /* "FDTB" */
#define FLASH_DATA_DEPTH      12U           /* ring depth: holds 11 ready chunks */

struct flash_chunk_s
{
  uint32_t flash_addr;                    /* byte address this chunk was read from */
  uint16_t pkt_idx;                       /* 0-based index in this download session */
  uint16_t total_pkts;                    /* total chunks for this session */
  uint16_t data_len;                      /* valid bytes in data[] (≤ FLASH_DATA_LEN) */
  uint8_t  status;                        /* 0=OK, 1=flash read error, 2=addr OOB */
  uint8_t  _pad;
  uint8_t  data[FLASH_DATA_LEN];
};

_Static_assert(sizeof(struct flash_chunk_s) == (12 + FLASH_DATA_LEN),
               "flash_chunk_s size check");

struct shared_flash_data_s
{
  volatile uint32_t magic;
  volatile uint32_t write_index;          /* written by M4 */
  volatile uint32_t read_index;           /* written by M0+ */
  struct flash_chunk_s slots[FLASH_DATA_DEPTH];
};

#define SHARED_FLASH_DATA \
  ((volatile struct shared_flash_data_s *)IPC_FLASH_DATA_BASE)

/* M0+ helpers */
static inline bool flash_data_empty(void)
{
  volatile struct shared_flash_data_s *r = SHARED_FLASH_DATA;
  return (r->read_index == r->write_index);
}

static inline bool flash_data_read(struct flash_chunk_s *out)
{
  volatile struct shared_flash_data_s *r = SHARED_FLASH_DATA;
  if (r->magic != FLASH_DATA_MAGIC) return false;
  if (r->read_index == r->write_index) return false;
  uint32_t slot = r->read_index % FLASH_DATA_DEPTH;
  *out = r->slots[slot];   /* copy out */
  __asm__ volatile ("dmb" ::: "memory");
  r->read_index++;
  return true;
}

static inline bool flash_data_write(const struct flash_chunk_s *chunk)
{
  volatile struct shared_flash_data_s *r = SHARED_FLASH_DATA;
  if (r->magic != FLASH_DATA_MAGIC) return false;
  uint32_t next = (r->write_index + 1U) % FLASH_DATA_DEPTH;
  if (next == (r->read_index % FLASH_DATA_DEPTH)) return false; /* full */
  r->slots[r->write_index % FLASH_DATA_DEPTH] = *chunk;
  __asm__ volatile ("dmb" ::: "memory");
  r->write_index++;
  return true;
}

/* M0+: send a flash read request to M4 */
static inline void flash_req_send(uint32_t addr, uint16_t nchunks)
{
  volatile struct flash_req_s *req = SHARED_FLASH_REQ;
  req->start_addr  = addr;
  req->num_chunks  = nchunks;
  req->seq++;
  req->magic       = FLASH_REQ_MAGIC;
  __asm__ volatile ("dmb" ::: "memory");
  ipcc_m0_send(IPCC_CH_FLASH);
}

/* ------------------------------------------------------------
 * Public API
 * ------------------------------------------------------------ */
void rb_ipc_init(void);             /* Called by M4 at boot */

/* M4: queue beacon id + 5 scaled integers into TX ring, notify M0+.
 * Returns false if the ring is full or not initialized. */
bool live_telem_update_float(uint16_t beacon_id,
                             int16_t d1, int16_t d2, int16_t d3,
                             int16_t d4, int16_t d5);

/* M0+: drain the ring and return the LATEST valid packet.
 * Returns true and sets *id (1 or 2) if new data; false (*id = 0) if none. */
bool live_telem_get_float(uint16_t *id,
                          int16_t *d1, int16_t *d2, int16_t *d3,
                          int16_t *d4, int16_t *d5);

/* M0+: read one raw packet (false = empty or CRC error; slot is consumed) */
bool rb_tx_read(struct tx_packet_s *pkt);
bool rb_tx_empty(void);
bool rb_tx_full(void);

/* RX ring: commands, M0+ -> M4 */
bool rb_rx_write(const struct rx_command_s *cmd);
bool rb_rx_read(struct rx_command_s *cmd);
bool rb_rx_empty(void);
bool rb_rx_full(void);

/* Radio log */
void radio_log_init(void);
bool radio_log_write(uint8_t event_type, const char *msg);
bool radio_log_read(struct radio_log_msg_s *msg);
bool radio_log_empty(void);

#endif /* __SRING_BUFFER_H */