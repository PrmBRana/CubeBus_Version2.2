/****************************************************************************
 * apps/examples/OBC_main/main.c
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Licensed to the Apache Software Foundation (ASF) under one or more
 * contributor license agreements.  See the NOTICE file distributed with
 * this work for additional information regarding copyright ownership.
 * The ASF licenses this file to you under the Apache License, Version 2.0
 ****************************************************************************/

/****************************************************************************
 * Overview
 *
 *   OBC_main is the On-Board Computer's telemetry producer task.
 *
 *   The M4 CPU uses TWO execution paths:
 *
 *     1. Main OBC thread
 *        - Continuously processes M0+ radio logs
 *        - Processes ground commands
 *        - Handles other OBC tasks
 *
 *     2. Telemetry pthread
 *        - Sleeps for 90 seconds
 *        - Wakes up
 *        - Reads ADC1
 *        - Reads ADC2
 *        - Reads gyroscope
 *        - Reads magnetometer
 *        - Builds Beacon 1 and Beacon 2
 *        - Stores telemetry in local ring buffer
 *        - Updates live telemetry
 *        - Notifies M0+ through IPCC
 *        - Goes back to sleep
 *
 *   This means telemetry acquisition does not block the main OBC loop.
 ****************************************************************************/

/****************************************************************************
 * Included Files
 ****************************************************************************/

#include <nuttx/config.h>
#include <nuttx/arch.h>
#include <nuttx/irq.h>

#include <stdio.h>
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <malloc.h>
#include <string.h>
#include <math.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <semaphore.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <dirent.h>
#include <nuttx/mtd/mtd.h>

#include <nuttx/analog/adc.h>
#include <nuttx/analog/ioctl.h>
#include <nuttx/spi/spi.h>
#include <nuttx/sensors/iam20380.h>
#include <nuttx/sensors/mmc5983ma.h>

#include <telemetry_rb.h>
#include "ring_buffer.h"
#include "Sring_buffer.h"
#include <termios.h>
#include <poll.h>
#include <time.h>

#define CAM_CHUNK_SIZE              128U
#define CAM_NUM_CHUNKS              69U

#include <pthread.h>
#include <sched.h>

#include <arch/board/board.h>

/****************************************************************************
 * Board-specific SPI bus initialization
 ****************************************************************************/

FAR struct spi_dev_s *stm32wl5_spibus_initialize(int bus);

/****************************************************************************
 * Pre-processor Definitions
 ****************************************************************************/

/* ADC device paths and geometry */

#define ADC1_DEVPATH        "/dev/adc0"
#define ADC2_DEVPATH        "/dev/adc1"
#define ADS7953_CHANNELS    16

/* ADS7953 full-scale:
 * Sheet 6 (No OBC v84): REF1 = REF3125-Q1 (2.500V), +VA = MAIN_3.3V -> Range 1 (0..2.500V)
 */

#define ADC_VREF_FULLSCALE  2.500f
#define ADC_MAX_COUNTS      4095.0f

/* ADC1 voltage divider (Sheet 6): R_top = 1.1k, R_bot = 931R -> V_in = V_pin * (2031 / 931) */
#define ADC1_VDIV_SLOPE       ((1100.0f + 931.0f) / 931.0f)
#define ADC_BAT_MON_OFFSET_V  0.04f /* +0.04 V multimeter calibration offset for CH00 */

/* ADC2 shunt current amps (Sheets 1-3): LMP8640-T (Gain = 20 V/V)
 *   - 25mR shunts (SP1-5, MAIN_3V3, 3V3_MSN, 4V, 5V) -> 0.500 V/A (2.0 A/V)
 *   - Two 20mR in parallel = 10mR (UNREG_I, Sheet 2)    -> 0.200 V/A (5.0 A/V)
 */
#define LMP8640_CURR_SLOPE      (1.0f / (20.0f * 0.025f))
#define LMP8640_10M_CURR_SLOPE  (1.0f / (20.0f * 0.010f))

/* ADC2 Hall-effect bidirectional sensors (Sheet 1 U13/U35/U36):
 * ACS722LLCTR-05AB (VCC = 3.3V): V_Q(0A) = 1.650V, Sensitivity = 0.264 V/A
 *   I(A) = (V_pin - 1.650) / 0.264 = V_pin * 3.787879 - 6.2500
 */
#define ACS722_ZERO_V       1.650f
#define ACS722_SENS_V_PER_A 0.264f
#define ACS722_CURR_SLOPE   (1.0f / ACS722_SENS_V_PER_A)
#define ACS722_CURR_OFFSET  (-ACS722_ZERO_V / ACS722_SENS_V_PER_A)

/* NTC parameters (Sheet 6: all 10k pull-ups are tied to REF = 2.500V) */

#define NTC_R_PULLUP        10000.0f
#define NTC_V_SUPPLY        2.500f
#define NTC_R0              10000.0f
#define NTC_BETA            3976.0f   /* GAG10K3976B1: 10 kOhm @ 25C, Beta=3976K */
#define NTC_T0              298.15f

/* Detection thresholds */

#define SOLAR_V_THRESHOLD   0.120f
#define SOLAR_I_THRESHOLD   0.008f
#define IDLE_I_THRESHOLD    0.005f
#define HALL_I_DEADBAND_A   0.020f

/* ============================================================================
 * Watchdog (PB8 always HIGH), 24h Global Reset (PA11), & Satellite Lifetime
 * Flags (dual-stored in Internal WL55 Flash Page 99 + Micron /mnt/imp_flags)
 * ============================================================================ */

#define GLOBAL_RESET_INTERVAL_SEC   86400UL   /* 24 hours */
#define GLOBAL_RESET_GRACE_SEC      60UL      /* max wait if RF TX/CAM busy */
#define GLOBAL_RESET_PULSE_US       500000U   /* 500 ms PA11 HIGH pulse */

/* Internal STM32WL55 Flash Page 99 (0x08031800..0x08031FFF, 2 KB)
 * Protected by wl55jc.ld (CPU1 = 198K) and below CPU2 (0x08032000). */
#define WL55_INT_FLAGS_PAGE         99UL
#define WL55_INT_FLAGS_ADDR         0x08031800UL
#define WL55_INT_FLAGS_PAGE_SIZE    2048UL

#define IMP_FLAGS_DEV               "/dev/imp_flags"
#define IMP_FLAGS_MNT               "/mnt/imp_flags"
#define IMP_FLAGS_FILE              "/mnt/imp_flags/flags.bin"

#define SAT_FLAGS_MAGIC             0x53415446UL  /* "SATF" */
#define SAT_FLAGS_VERSION           1UL

/* Status flag bits stored in sat_lifetime_flags_s.status_flags */
#define SAT_STATUS_BOOT_OK          (1UL << 0)  /* Boot initialization OK */
#define SAT_STATUS_WDT_PB8_HIGH     (1UL << 1)  /* Watchdog PB8 kept HIGH */
#define SAT_STATUS_GLOBAL_RST_24H   (1UL << 2)  /* 24h PA11 global reset triggered */
#define SAT_STATUS_INT_FLASH_OK     (1UL << 3)  /* Internal WL55 flash synced */
#define SAT_STATUS_EXT_FLASH_OK     (1UL << 4)  /* External Micron imp_flags synced */

#define SAT_STATUS_ANT_DEPLOYED     (1UL << 5)  /* Antenna deployment completed */
#define ANT_DEPLOY_WAIT_SEC         1800UL      /* 30 minutes after boot */
#define ANT_BURNER_DURATION_SEC     8UL         /* 8 seconds burn wire ON per pulse */
#define ANT_BURNER_OFF_SEC          10UL        /* 10 seconds OFF between pulses */
#define ANT_BURNER_PULSES           3UL         /* 3 pulses: 8s ON, 10s OFF, 8s ON, 10s OFF, 8s ON */
#define ANT_UNREG_SETTLE_US         200000U     /* 200 ms settle after EN_UNREG HIGH */
#define ANT_DEPLOY_MAX_ATTEMPTS     3UL         /* Deploy 3 times (once per 24h) before setting ANT_FLAG=1 */
/* 32 bytes (4 x 64-bit double-words for STM32WL55 internal flash) */
struct sat_lifetime_flags_s
{
  uint32_t magic;            /* SAT_FLAGS_MAGIC */
  uint32_t version;          /* SAT_FLAGS_VERSION */
  uint32_t lifetime_days;    /* Days satellite has worked (sent in Beacon 2 flag1) */
  uint32_t boot_count;       /* Total boot cycles */
  uint32_t global_reset_cnt; /* Total 24h PA11 global resets triggered */
  uint32_t status_flags;     /* Bitmask of SAT_STATUS_* */
  uint16_t ant_deploy_count; /* Antenna deployment burn count (0..3) */
  uint16_t wdt_reset_cnt;    /* Watchdog / unexpected warm resets */
  uint32_t crc32;            /* CRC-32 over first 28 bytes */
};

_Static_assert(sizeof(struct sat_lifetime_flags_s) == 32,
               "sat_lifetime_flags_s must be 32 bytes (8-byte aligned)");

static struct sat_lifetime_flags_s g_sat_flags;
static bool g_sat_flags_boot_initialized = false;
static int16_t g_last_b2_i3v3 = 0;
static int16_t g_last_b2_i5v  = 0;
static int16_t g_last_b2_ibat = 0;

/* Telemetry acquisition cadence */

#define TELEMETRY_INTERVAL_SEC  90

/* SPI2 chip-select IDs */

#define GYRO_CS_DEVID       SPIDEV_USER(3)
#define MAG_CS_DEVID        SPIDEV_USER(2)

/* SPI clocks */

/* Shared 4-device SPI2 bus (ADC1, ADC2, Gyro, Mag): cap at 2 MHz for signal integrity */
#define GYRO_SPI_FREQ       2000000
#define MAG_SPI_FREQ        2000000

/* Telemetry packing scales */

/* Stored HK packets: disconnected / out-of-range / faulted temperature
 * channels are packed as INT16_MIN (-32768) instead of 0.0 C so they are
 * never confused with a real 0.0 C reading. */
#define TEMP_INVALID_I16    INT16_MIN

#define MAG_PACKET_SCALE    10.0f
#define GYRO_PACKET_SCALE   100.0f

/****************************************************************************
 * Type Definitions
 ****************************************************************************/

enum adc_channel_type_e
{
  CHANNEL_TYPE_VOLT = 0,
  CHANNEL_TYPE_SOLAR_V,
  CHANNEL_TYPE_TEMP,
  CHANNEL_TYPE_TEMP_LMT84,
  CHANNEL_TYPE_CURR,
  CHANNEL_TYPE_SOLAR_I,
  CHANNEL_TYPE_HALL_I,
  CHANNEL_TYPE_NC
};

enum sensor_status_e
{
  STATUS_ACTIVE_OK = 0,
  STATUS_DISCONNECTED,
  STATUS_NO_DATA_DARK,
  STATUS_IDLE_NO_LOAD,
  STATUS_NC_UNUSED,
  STATUS_FAULT
};

struct adc_channel_cfg_s
{
  const char              *name;
  enum adc_channel_type_e  type;
  const char              *unit;
  float                    slope;
  float                    offset;
  bool                     is_nc;
};

/****************************************************************************
 * Private Data
 ****************************************************************************/

/* -------------------------------------------------------------------------
 * Telemetry thread state
 * -------------------------------------------------------------------------
 */

static pthread_t g_telemetry_thread __attribute__((unused));

/* Persistent telemetry scan counter.
 *
 * IMPORTANT:
 * This must NOT be local to perform_telemetry_cycle(), otherwise it
 * resets to zero every time the function is called.
 */

static int g_scan_count = 0;

/* -------------------------------------------------------------------------
 * Shared SPI / IMU state
 * -------------------------------------------------------------------------
 *
 * These used to be local variables inside obc_main_main().
 * They must be global/static because telemetry_thread() accesses them.
 */

static FAR struct spi_dev_s *g_spi2 = NULL;

static struct iam20380_config_s g_gyro_cfg;
static struct mmc5983ma_config_s g_mag_cfg;

static bool g_gyro_initialized = false;
static bool g_mag_initialized = false;

/* -------------------------------------------------------------------------
 * Beacon/IPCC protection
 * -------------------------------------------------------------------------
 *
 * Both the telemetry thread and process_ground_commands() can request
 * an IPCC beacon. Protect the live telemetry update + IPCC notification
 * as one operation.
 */

static pthread_mutex_t g_beacon_mutex = PTHREAD_MUTEX_INITIALIZER;
static volatile bool   g_camera_capture_active = false;

/****************************************************************************
 * ADC1 channel map
 *
 * CH00-CH07 : Voltage monitors
 * CH08-CH15 : NTC temperature sensors
 ****************************************************************************/

static const struct adc_channel_cfg_s
g_adc1_cfg[ADS7953_CHANNELS] =
{
  { "ADC_BAT_MON",    CHANNEL_TYPE_VOLT,       "V",  ADC1_VDIV_SLOPE, ADC_BAT_MON_OFFSET_V, false },
  { "TOTAL_SOLAR_V",  CHANNEL_TYPE_SOLAR_V,    "V",  ADC1_VDIV_SLOPE, 0.0f, false },
  { "RAW_VOLT",       CHANNEL_TYPE_VOLT,       "V",  ADC1_VDIV_SLOPE, 0.0f, false },
  { "SP5_VOLT",       CHANNEL_TYPE_SOLAR_V,    "V",  ADC1_VDIV_SLOPE, 0.0f, false },
  { "SP4_VOLT",       CHANNEL_TYPE_SOLAR_V,    "V",  ADC1_VDIV_SLOPE, 0.0f, false },
  { "SP3_VOLT",       CHANNEL_TYPE_SOLAR_V,    "V",  ADC1_VDIV_SLOPE, 0.0f, false },
  { "SP1_VOLT",       CHANNEL_TYPE_SOLAR_V,    "V",  ADC1_VDIV_SLOPE, 0.0f, false },
  { "SP2_VOLT",       CHANNEL_TYPE_SOLAR_V,    "V",  ADC1_VDIV_SLOPE, 0.0f, false },
  { "ANT_TEMP",       CHANNEL_TYPE_TEMP_LMT84, "C",  1.0f,            0.0f, false },
  { "BATT_TEMP",      CHANNEL_TYPE_TEMP,       "C",  1.0f,            0.0f, false },
  { "TEMP_BPB",       CHANNEL_TYPE_TEMP_LMT84, "C",  1.0f,            0.0f, false },
  { "TEMP1",          CHANNEL_TYPE_TEMP,       "C",  1.0f,            0.0f, false },
  { "TEMP5",          CHANNEL_TYPE_TEMP,       "C",  1.0f,            0.0f, false },
  { "TEMP4",          CHANNEL_TYPE_TEMP,       "C",  1.0f,            0.0f, false },
  { "TEMP3",          CHANNEL_TYPE_TEMP,       "C",  1.0f,            0.0f, false },
  { "TEMP2",          CHANNEL_TYPE_TEMP,       "C",  1.0f,            0.0f, false },
};

/****************************************************************************
 * ADC2 channel map (Sheets 1, 2, 3, 6)
 ****************************************************************************/

static const struct adc_channel_cfg_s
g_adc2_cfg[ADS7953_CHANNELS] =
{
  { "NC",             CHANNEL_TYPE_NC,      "--", 0.0f,               0.0f,               true  },
  { "UNREG_I",        CHANNEL_TYPE_CURR,    "A",  LMP8640_10M_CURR_SLOPE, 0.0f,               false },
  { "SP4_I",          CHANNEL_TYPE_SOLAR_I, "A",  LMP8640_CURR_SLOPE, 0.0f,               false },
  { "MAIN_3V3_I",     CHANNEL_TYPE_CURR,    "A",  LMP8640_CURR_SLOPE, 0.0f,               false },
  { "NC",             CHANNEL_TYPE_NC,      "--", 0.0f,               0.0f,               true  },
  { "MISSION_3V3_I",  CHANNEL_TYPE_CURR,    "A",  LMP8640_CURR_SLOPE, 0.0f,               false },
  { "SPT_I",          CHANNEL_TYPE_HALL_I,  "A",  ACS722_CURR_SLOPE,  ACS722_CURR_OFFSET, false },
  { "NC",             CHANNEL_TYPE_NC,      "--", 0.0f,               0.0f,               true  },
  { "5V_I",           CHANNEL_TYPE_CURR,    "A",  LMP8640_CURR_SLOPE, 0.0f,               false },
  { "SP2_I",          CHANNEL_TYPE_SOLAR_I, "A",  LMP8640_CURR_SLOPE, 0.0f,               false },
  { "SP1_I",          CHANNEL_TYPE_SOLAR_I, "A",  LMP8640_CURR_SLOPE, 0.0f,               false },
  { "RAW_I",          CHANNEL_TYPE_HALL_I,  "A",  ACS722_CURR_SLOPE,  ACS722_CURR_OFFSET, false },
  { "4V_I",           CHANNEL_TYPE_CURR,    "A",  LMP8640_CURR_SLOPE, 0.0f,               false },
  { "SP5_I",          CHANNEL_TYPE_SOLAR_I, "A",  LMP8640_CURR_SLOPE, 0.0f,               false },
  { "BAT_I",          CHANNEL_TYPE_HALL_I,  "A",  ACS722_CURR_SLOPE,  ACS722_CURR_OFFSET, false },
  { "SP3_I",          CHANNEL_TYPE_SOLAR_I, "A",  LMP8640_CURR_SLOPE, 0.0f,               false },
};

/****************************************************************************
 * Forward Declarations
 ****************************************************************************/

static int16_t pack_i16(float value);

static int read_adc_chip(const char *devpath,
                         uint16_t channels[ADS7953_CHANNELS]);

static float convert_channel(uint16_t raw_counts,
                             const struct adc_channel_cfg_s *cfg,
                             float *v_pin_out,
                             enum sensor_status_e *status_out);

static void display_adc1_telemetry(
                             uint16_t raw_data[ADS7953_CHANNELS]);

static void display_adc2_telemetry(
                             uint16_t raw_data[ADS7953_CHANNELS],
                             const struct iam20380_data_s *gyro,
                             const struct mmc5983ma_data_s *mag,
                             bool gyro_ok,
                             bool mag_ok);

static bool init_gyro(FAR struct spi_dev_s *spi,
                      FAR const struct iam20380_config_s *cfg);

static bool init_mag(FAR struct spi_dev_s *spi,
                     FAR const struct mmc5983ma_config_s *cfg);

static bool gyro_probe_cs(FAR struct spi_dev_s *spi,
                          FAR struct iam20380_config_s *cfg);

static int send_telemetry_to_ringbuffer(
                         uint16_t adc0_raw[ADS7953_CHANNELS],
                         uint16_t adc1_raw[ADS7953_CHANNELS],
                         const struct iam20380_data_s *gyro,
                         const struct mmc5983ma_data_s *mag,
                         bool gyro_ok,
                         bool mag_ok,
                         int scan_count);

static bool check_camera_data_available(void);

static void process_ground_commands(void);

static bool adc_data_is_null(const uint16_t *data, size_t nch)
{
  bool all_zero = true;
  bool all_ones = true;

  for (size_t i = 0; i < nch; i++)
    {
      if (data[i] != 0U)
        {
          all_zero = false;
        }
      if (data[i] < 0x0FFFU)
        {
          all_ones = false;
        }
    }

  return all_zero || all_ones;
}

static void perform_telemetry_cycle(void);

static void *telemetry_thread(void *arg) __attribute__((unused));

/****************************************************************************
 * Name: telemetry_thread
 *
 * Description:
 *   Dedicated periodic telemetry acquisition thread.
 *
 *   The thread sleeps for 90 seconds and then performs exactly one
 *   telemetry acquisition cycle.
 *
 *   The main OBC thread is therefore free to handle radio logs and
 *   ground commands while this thread sleeps.
 ****************************************************************************/

static void *telemetry_thread(void *arg)
{
  (void)arg;

  printf("\n");
  printf("[TELEMETRY] ================================================\n");
  printf("[TELEMETRY] Telemetry thread started\n");
  printf("[TELEMETRY] Acquisition interval = %d seconds\n",
         TELEMETRY_INTERVAL_SEC);
  printf("[TELEMETRY] ================================================\n");

  while (1)
    {
      /* Pause telemetry acquisition while M0+ is actively downlinking or camera is capturing */
      while (sat_is_downlink_active() || g_camera_capture_active)
        {
          usleep(100000); /* 100 ms yield */
        }

      /* 1. Perform telemetry acquisition and update live buffer FIRST */
      perform_telemetry_cycle();

      printf("[TELEMETRY] Acquisition cycle completed\n");

      /* 2. Sleep for interval until next periodic acquisition */
      printf("[TELEMETRY] Sleeping for %d seconds...\n",
             TELEMETRY_INTERVAL_SEC);

      sleep(TELEMETRY_INTERVAL_SEC);

      printf("\n");
      printf("[TELEMETRY] ================================================\n");
      printf("[TELEMETRY] %d seconds elapsed - waking up\n",
             TELEMETRY_INTERVAL_SEC);
      printf("[TELEMETRY] ================================================\n");
    }

  return NULL;
}

/****************************************************************************
 * Name: perform_telemetry_cycle
 *
 * Description:
 *   Perform one complete telemetry acquisition cycle.
 *
 *   This function is called ONLY by telemetry_thread().
 *
 *   Hardware initialization is NOT performed here except retrying a sensor
 *   if it previously failed.
 ****************************************************************************/

static void perform_telemetry_cycle(void)
{
  uint16_t adc1_data[ADS7953_CHANNELS];
  uint16_t adc2_data[ADS7953_CHANNELS];

  struct iam20380_data_s gyro_data;
  struct mmc5983ma_data_s mag_data;

  bool adc1_read_ok = false;
  bool adc2_read_ok = false;
  bool gyro_read_ok = false;
  bool mag_read_ok = false;

  int ret;

  memset(adc1_data, 0, sizeof(adc1_data));
  memset(adc2_data, 0, sizeof(adc2_data));
  memset(&gyro_data, 0, sizeof(gyro_data));
  memset(&mag_data, 0, sizeof(mag_data));

  /*
   * Persistent scan counter.
   */

  g_scan_count++;

  printf("\n");
  printf("==============================================================================================\n");
  printf("  [OBC_MAIN] TELEMETRY ACQUISITION SCAN #%d\n",
         g_scan_count);
  printf("==============================================================================================\n");

  /**************************************************************************
   * 1. ADC1 (with automatic retry on transient SPI2 glitch)
   **************************************************************************/

  ret = -EIO;
  for (int attempt = 0; attempt < 2; attempt++)
    {
      ret = read_adc_chip(ADC1_DEVPATH, adc1_data);
      if (ret > 0)
        {
          break;
        }
      usleep(5000);
    }

  static uint8_t s_adc1_null_streak = 0U;

  if (ret > 0 && !adc_data_is_null(adc1_data, ADS7953_CHANNELS))
    {
      adc1_read_ok = true;
      s_adc1_null_streak = 0U;

      /* Gate TOTAL_SOLAR_V (CH01) to 0 when all individual solar panels
       * (SP5..SP2, CH03..CH07) are dark/disconnected so EPS ~4V bus
       * back-feed does not report phantom solar voltage. */
      bool any_sp_active = false;
      for (int ch = 3; ch <= 7; ch++)
        {
          if (convert_channel(adc1_data[ch], &g_adc1_cfg[ch], NULL, NULL) > 0.0f)
            {
              any_sp_active = true;
              break;
            }
        }
      if (!any_sp_active)
        {
          adc1_data[1] = 0U;
        }

      printf("[OBC_MAIN] ADC1 read successful: %d samples\n", ret);

      display_adc1_telemetry(adc1_data);

      if (true)
        {
          float batt_v = convert_channel(adc1_data[0], &g_adc1_cfg[0], NULL, NULL);
          uint32_t prev_mode = sat_get_power_mode();
          uint32_t new_mode = prev_mode;
          /* 80 mV hysteresis prevents mode flapping during RF TX voltage sag */
          if (batt_v < 3.48f)
            {
              new_mode = SAT_POWER_MODE_CRITICAL;
            }
          else if (prev_mode == SAT_POWER_MODE_CRITICAL)
            {
              if (batt_v > 3.74f)
                {
                  new_mode = SAT_POWER_MODE_NORMAL;
                }
              else if (batt_v > 3.56f)
                {
                  new_mode = SAT_POWER_MODE_SAFE;
                }
            }
          else if (prev_mode == SAT_POWER_MODE_SAFE)
            {
              if (batt_v > 3.74f)
                {
                  new_mode = SAT_POWER_MODE_NORMAL;
                }
            }
          else /* SAT_POWER_MODE_NORMAL */
            {
              if (batt_v < 3.66f)
                {
                  new_mode = SAT_POWER_MODE_SAFE;
                }
            }
          sat_set_power_mode(new_mode, (uint32_t)(batt_v * 1000.0f));
          if (new_mode != prev_mode)
            {
              const char *mname = (new_mode == SAT_POWER_MODE_NORMAL) ? "NORMAL (>3.74V)" :
                                  (new_mode == SAT_POWER_MODE_SAFE)   ? "SAFE (3.48-3.74V)" :
                                                                        "CRITICAL (<3.48V)";
              printf("[OBC_MAIN] [POWER_MODE] Transition -> %s (V_bat=%.2f V)\n",
                     mname, (double)batt_v);
            }
        }
    }
  else
    {
      if (s_adc1_null_streak < 255U)
        {
          s_adc1_null_streak++;
        }
      if (ret > 0)
        {
          printf("[OBC_MAIN] WARNING: ADC1 returned null data (streak=%u)\n",
                 (unsigned)s_adc1_null_streak);
        }
      else
        {
          printf("[OBC_MAIN] ERROR: Failed to read ADC1 (%s), ret=%d (streak=%u)\n",
                 ADC1_DEVPATH, ret, (unsigned)s_adc1_null_streak);
        }
      if (s_adc1_null_streak >= 3U && sat_get_power_mode() == SAT_POWER_MODE_NORMAL)
        {
          sat_set_power_mode(SAT_POWER_MODE_SAFE, 0U);
          printf("[OBC_MAIN] [POWER_MODE] Transition -> SAFE (3 consecutive ADC1 null reads)\n");
        }
    }

  /**************************************************************************
   * 2. ADC2 (with automatic retry on transient SPI2 glitch)
   **************************************************************************/

  ret = -EIO;
  for (int attempt = 0; attempt < 2; attempt++)
    {
      ret = read_adc_chip(ADC2_DEVPATH, adc2_data);
      if (ret > 0)
        {
          break;
        }
      usleep(5000);
    }

  if (ret > 0)
    {
      adc2_read_ok = true;

      printf("[OBC_MAIN] ADC2 read successful: %d samples\n", ret);
    }
  else
    {
      printf("[OBC_MAIN] ERROR: Failed to read ADC2 (%s), ret=%d\n",
             ADC2_DEVPATH, ret);
    }

  if ((!adc1_read_ok || adc_data_is_null(adc1_data, ADS7953_CHANNELS)) &&
      (!adc2_read_ok || adc_data_is_null(adc2_data, ADS7953_CHANNELS)))
    {
      printf("[OBC_MAIN] CRITICAL: ADC1 and ADC2 read null data -> triggering WDT reset!\n");
      obc_trigger_wdt_reset("ADC1 and ADC2 read null data");
    }

  /**************************************************************************
   * 3. Retry IMU initialization if required
   *
   * Initialization normally happens once during startup.
   *
   * If a sensor failed initialization, we retry here on later telemetry
   * cycles instead of repeatedly initializing it every cycle.
   **************************************************************************/

  if (g_spi2 != NULL)
    {
      if (!g_gyro_initialized)
        {
          printf("[OBC_MAIN] Retrying gyro initialization...\n");

          g_gyro_initialized =
            init_gyro(g_spi2, &g_gyro_cfg);

          if (g_gyro_initialized)
            {
              printf("[OBC_MAIN] Gyro retry initialization successful\n");
            }
        }

      if (!g_mag_initialized)
        {
          printf("[OBC_MAIN] Retrying magnetometer initialization...\n");

          g_mag_initialized =
            init_mag(g_spi2, &g_mag_cfg);

          if (g_mag_initialized)
            {
              printf("[OBC_MAIN] Magnetometer retry initialization successful\n");
            }
        }
    }

  /**************************************************************************
   * 4. Read gyroscope (up to 3 attempts with immediate re-init on glitch)
   **************************************************************************/

  if (g_spi2 != NULL && g_gyro_initialized)
    {
      for (int attempt = 0; attempt < 3; attempt++)
        {
          ret = iam20380_read(g_spi2, &gyro_data);
          if (ret == OK)
            {
              gyro_read_ok = true;
              break;
            }
          usleep(10000);
          if (attempt == 1)
            {
              g_gyro_initialized = init_gyro(g_spi2, &g_gyro_cfg);
              if (!g_gyro_initialized)
                {
                  break;
                }
            }
        }

      if (!gyro_read_ok)
        {
          printf("[OBC_MAIN] ERROR: iam20380_read failed after retries (ret=%d), "
                 "will re-init on next telemetry cycle\n",
                 ret);

          g_gyro_initialized = false;
        }
    }

  /**************************************************************************
   * 5. Read magnetometer (up to 3 attempts with immediate re-init on glitch)
   **************************************************************************/

  if (g_spi2 != NULL && g_mag_initialized)
    {
      for (int attempt = 0; attempt < 3; attempt++)
        {
          ret = mmc5983ma_read(g_spi2, &mag_data);
          if (ret == OK)
            {
              mag_read_ok = true;
              break;
            }
          usleep(10000);
          if (attempt == 1)
            {
              g_mag_initialized = init_mag(g_spi2, &g_mag_cfg);
              if (!g_mag_initialized)
                {
                  break;
                }
            }
        }

      if (!mag_read_ok)
        {
          printf("[OBC_MAIN] ERROR: mmc5983ma_read failed after retries (ret=%d), "
                 "will re-init on next telemetry cycle\n",
                 ret);

          g_mag_initialized = false;
        }
    }

  /**************************************************************************
   * 6. Display ADC2 + IMU
   **************************************************************************/

  if (adc2_read_ok)
    {
      display_adc2_telemetry(adc2_data,
                             &gyro_data,
                             &mag_data,
                             gyro_read_ok,
                             mag_read_ok);
    }

  /**************************************************************************
   * 7. Build/store/transmit telemetry
   *
   * adc1_read_ok is currently retained for diagnostics.  The existing
   * read_adc_chip() function clears the buffer on failure, so the existing
   * packet-building behavior is preserved.
   **************************************************************************/

  (void)adc1_read_ok;

  ret = send_telemetry_to_ringbuffer(adc1_data,
                                     adc2_data,
                                     &gyro_data,
                                     &mag_data,
                                     gyro_read_ok,
                                     mag_read_ok,
                                     g_scan_count);

  if (ret < 0)
    {
      printf("[OBC_MAIN] ERROR: send_telemetry_to_ringbuffer failed: %d\n",
             ret);
    }

  printf("\n");
  printf("[OBC_MAIN] [PRODUCER] Buffered Telemetry to Ring Buffer "
         "(Occupancy: %d/16)\n",
         telemetry_rb_count());

  /* Drain telemetry ring buffer to Flash HK partition (/mnt/hk/telemetry.bin) */
  hk_rb_drain_to_flash();

  printf("[OBC_MAIN] Telemetry scan #%d finished\n",
         g_scan_count);

  printf("==============================================================================================\n");
}

/****************************************************************************
 * Name: pack_i16
 ****************************************************************************/

static int16_t pack_i16(float value)
{
  float r = roundf(value);

  if (r != r)
    {
      return 0;
    }

  if (r > 32767.0f)
    {
      return INT16_MAX;
    }

  if (r < -32768.0f)
    {
      return INT16_MIN;
    }

  return (int16_t)r;
}

/****************************************************************************
 * Name: read_adc_chip
 ****************************************************************************/

static int read_adc_chip(const char *devpath,
                         uint16_t channels[ADS7953_CHANNELS])
{
  struct adc_msg_s samples[ADS7953_CHANNELS];
  uint32_t sum[ADS7953_CHANNELS];
  uint16_t min_v[ADS7953_CHANNELS];
  uint16_t max_v[ADS7953_CHANNELS];
  uint8_t  cnt[ADS7953_CHANNELS];
  ssize_t nbytes;
  int nsamples = 0;
  int fd;
  int ret;

  memset(channels, 0, sizeof(uint16_t) * ADS7953_CHANNELS);
  memset(sum, 0, sizeof(sum));
  memset(cnt, 0, sizeof(cnt));
  for (int ch = 0; ch < ADS7953_CHANNELS; ch++)
    {
      min_v[ch] = 0xFFFFU;
      max_v[ch] = 0U;
    }

  fd = open(devpath, O_RDONLY | O_NONBLOCK);
  if (fd < 0)
    {
      int err = errno;

      printf("ERROR: Failed to open %s (errno: %d)\n",
             devpath, err);

      return -err;
    }

  /* Run 9 sweeps: discard sweep 0 (warmup), then take an 8-sample trimmed
   * mean (drop min & max, average middle 6) across sweeps 1..8 spaced by 1 ms
   * to suppress SPI glitches, DC-DC switching ripple, and quantization noise.
   * Each sweep retries up to 3 times on transient SPI2/FIFO errors. */
  for (int pass = 0; pass < 9; pass++)
    {
      int n = 0;
      for (int tries = 0; tries < 3; tries++)
        {
          ioctl(fd, ANIOC_RESET_FIFO, 0);

          ret = ioctl(fd, ANIOC_TRIGGER, 0);
          if (ret < 0)
            {
              usleep(2000);
              continue;
            }

          nbytes = read(fd, samples, sizeof(samples));
          if (nbytes > 0)
            {
              n = nbytes / (int)sizeof(struct adc_msg_s);
              if (n > 0)
                {
                  break;
                }
            }
          usleep(2000);
        }

      if (pass == 0)
        {
          usleep(1000);
          continue; /* Discard warmup pass */
        }

      for (int i = 0; i < n; i++)
        {
          uint8_t ch = samples[i].am_channel;
          if (ch < ADS7953_CHANNELS && cnt[ch] < 8)
            {
              uint16_t v = (uint16_t)(samples[i].am_data & 0x0FFF);
              sum[ch] += v;
              if (v < min_v[ch]) min_v[ch] = v;
              if (v > max_v[ch]) max_v[ch] = v;
              cnt[ch]++;
            }
        }

      if (pass < 8)
        {
          usleep(1000);
        }
    }

  for (int ch = 0; ch < ADS7953_CHANNELS; ch++)
    {
      if (cnt[ch] >= 3)
        {
          uint32_t trimmed = sum[ch] - min_v[ch] - max_v[ch];
          uint32_t denom   = (uint32_t)(cnt[ch] - 2U);
          channels[ch] = (uint16_t)((trimmed + (denom / 2U)) / denom);
          nsamples++;
        }
      else if (cnt[ch] > 0)
        {
          channels[ch] = (uint16_t)(sum[ch] / cnt[ch]);
          nsamples++;
        }
    }

  close(fd);

  return (nsamples > 0) ? nsamples : -EIO;
}

/****************************************************************************
 * Name: convert_channel
 ****************************************************************************/

static float convert_channel(uint16_t raw_counts,
                             const struct adc_channel_cfg_s *cfg,
                             float *v_pin_out,
                             enum sensor_status_e *status_out)
{
  float v_pin;

  if (cfg->is_nc)
    {
      if (v_pin_out)
        {
          *v_pin_out = 0.0f;
        }

      if (status_out)
        {
          *status_out = STATUS_NC_UNUSED;
        }

      return 0.0f;
    }

  v_pin =
    ((float)raw_counts / ADC_MAX_COUNTS) *
    ADC_VREF_FULLSCALE;

  if (v_pin_out)
    {
      *v_pin_out = v_pin;
    }

  /* Active analog temperature sensor IC (Sheet 7 IC3: TI LMT84 SC70-5)
   * Datasheet transfer function:
   *   T(C) = (5.506 - sqrt(30.316036 + 0.00704 * (870.6 - V_mV))) / (-0.00352) + 30.0
   */

  if (cfg->type == CHANNEL_TYPE_TEMP_LMT84)
    {
      if (raw_counts >= 4000 || v_pin > 1.35f || v_pin < 0.15f)
        {
          if (status_out)
            {
              *status_out = STATUS_DISCONNECTED;
            }

          return 0.0f;
        }

      float v_mv = v_pin * 1000.0f;
      float disc = 30.316036f + (0.00704f * (870.6f - v_mv));
      if (disc < 0.0f)
        {
          if (status_out)
            {
              *status_out = STATUS_FAULT;
            }

          return 0.0f;
        }

      float temp_c = ((5.506f - sqrtf(disc)) / -0.00352f) + 30.0f;

      if (status_out)
        {
          *status_out = STATUS_ACTIVE_OK;
        }

      return temp_c;
    }

/* NTC temperature:
 * Sheet 6: 10k pull-up to REF = 2.500V. Open/disconnected NTC inputs pull to
 * 2.500V (Raw = 4095). Allow full cold-temp range down to ~-40C (< 2.45V).
 */

  if (cfg->type == CHANNEL_TYPE_TEMP)
    {
      if (raw_counts >= 4000 ||
          v_pin >= (NTC_V_SUPPLY - 0.05f))
        {
          if (status_out)
            {
              *status_out = STATUS_DISCONNECTED;
            }

          return 0.0f;
        }

      {
        float r_ntc;
        float steinhart;
        float temp_c;

        r_ntc =
          NTC_R_PULLUP *
          (v_pin / (NTC_V_SUPPLY - v_pin));

        if (r_ntc <= 0.0f)
          {
            if (status_out)
              {
                *status_out = STATUS_FAULT;
              }

            return -273.15f;
          }

        steinhart =
          (1.0f / NTC_T0) +
          (1.0f / NTC_BETA) *
          logf(r_ntc / NTC_R0);

        temp_c =
          (1.0f / steinhart) - 273.15f;

        if (status_out)
          {
            *status_out = STATUS_ACTIVE_OK;
          }

        return temp_c;
      }
    }

  /* Solar voltage */

  if (cfg->type == CHANNEL_TYPE_SOLAR_V)
    {
      if (v_pin < SOLAR_V_THRESHOLD)
        {
          if (status_out)
            {
              *status_out = STATUS_NO_DATA_DARK;
            }

          return 0.0f;
        }

      if (status_out)
        {
          *status_out = STATUS_ACTIVE_OK;
        }

      return (v_pin * cfg->slope) +
             cfg->offset;
    }

  /* Solar current */

  if (cfg->type == CHANNEL_TYPE_SOLAR_I)
    {
      float current =
        (v_pin * cfg->slope) +
        cfg->offset;

      if (v_pin < SOLAR_I_THRESHOLD ||
          current < 0.010f)
        {
          if (status_out)
            {
              *status_out = STATUS_NO_DATA_DARK;
            }

          return 0.0f;
        }

      if (status_out)
        {
          *status_out = STATUS_ACTIVE_OK;
        }

      return current;
    }

  /* Bidirectional Hall-effect current sensor (Sheet 1 U13/U35/U36: ACS722-05AB)
   * V_Q = 1.650V @ 0A, Sensitivity = 0.264 V/A (+ = charging, - = discharging)
   */

  if (cfg->type == CHANNEL_TYPE_HALL_I)
    {
      if (v_pin < 0.100f || v_pin > 2.480f)
        {
          if (status_out)
            {
              *status_out = STATUS_FAULT;
            }

          return 0.0f;
        }

      float current = (v_pin * cfg->slope) + cfg->offset;

      if (fabsf(current) < HALL_I_DEADBAND_A)
        {
          if (status_out)
            {
              *status_out = STATUS_IDLE_NO_LOAD;
            }

          return 0.0f;
        }

      if (status_out)
        {
          *status_out = STATUS_ACTIVE_OK;
        }

      return current;
    }

  /* General current (unidirectional LMP8640 + 25mR shunt) */

  if (cfg->type == CHANNEL_TYPE_CURR)
    {
      float current =
        (v_pin * cfg->slope) +
        cfg->offset;

      if (v_pin < IDLE_I_THRESHOLD ||
          current < 0.005f)
        {
          if (status_out)
            {
              *status_out = STATUS_IDLE_NO_LOAD;
            }

          return 0.0f;
        }

      if (status_out)
        {
          *status_out = STATUS_ACTIVE_OK;
        }

      return current;
    }

  /* General voltage */

  if (status_out)
    {
      *status_out = STATUS_ACTIVE_OK;
    }

  return (v_pin * cfg->slope) +
         cfg->offset;
}

/****************************************************************************
 * Name: send_telemetry_to_ringbuffer
 ****************************************************************************/

static int send_telemetry_to_ringbuffer(
                         uint16_t adc0_raw[ADS7953_CHANNELS],
                         uint16_t adc1_raw[ADS7953_CHANNELS],
                         const struct iam20380_data_s *gyro,
                         const struct mmc5983ma_data_s *mag,
                         bool gyro_ok,
                         bool mag_ok,
                         int scan_count)
{
  static const uint8_t adc2_active_map[ADC2_ACTIVE_CHANNELS] =
  {
    1,   /* [0] UNREG_I */
    3,   /* [1] MAIN_3V3_I */
    8,   /* [2] 5V_I */
    14,  /* [3] BAT_I */
    10,  /* [4] SP1_I */
    9,   /* [5] SP2_I */
    15,  /* [6] SP3_I */
    2,   /* [7] SP4_I */
    13,  /* [8] SP5_I */
    11,  /* [9] RAW_I / BusI */
    5,   /* [10] MISSION_3V3_I (Flag 1) */
    6    /* [11] SPT_I         (Flag 2) */
  };

  struct telemetry_envelope_s env_adc1;
  struct telemetry_envelope_s env_adc2;

  float v_pin;
  enum sensor_status_e status;

  int ch;
  int i;

  /**************************************************************************
   * 1. Beacon 1
   *
   * 16 channels x 2 bytes + 2-byte footer = 34 bytes
   **************************************************************************/

  memset(&env_adc1, 0, sizeof(env_adc1));

  env_adc1.len =
    sizeof(struct adc1_packet_s);

  env_adc1.footer =
    TELEM_FOOTER_ADC1;

  for (ch = 0;
       ch < ADC1_CHANNELS_COUNT;
       ch++)
    {
      float val;

      val =
        convert_channel(adc0_raw[ch],
                        &g_adc1_cfg[ch],
                        &v_pin,
                        &status);

      env_adc1.pkt.adc1.data[ch] =
        pack_i16(val * 100.0f);

      if ((g_adc1_cfg[ch].type == CHANNEL_TYPE_TEMP ||
           g_adc1_cfg[ch].type == CHANNEL_TYPE_TEMP_LMT84) &&
          status != STATUS_ACTIVE_OK)
        {
          env_adc1.pkt.adc1.data[ch] = TEMP_INVALID_I16;
        }
    }

  env_adc1.pkt.adc1.footer =
    TELEM_FOOTER_ADC1;

  /*
   * Local telemetry ring buffer.
   *
   * This always stores Beacon 1 for flash.
   */

  if (!g_camera_capture_active)
    {
      telemetry_rb_write(&env_adc1);
      sem_post(&g_telemetry_sem);
    }

  /**************************************************************************
   * 2. Beacon 2
   *
   * 12 currents = 24 bytes
   * 3 gyro       =  6 bytes
   * 3 magneto    =  6 bytes
   * footer       =  2 bytes
   *
   * Total = 38 bytes
   **************************************************************************/

  memset(&env_adc2, 0, sizeof(env_adc2));

  env_adc2.len =
    sizeof(struct adc2_packet_s);

  env_adc2.footer =
    TELEM_FOOTER_ADC2;

  /* 12 active current channels */

  for (i = 0;
       i < ADC2_ACTIVE_CHANNELS;
       i++)
    {
      float val;

      ch = adc2_active_map[i];

      val =
        convert_channel(adc1_raw[ch],
                        &g_adc2_cfg[ch],
                        &v_pin,
                        &status);

      env_adc2.pkt.adc2.data[i] =
        pack_i16(val * 100.0f);
    }

  /* Gyroscope */

  if (gyro_ok && gyro != NULL)
    {
      float dps_x;
      float dps_y;
      float dps_z;

      dps_x =
        iam20380_counts_to_dps(gyro->x);

      dps_y =
        iam20380_counts_to_dps(gyro->y);

      dps_z =
        iam20380_counts_to_dps(gyro->z);

      env_adc2.pkt.adc2.gyro_x =
        pack_i16(dps_x * GYRO_PACKET_SCALE);

      env_adc2.pkt.adc2.gyro_y =
        pack_i16(dps_y * GYRO_PACKET_SCALE);

      env_adc2.pkt.adc2.gyro_z =
        pack_i16(dps_z * GYRO_PACKET_SCALE);
    }
  else
    {
      env_adc2.pkt.adc2.gyro_x = 0;
      env_adc2.pkt.adc2.gyro_y = 0;
      env_adc2.pkt.adc2.gyro_z = 0;
    }

  /* Magnetometer */

  if (mag_ok && mag != NULL)
    {
      float ut_x;
      float ut_y;
      float ut_z;

      ut_x =
        mmc5983ma_counts_to_ut(mag->x);

      ut_y =
        mmc5983ma_counts_to_ut(mag->y);

      ut_z =
        mmc5983ma_counts_to_ut(mag->z);

      env_adc2.pkt.adc2.mag_x =
        pack_i16(ut_x * MAG_PACKET_SCALE);

      env_adc2.pkt.adc2.mag_y =
        pack_i16(ut_y * MAG_PACKET_SCALE);

      env_adc2.pkt.adc2.mag_z =
        pack_i16(ut_z * MAG_PACKET_SCALE);
    }
  else
    {
      env_adc2.pkt.adc2.mag_x = 0;
      env_adc2.pkt.adc2.mag_y = 0;
      env_adc2.pkt.adc2.mag_z = 0;
    }

  env_adc2.pkt.adc2.footer =
    TELEM_FOOTER_ADC2;

  /*
   * Always store Beacon 2 locally.
   */

  if (!g_camera_capture_active)
    {
      telemetry_rb_write(&env_adc2);
      sem_post(&g_telemetry_sem);
    }

  /**************************************************************************
   * 3. Extract live CW telemetry
   **************************************************************************/

  /* Beacon 1 live values */

  float v_batt_pin;
  enum sensor_status_e batt_status;

  float batt_v =
    convert_channel(adc0_raw[0],
                    &g_adc1_cfg[0],
                    &v_batt_pin,
                    &batt_status);

  int16_t batt_v_int =
    pack_i16(batt_v * 100.0f);

  float v_total_solar_pin;
  enum sensor_status_e solar_status;

  float total_solar_v =
    convert_channel(adc0_raw[1],
                    &g_adc1_cfg[1],
                    &v_total_solar_pin,
                    &solar_status);

  int16_t total_solar_v_int =
    pack_i16(total_solar_v * 100.0f);

  float ANT_temp_pin;
  enum sensor_status_e temp_status;

  float temp_c =
    convert_channel(adc0_raw[8],
                    &g_adc1_cfg[8],
                    &ANT_temp_pin,
                    &temp_status);

  int16_t temp_c_int =
    pack_i16(temp_c * 10.0f);

  float BATT_temp_pin;
  enum sensor_status_e batt_temp_status;

  float batt_temp_c =
    convert_channel(adc0_raw[9],
                    &g_adc1_cfg[9],
                    &BATT_temp_pin,
                    &batt_temp_status);

  int16_t batt_temp_c_int =
    pack_i16(batt_temp_c * 10.0f);

  float TEMP_BPB_pin;
  enum sensor_status_e bpb_temp_status;

  float bpb_temp_c =
    convert_channel(adc0_raw[10],
                    &g_adc1_cfg[10],
                    &TEMP_BPB_pin,
                    &bpb_temp_status);

  int16_t bpb_temp_c_int =
    pack_i16(bpb_temp_c * 10.0f);

  /* Beacon 2 live values */

  float Main3v3_I_pin;
  enum sensor_status_e main3v3_i_status;

  float main3v3_i =
    convert_channel(adc1_raw[3],
                    &g_adc2_cfg[3],
                    &Main3v3_I_pin,
                    &main3v3_i_status);

  int16_t main3v3_i_int =
    pack_i16(main3v3_i * 100.0f);

  float v_5v_i_pin;
  enum sensor_status_e v_5v_i_status;

  float v_5v_i =
    convert_channel(adc1_raw[8],
                    &g_adc2_cfg[8],
                    &v_5v_i_pin,
                    &v_5v_i_status);

  int16_t v_5v_i_int =
    pack_i16(v_5v_i * 100.0f);

  float BAT_I_pin;
  enum sensor_status_e BAT_I_pin_status;

  float bat_i =
    convert_channel(adc1_raw[14],
                    &g_adc2_cfg[14],
                    &BAT_I_pin,
                    &BAT_I_pin_status);

  int16_t bat_i_int =
    pack_i16(bat_i * 100.0f);

  /* Beacon 2 last two fields:
   *   flag1 = 24h global reset counter (from internal + Micron imp_flags)
   *   flag2 = antenna deployment flag (0 or 1, from internal + Micron imp_flags)
   */
  int16_t flag1 = (g_sat_flags.global_reset_cnt <= 32767UL)
                  ? (int16_t)g_sat_flags.global_reset_cnt
                  : (int16_t)32767;
  int16_t flag2 = ((g_sat_flags.status_flags & SAT_STATUS_ANT_DEPLOYED) != 0UL)
                  ? (int16_t)1
                  : (int16_t)0;

  /**************************************************************************
   * 4. Update M0+ live telemetry and notify through IPCC
   *
   * Existing protocol is intentionally preserved:
   *
   *   TELEM_ID_B1 updated
   *   TELEM_ID_B2 updated
   *   IPCC_CH_BEACON sent once
   *
   * scan_count is only used for logging here.
   **************************************************************************/

  pthread_mutex_lock(&g_beacon_mutex);

  printf("[OBC_MAIN] [TX -> M0+] Updating Beacon 1 & Beacon 2 live telemetry\n");

  live_telem_update_float(
      TELEM_ID_B1,
      (int16_t)batt_v_int,
      (int16_t)total_solar_v_int,
      (int16_t)temp_c_int,
      (int16_t)batt_temp_c_int,
      (int16_t)bpb_temp_c_int);
  printf("[OBC_MAIN] [TX -> M0+] Beacon 1 buffered (V_batt=%d.%02dV, Solar=%d.%02dV, T=%s%d.%dC)\n",
         (int)abs(batt_v_int / 100), (int)abs(batt_v_int % 100),
         (int)abs(total_solar_v_int / 100), (int)abs(total_solar_v_int % 100),
         (temp_c_int < 0) ? "-" : "", (int)abs(temp_c_int / 10), (int)abs(temp_c_int % 10));

  g_last_b2_i3v3 = (int16_t)main3v3_i_int;
  g_last_b2_i5v  = (int16_t)v_5v_i_int;
  g_last_b2_ibat = (int16_t)bat_i_int;

  int16_t wdt_cnt = (g_sat_flags.wdt_reset_cnt <= 32767U)
                    ? (int16_t)g_sat_flags.wdt_reset_cnt
                    : (int16_t)32767;

  live_telem_update_float(
      TELEM_ID_B2,
      (int16_t)main3v3_i_int,
      (int16_t)v_5v_i_int,
      (int16_t)bat_i_int,
      (int16_t)flag1,
      (int16_t)flag2);
  live_telem_update_float(TELEM_ID_B2_EXT, wdt_cnt, 0, 0, 0, 0);
  printf("[OBC_MAIN] [TX -> M0+] Beacon 2 buffered (I_3v3=%d.%02dA, I_5v=%d.%02dA, I_bat=%s%d.%02dA, resets/boot=%d, f2=%d, wdt=%d)\n",
         (int)abs(main3v3_i_int / 100), (int)abs(main3v3_i_int % 100),
         (int)abs(v_5v_i_int / 100), (int)abs(v_5v_i_int % 100),
         (bat_i_int < 0) ? "-" : "", (int)abs(bat_i_int / 100), (int)abs(bat_i_int % 100),
         (int)flag1, (int)flag2, (int)wdt_cnt);
  /*
   * Ring IPCC beacon doorbell.
   */

  ipcc_m4_send(IPCC_CH_BEACON);

  pthread_mutex_unlock(&g_beacon_mutex);

  /**************************************************************************
   * 5. Console CW line
   **************************************************************************/

  {
    int v_int;
    int v_frac;

    int t_int;
    int t_frac;

    v_int =
      (int)batt_v;

    v_frac =
      (int)((batt_v - (float)v_int) * 100.0f);

    if (v_frac < 0)
      {
        v_frac = -v_frac;
      }

    t_int =
      (int)temp_c;

    t_frac =
      (int)((temp_c - (float)t_int) * 10.0f);

    if (t_frac < 0)
      {
        t_frac = -t_frac;
      }

    printf("\n");
    printf("[OBC_MAIN] [TX -> M0+] CW Telemetry: "
           "\"9NS2S2 V%d.%02d T%d.%d\" | Cycle scan #%d\n",
           v_int,
           v_frac,
           t_int,
           t_frac,
           scan_count);
  }

  return 0;
}

/****************************************************************************
 * Name: check_camera_data_available
 ****************************************************************************/

static bool check_camera_data_available(void) __attribute__((unused));
static bool check_camera_data_available(void)
{
  DIR *d;

  d = opendir("/mnt/cam_rgb");

  if (!d)
    {
      return false;
    }

  {
    struct dirent *de;
    bool found = false;

    while ((de = readdir(d)) != NULL)
      {
        if (strcmp(de->d_name, ".") != 0 &&
            strcmp(de->d_name, "..") != 0)
          {
            struct stat st;
            char path[64];

            snprintf(path,
                     sizeof(path),
                     "/mnt/cam_rgb/%s",
                     de->d_name);

            if (stat(path, &st) == 0 &&
                st.st_size > 0)
              {
                found = true;
                break;
              }
          }
      }

    closedir(d);

    return found;
  }
}

#define CAM_UART_DEV              "/dev/ttyS1" /* LPUART1: PC0 (RX), PC1 (TX) */
#define CAM_FLASH_STORAGE_PATH    "/mnt/cam_rgb/capture_01.raw"
#define CAM_FLASH_STORAGE_PATH2   "/mnt/cam_nir/capture_02.raw"

/* Real camera timing on LPUART1 (PC0 RX / PC1 TX):
 * 1. Send handshake command "MSN" and receive "MSN" back (handshake success).
 * 2. Send 0xCA (or "CAM") command.
 * 3. First image wait: 45 seconds (CAM_SOI_WAIT_MS = 45000) for Image 1 SOI (0xFFD8).
 *    If nothing received in 45 seconds -> stop immediately.
 * 4. Second image wait: 45 seconds (CAM_SOI_WAIT_MS = 45000) AFTER Image 1 is received
 *    for Image 2 SOI (0xFFD8). If nothing received in 45 seconds -> stop.
 * 5. Post-EOI silence window: 300 ms to absorb repeated trailing 0xFFD9 markers
 *    while staying well below MSN_BUS's 2500 ms inter-image pause.
 */
#define CAM_SOI_WAIT_MS           45000
#define CAM_POST_EOI_SILENCE_MS   300
#define CAM_IDLE_TIMEOUT_MS       45000
#define CAM_TOTAL_TIMEOUT_MS      240000 /* 4-min safety ceiling for large RGB + NIR images */

static uint32_t g_cam_rb_drops = 0;

static uint32_t cam_elapsed_ms(const struct timespec *from)
{
  struct timespec now;
  clock_gettime(CLOCK_MONOTONIC, &now);
  return (uint32_t)((now.tv_sec - from->tv_sec) * 1000 +
                    (now.tv_nsec - from->tv_nsec) / 1000000);
}

static void push_cam_chunk_to_rb(uint32_t frame_id, const uint8_t *data,
                                 uint16_t len, uint8_t is_last, uint8_t is_meta)
{
  storage_part_t part = (frame_id == 3) ? STORAGE_PART_CAM_LOG
                      : (frame_id == 2) ? STORAGE_PART_CAM_NIR
                                        : STORAGE_PART_CAM_RGB;
  uint8_t flags = STORAGE_FLAG_APPEND;
  uint16_t clen = len;

  if (data == NULL)
    {
      clen = 0;
    }
  else if (clen > CHUNK_SIZE)
    {
      clen = CHUNK_SIZE;
    }

  if (is_meta)
    {
      flags |= STORAGE_FLAG_ALIGN128;
      clen   = 0;
    }

  if (is_last)
    {
      flags |= STORAGE_FLAG_FINAL;
    }

  /* Push burst chunk to ring buffer; let dedicated littlefs daemon (PID 4)
   * write to Flash on its own stack — NEVER mount/write on obc_main's stack! */
  int retries = 100; /* Up to 200 ms wait for LittleFS flush / partition switch */
  int wret = -1;
  while (retries-- > 0)
    {
      wret = storage_rb_push(part, flags, data, clen);
      if (wret == 0)
        {
          break;
        }
      sem_post(&g_telemetry_sem);
      usleep(2000);
    }

  if (wret != 0)
    {
      g_cam_rb_drops++;
    }

  /* Wake littlefs daemon immediately on end-of-frame */
  if (is_last)
    {
      sem_post(&g_telemetry_sem);
    }
}

static void flush_cam_write_buf_to_rb(uint32_t frame_id, uint8_t *write_buf,
                                      size_t *write_buf_len, bool is_final)
{
  size_t off = 0;
  size_t total = *write_buf_len;

  if (total == 0 && is_final)
    {
      push_cam_chunk_to_rb(frame_id, NULL, 0, 1, 0);
      return;
    }

  while (off < total)
    {
      size_t rem = total - off;
      uint16_t clen = (rem > CHUNK_SIZE) ? CHUNK_SIZE : (uint16_t)rem;
      uint8_t last_flag = (is_final && (off + clen == total)) ? 1 : 0;
      push_cam_chunk_to_rb(frame_id, &write_buf[off], clen, last_flag, 0);
      off += clen;
    }

  *write_buf_len = 0;
}

/* Hardware registers for STM32WL55 GPIOA / GPIOC / LPUART1 (PC0 RX, PC1 TX) */
#define WL55_RCC_AHB2ENR          (*(volatile uint32_t *)0x5800004CUL)
#define WL55_RCC_APB1ENR2         (*(volatile uint32_t *)0x5800005CUL)
#define WL55_RCC_CCIPR            (*(volatile uint32_t *)0x58000088UL)

#define WL55_GPIOA_MODER          (*(volatile uint32_t *)0x48000000UL)
#define WL55_GPIOA_OTYPER         (*(volatile uint32_t *)0x48000004UL)
#define WL55_GPIOA_OSPEEDR        (*(volatile uint32_t *)0x48000008UL)
#define WL55_GPIOA_PUPDR          (*(volatile uint32_t *)0x4800000CUL)
#define WL55_GPIOA_ODR            (*(volatile uint32_t *)0x48000014UL)
#define WL55_GPIOA_BSRR           (*(volatile uint32_t *)0x48000018UL)

#define WL55_GPIOB_MODER          (*(volatile uint32_t *)0x48000400UL)
#define WL55_GPIOB_OTYPER         (*(volatile uint32_t *)0x48000404UL)
#define WL55_GPIOB_OSPEEDR        (*(volatile uint32_t *)0x48000408UL)
#define WL55_GPIOB_PUPDR          (*(volatile uint32_t *)0x4800040CUL)
#define WL55_GPIOB_IDR            (*(volatile uint32_t *)0x48000410UL)
#define WL55_GPIOB_ODR            (*(volatile uint32_t *)0x48000414UL)
#define WL55_GPIOB_BSRR           (*(volatile uint32_t *)0x48000418UL)

#define WL55_GPIOC_MODER          (*(volatile uint32_t *)0x48000800UL)
#define WL55_GPIOC_OTYPER         (*(volatile uint32_t *)0x48000804UL)
#define WL55_GPIOC_OSPEEDR        (*(volatile uint32_t *)0x48000808UL)
#define WL55_GPIOC_PUPDR          (*(volatile uint32_t *)0x4800080CUL)
#define WL55_GPIOC_BSRR           (*(volatile uint32_t *)0x48000818UL)
#define WL55_GPIOC_AFRL           (*(volatile uint32_t *)0x48000820UL)

/* STM32WL55 Internal Flash Registers (FLASHIF_BASE = 0x58004000) */
#define WL55_FLASH_ACR            (*(volatile uint32_t *)0x58004000UL)
#define WL55_FLASH_KEYR           (*(volatile uint32_t *)0x58004008UL)
#define WL55_FLASH_SR             (*(volatile uint32_t *)0x58004010UL)
#define WL55_FLASH_CR             (*(volatile uint32_t *)0x58004014UL)

#define WL55_FLASH_ACR_ICEN       (1UL << 9)
#define WL55_FLASH_ACR_DCEN       (1UL << 10)
#define WL55_FLASH_ACR_ICRST      (1UL << 11)
#define WL55_FLASH_ACR_DCRST      (1UL << 12)

#define WL55_FLASH_SR_EOP         (1UL << 0)
#define WL55_FLASH_SR_ERR_MASK    0x0000C3FAUL
#define WL55_FLASH_SR_BSY         (1UL << 16)
#define WL55_FLASH_SR_CFGBSY      (1UL << 18)
#define WL55_FLASH_SR_PESD        (1UL << 19)

#define WL55_FLASH_CR_PG          (1UL << 0)
#define WL55_FLASH_CR_PER         (1UL << 1)
#define WL55_FLASH_CR_MER         (1UL << 2)
#define WL55_FLASH_CR_PNB_SHIFT   3U
#define WL55_FLASH_CR_PNB_MASK    (0x7FUL << WL55_FLASH_CR_PNB_SHIFT)
#define WL55_FLASH_CR_START       (1UL << 16)
#define WL55_FLASH_CR_LOCK        (1UL << 31)

/* Backup domain & TAMP backup registers (preserved across NRST / WDT reset) */
#define WL55_RCC_APB1ENR1         (*(volatile uint32_t *)0x58000058UL)
#define WL55_PWR_CR1              (*(volatile uint32_t *)0x58000400UL)
#define WL55_TAMP_BKP0R           (*(volatile uint32_t *)0x4000B100UL)
#define WL55_TAMP_BKP1R           (*(volatile uint32_t *)0x4000B104UL)
#define WL55_TAMP_BKP2R           (*(volatile uint32_t *)0x4000B108UL)
#define WL55_TAMP_BKP3R           (*(volatile uint32_t *)0x4000B10CUL)
#define WL55_TAMP_BKP4R           (*(volatile uint32_t *)0x4000B110UL)
#define WL55_TAMP_BKP5R           (*(volatile uint32_t *)0x4000B114UL)

#define GLOBAL_RST_BKP_MAGIC            0x32344852UL /* "24HR" */
#define GLOBAL_RST_BKP_SAVE_INTERVAL_S  10UL
#define RSV_WDT_DOWNTIME_SEC            17U          /* 15s M0+ stall + ~2s NRST reboot */

static void wl55_bkp_domain_enable(void)
{
  WL55_RCC_APB1ENR1 |= (1UL << 10); /* RCC_APB1ENR1_RTCAPBEN */
  (void)WL55_RCC_APB1ENR1;          /* Read-back delay before TAMP/PWR access */
  WL55_PWR_CR1      |= (1UL << 8);  /* PWR_CR1_DBP */
  (void)WL55_PWR_CR1;
}

/* Configure PA0 (EN 5V DC/DC & OCP), PA12 (EN 3V3 DC/DC & OCP), and PC13 (MSN Board EN)
 * as outputs, all initially OFF (LOW) at boot to save power.
 * Also configure PA11 (24h Global Reset) LOW.
 * NOTE: PB8 (external 1.6 s Watchdog WDI) is owned exclusively by the NuttX
 *       kernel thread "ext_wdt" in stm32_boot.c (500 ms alternating toggle).
 */
static void obc_power_rails_init_off(void)
{
  irqstate_t flags = enter_critical_section();

  /* Enable GPIOA (bit 0), GPIOB (bit 1), and GPIOC (bit 2) clocks */
  WL55_RCC_AHB2ENR |= (1UL << 0) | (1UL << 1) | (1UL << 2);

  /* PA11 (24h Global Reset): Output Push-Pull -> LOW (idle; pulsed HIGH every 24h) */
  WL55_GPIOA_BSRR    = (1UL << (11 + 16));
  WL55_GPIOA_MODER   = (WL55_GPIOA_MODER   & ~(3UL << 22)) | (1UL << 22);
  WL55_GPIOA_OTYPER &= ~(1UL << 11);
  WL55_GPIOA_OSPEEDR = (WL55_GPIOA_OSPEEDR & ~(3UL << 22)) | (1UL << 22);
  WL55_GPIOA_PUPDR  &= ~(3UL << 22);
  WL55_GPIOA_BSRR    = (1UL << (11 + 16));

  /* PA8 (EN_UNREG): Output Push-Pull, Pull-Down -> LOW (OFF) */
  WL55_GPIOA_BSRR    = (1UL << (8 + 16));
  WL55_GPIOA_MODER   = (WL55_GPIOA_MODER   & ~(3UL << 16)) | (1UL << 16);
  WL55_GPIOA_OTYPER &= ~(1UL << 8);
  WL55_GPIOA_OSPEEDR = (WL55_GPIOA_OSPEEDR & ~(3UL << 16)) | (1UL << 16);
  WL55_GPIOA_PUPDR   = (WL55_GPIOA_PUPDR   & ~(3UL << 16)) | (2UL << 16);
  WL55_GPIOA_BSRR    = (1UL << (8 + 16));

  /* PA15 (BURNER_SIGNAL): Output Push-Pull, Pull-Down (overrides JTDI) -> LOW (OFF) */
  WL55_GPIOA_BSRR    = (1UL << (15 + 16));
  WL55_GPIOA_MODER   = (WL55_GPIOA_MODER   & ~(3UL << 30)) | (1UL << 30);
  WL55_GPIOA_OTYPER &= ~(1UL << 15);
  WL55_GPIOA_OSPEEDR = (WL55_GPIOA_OSPEEDR & ~(3UL << 30)) | (1UL << 30);
  WL55_GPIOA_PUPDR   = (WL55_GPIOA_PUPDR   & ~(3UL << 30)) | (2UL << 30);
  WL55_GPIOA_BSRR    = (1UL << (15 + 16));

  /* PA0: Output (01b), Push-Pull (0), High Speed (10b), No Pull (00b) -> LOW (OFF) */
  WL55_GPIOA_MODER   = (WL55_GPIOA_MODER   & ~(3UL << 0))  | (1UL << 0);
  WL55_GPIOA_OTYPER &= ~(1UL << 0);
  WL55_GPIOA_OSPEEDR = (WL55_GPIOA_OSPEEDR & ~(3UL << 0))  | (2UL << 0);
  WL55_GPIOA_PUPDR  &= ~(3UL << 0);
  WL55_GPIOA_BSRR    = (1UL << (0 + 16));

  /* PA12: Output (01b), Push-Pull (0), High Speed (10b), No Pull (00b) -> LOW (OFF) */
  WL55_GPIOA_MODER   = (WL55_GPIOA_MODER   & ~(3UL << 24)) | (1UL << 24);
  WL55_GPIOA_OTYPER &= ~(1UL << 12);
  WL55_GPIOA_OSPEEDR = (WL55_GPIOA_OSPEEDR & ~(3UL << 24)) | (2UL << 24);
  WL55_GPIOA_PUPDR  &= ~(3UL << 24);
  WL55_GPIOA_BSRR    = (1UL << (12 + 16));

  /* PC13 (MSN Board EN): Output (01b), Push-Pull (0), High Speed (10b), No Pull (00b) -> LOW (OFF) */
  WL55_GPIOC_MODER   = (WL55_GPIOC_MODER   & ~(3UL << 26)) | (1UL << 26);
  WL55_GPIOC_OTYPER &= ~(1UL << 13);
  WL55_GPIOC_OSPEEDR = (WL55_GPIOC_OSPEEDR & ~(3UL << 26)) | (2UL << 26);
  WL55_GPIOC_PUPDR  &= ~(3UL << 26);
  WL55_GPIOC_BSRR    = (1UL << (13 + 16));

  leave_critical_section(flags);
}

static void ant_en_unreg_set(bool enable)
{
  if (enable)
    {
      WL55_GPIOA_BSRR = (1UL << 8);        /* PA8 HIGH (EN_UNREG ON) */
    }
  else
    {
      WL55_GPIOA_BSRR = (1UL << (8 + 16)); /* PA8 LOW (EN_UNREG OFF) */
    }
}

static void ant_burner_set(bool enable)
{
  if (enable)
    {
      WL55_GPIOA_BSRR = (1UL << 15);        /* PA15 HIGH (BURNER_SIGNAL ON) */
    }
  else
    {
      WL55_GPIOA_BSRR = (1UL << (15 + 16)); /* PA15 LOW (BURNER_SIGNAL OFF) */
    }
}

/* Kill Switch GPIOB pins (from schematic):
 *   PB4  = KILL_SWITCH_EN    (Output)
 *   PB1  = KILL_SWITCH2_+    (Output)
 *   PB2  = KILL_SWITCH2_-    (Output)
 *   PB3  = KILL_SWITCH2_STAT (Input)
 *   PB5  = KILL_SWITCH1_+    (Output)
 *   PB6  = KILL_SWITCH1_-    (Output)
 *   PB7  = KILL_SWITCH1_STAT (Input)
 *   PB13 = KILL_SWITCH_ON    (Input - operational status)
 */
static void obc_kill_switch_init(void)
{
  irqstate_t flags = enter_critical_section();
  WL55_RCC_AHB2ENR |= (1UL << 1); /* GPIOB clock */

  /* Outputs: PB1, PB2, PB4, PB5, PB6 -> Output Push-Pull, LOW */
  static const uint8_t out_pins[] = { 1, 2, 4, 5, 6 };
  for (size_t i = 0; i < sizeof(out_pins); i++)
    {
      uint32_t p = out_pins[i];
      WL55_GPIOB_BSRR    = (1UL << (p + 16U));
      WL55_GPIOB_MODER   = (WL55_GPIOB_MODER   & ~(3UL << (p * 2U))) | (1UL << (p * 2U));
      WL55_GPIOB_OTYPER &= ~(1UL << p);
      WL55_GPIOB_OSPEEDR = (WL55_GPIOB_OSPEEDR & ~(3UL << (p * 2U))) | (1UL << (p * 2U));
      WL55_GPIOB_PUPDR  &= ~(3UL << (p * 2U));
    }

  /* Inputs: PB3 (KS2_STAT), PB7 (KS1_STAT), PB13 (KS_ON) -> Input, No Pull */
  static const uint8_t in_pins[] = { 3, 7, 13 };
  for (size_t i = 0; i < sizeof(in_pins); i++)
    {
      uint32_t p = in_pins[i];
      WL55_GPIOB_MODER &= ~(3UL << (p * 2U));
      WL55_GPIOB_PUPDR &= ~(3UL << (p * 2U));
    }

  leave_critical_section(flags);
}

static bool obc_kill_switch_control(bool enable)
{
  obc_kill_switch_init();

  uint8_t status1_init = (uint8_t)((WL55_GPIOB_IDR >> 7)  & 1UL); /* PB7: KILL_SWITCH1_STAT */
  uint8_t status2_init = (uint8_t)((WL55_GPIOB_IDR >> 3)  & 1UL); /* PB3: KILL_SWITCH2_STAT */
  uint8_t ks_on_init   = (uint8_t)((WL55_GPIOB_IDR >> 13) & 1UL); /* PB13: KILL_SWITCH_ON */

  printf("[OBC_MAIN] [KILL_SW] Initial: KS1_STAT(PB7)=%u KS2_STAT(PB3)=%u KS_ON(PB13)=%u\n",
         status1_init, status2_init, ks_on_init);

  /* Step 1: Enable KILL_SWITCH_EN (PB4) */
  WL55_GPIOB_BSRR = (1UL << 4);
  usleep(2000);

  /* Step 2: Drive KILL_SWITCH2_+ (PB1) & KILL_SWITCH2_- (PB2), then read KILL_SWITCH2_STAT (PB3) */
  if (enable)
    {
      WL55_GPIOB_BSRR = (1UL << (2 + 16)); /* PB2 = LOW */
      WL55_GPIOB_BSRR = (1UL << 1);        /* PB1 = HIGH */
    }
  else
    {
      WL55_GPIOB_BSRR = (1UL << (1 + 16)); /* PB1 = LOW */
      WL55_GPIOB_BSRR = (1UL << 2);        /* PB2 = HIGH */
    }
  usleep(5000);
  uint8_t status2 = (uint8_t)((WL55_GPIOB_IDR >> 3) & 1UL);

  /* Step 3: Drive KILL_SWITCH1_+ (PB5) & KILL_SWITCH1_- (PB6), then read KILL_SWITCH1_STAT (PB7) */
  if (enable)
    {
      WL55_GPIOB_BSRR = (1UL << (6 + 16)); /* PB6 = LOW */
      WL55_GPIOB_BSRR = (1UL << 5);        /* PB5 = HIGH */
    }
  else
    {
      WL55_GPIOB_BSRR = (1UL << (5 + 16)); /* PB5 = LOW */
      WL55_GPIOB_BSRR = (1UL << 6);        /* PB6 = HIGH */
    }
  usleep(10000);
  uint8_t status1 = (uint8_t)((WL55_GPIOB_IDR >> 7) & 1UL);

  /* Step 4: Disable KILL_SWITCH_EN (PB4 = LOW) and check KILL_SWITCH_ON (PB13) */
  WL55_GPIOB_BSRR = (1UL << (4 + 16));
  usleep(2000);
  uint8_t ks_on = (uint8_t)((WL55_GPIOB_IDR >> 13) & 1UL);

  printf("[OBC_MAIN] [KILL_SW] %s -> KS1_STAT(PB7)=%u KS2_STAT(PB3)=%u KS_ON(PB13)=%u (%s)\n",
         enable ? "ENABLED" : "DISABLED",
         status1, status2, ks_on,
         ks_on ? "OPERATIONAL" : "NOT_OPERATIONAL");
  return enable ? (ks_on != 0U) : (ks_on == 0U);
}

/* On command: first power ON PA0 (5V DC/DC) and PA12 (3.3V DC/DC), then trigger PC13 (MSN Board).
 * On finish: power OFF PC13, PA12 (3.3V), and PA0 (5V) to save power.
 */
static void obc_msn_power(bool enable)
{
  if (enable)
    {
      irqstate_t flags = enter_critical_section();

      /* Ensure GPIOA/GPIOC clocks are active; only touch MODER/OTYPER/PUPDR
       * if a pin is not already configured as output push-pull (avoids
       * unnecessary RMW races on shared GPIOA/GPIOC registers with CPU2). */
      WL55_RCC_AHB2ENR |= (1UL << 0) | (1UL << 2);
      if ((WL55_GPIOA_MODER & ((3UL << 0) | (3UL << 24))) != ((1UL << 0) | (1UL << 24)))
        {
          WL55_GPIOA_MODER   = (WL55_GPIOA_MODER & ~((3UL << 0) | (3UL << 24))) | (1UL << 0) | (1UL << 24);
          WL55_GPIOA_OTYPER &= ~((1UL << 0) | (1UL << 12));
          WL55_GPIOA_PUPDR  &= ~((3UL << 0) | (3UL << 24));
        }
      if ((WL55_GPIOC_MODER & (3UL << 26)) != (1UL << 26))
        {
          WL55_GPIOC_MODER   = (WL55_GPIOC_MODER & ~(3UL << 26)) | (1UL << 26);
          WL55_GPIOC_OTYPER &= ~(1UL << 13);
          WL55_GPIOC_PUPDR  &= ~(3UL << 26);
        }

      /* 1. Enable 5V (PA0) and 3.3V (PA12) DC/DC & OCP rails first */
      WL55_GPIOA_BSRR = (1UL << 0) | (1UL << 12);
      leave_critical_section(flags);

      usleep(5000); /* 5 ms DC/DC rail settle */

      /* 2. Trigger PC13 (MSN Board EN) ON */
      WL55_GPIOC_BSRR = (1UL << 13);

      printf("[OBC] Rails ON check: PA0_MODER=%lu PA0_ODR=%lu PA12_ODR=%lu\n",
             (unsigned long)(WL55_GPIOA_MODER & 0x3UL),
             (unsigned long)(WL55_GPIOA_ODR & 0x1UL),
             (unsigned long)((WL55_GPIOA_ODR >> 12) & 0x1UL));
    }
  else
    {
      /* Disable PC13 (MSN Board) first, then 3.3V (PA12) and 5V (PA0) */
      WL55_GPIOC_BSRR = (1UL << (13 + 16));
      WL55_GPIOA_BSRR = (1UL << (0 + 16)) | (1UL << (12 + 16));
    }
}

/* EPDM power: ONLY enable 3.3V (PA12) and MSN Board (PC13) — keep 5V (PA0) OFF */
static void obc_msn_power_3v3_only(bool enable)
{
  if (enable)
    {
      irqstate_t flags = enter_critical_section();

      WL55_RCC_AHB2ENR |= (1UL << 0) | (1UL << 2);
      if ((WL55_GPIOA_MODER & ((3UL << 0) | (3UL << 24))) != ((1UL << 0) | (1UL << 24)))
        {
          WL55_GPIOA_MODER   = (WL55_GPIOA_MODER & ~((3UL << 0) | (3UL << 24))) | (1UL << 0) | (1UL << 24);
          WL55_GPIOA_OTYPER &= ~((1UL << 0) | (1UL << 12));
          WL55_GPIOA_PUPDR  &= ~((3UL << 0) | (3UL << 24));
        }
      if ((WL55_GPIOC_MODER & (3UL << 26)) != (1UL << 26))
        {
          WL55_GPIOC_MODER   = (WL55_GPIOC_MODER & ~(3UL << 26)) | (1UL << 26);
          WL55_GPIOC_OTYPER &= ~(1UL << 13);
          WL55_GPIOC_PUPDR  &= ~(3UL << 26);
        }

      /* Keep PA0 (5V) OFF, enable PA12 (3.3V) ONLY */
      WL55_GPIOA_BSRR = (1UL << (0 + 16)) | (1UL << 12);
      leave_critical_section(flags);

      usleep(5000);

      /* Trigger PC13 (MSN Board EN) ON */
      WL55_GPIOC_BSRR = (1UL << 13);

      printf("[OBC] EPDM Rails ON (3.3V ONLY): PA0(5V)=%lu PA12(3V3)=%lu PC13(MSN)=1\n",
             (unsigned long)(WL55_GPIOA_ODR & 0x1UL),
             (unsigned long)((WL55_GPIOA_ODR >> 12) & 0x1UL));
    }
  else
    {
      WL55_GPIOC_BSRR = (1UL << (13 + 16));
      WL55_GPIOA_BSRR = (1UL << (0 + 16)) | (1UL << (12 + 16));
    }
}

#define WL55_LPUART1_CR1          (*(volatile uint32_t *)0x40008000UL)
#define WL55_LPUART1_CR2          (*(volatile uint32_t *)0x40008004UL)
#define WL55_LPUART1_CR3          (*(volatile uint32_t *)0x40008008UL)
#define WL55_LPUART1_BRR          (*(volatile uint32_t *)0x4000800CUL)
#define WL55_LPUART1_RQR          (*(volatile uint32_t *)0x40008018UL)
#define WL55_LPUART1_ISR          (*(volatile uint32_t *)0x4000801CUL)
#define WL55_LPUART1_ICR          (*(volatile uint32_t *)0x40008020UL)
#define WL55_LPUART1_PRESC        (*(volatile uint32_t *)0x4000802CUL)

static void lpuart1_pc0_pc1_hw_setup(void)
{
  irqstate_t flags = enter_critical_section();

  /* 1. Enable GPIOC (AHB2 bit 2) and LPUART1 (APB1ENR2 bit 0) clocks;
   *    select PCLK1 (48 MHz, bits 11:10 = 00) for LPUART1 clock source.
   */
  WL55_RCC_AHB2ENR  |= (1UL << 2);
  WL55_RCC_APB1ENR2 |= (1UL << 0);
  WL55_RCC_CCIPR    &= ~(3UL << 10);

  /* 2. Configure PC0 = LPUART1_RX (AF8) and PC1 = LPUART1_TX (AF8):
   *    - MODER   : Alternate Function (10b) on PC0 (bits 1:0) & PC1 (bits 3:2)
   *    - OTYPER  : Push-Pull (0b) on PC0 & PC1
   *    - OSPEEDR : Very High Speed (11b) on PC0 & PC1
   *    - PUPDR   : Pull-Up (01b) on PC0 & PC1 so RX never floats
   *    - AFRL    : AF8 (1000b) on PC0 (bits 3:0) & PC1 (bits 7:4)
   */
  WL55_GPIOC_MODER   = (WL55_GPIOC_MODER   & ~0x0FUL) | 0x0AUL;
  WL55_GPIOC_OTYPER &= ~0x03UL;
  WL55_GPIOC_OSPEEDR |= 0x0FUL;
  WL55_GPIOC_PUPDR   = (WL55_GPIOC_PUPDR   & ~0x0FUL) | 0x05UL;
  WL55_GPIOC_AFRL    = (WL55_GPIOC_AFRL    & ~0xFFUL) | 0x88UL;

  /* 3. Unlock LPUART1 (UE=0) so BRR/CR1/CR2/CR3/FIFOEN can be written,
   *    enable the 8-byte hardware RX/TX FIFO (CR1 bit 29 = FIFOEN) for 8x
   *    overrun margin against IRQ latency at 115200 bps, preserve NuttX
   *    interrupt mask (RXNEIE), set 115200 8N1 (BRR=106667), enable OVRDIS
   *    (CR3 bit 12) so Overrun never stalls RX, flush RX, and enable.
   */
  uint32_t saved_ie = WL55_LPUART1_CR1 & 0x000001F0UL;
  WL55_LPUART1_CR1   = 0;
  WL55_LPUART1_CR2   = 0;
  WL55_LPUART1_CR3   = (1UL << 12); /* OVRDIS */
  WL55_LPUART1_PRESC = 0;
  WL55_LPUART1_BRR   = 106667UL;    /* (256 * 48,000,000) / 115,200 */
  WL55_LPUART1_CR1   = (1UL << 29); /* FIFOEN must be set while UE=0 (RM0453) */
  WL55_LPUART1_RQR   = (1UL << 3);  /* RXFRQ: flush hardware RX */
  WL55_LPUART1_ICR   = 0xFFFFFFFFUL;
  WL55_LPUART1_CR1   = (1UL << 29) | saved_ie | (1UL << 5) | (1UL << 3) | (1UL << 2) | (1UL << 0);

  leave_critical_section(flags);
}

/****************************************************************************
 * Name: camera_capture_via_lpuart1
 *
 * Description:
 *   Turns on camera/ADCS power rails, opens LPUART1 (PC0 RX / PC1 TX,
 *   /dev/ttyS1 @ 115200 8N1 Raw), performs "MSN" -> "MSN" handshake with
 *   ADCS, and then:
 *     - When is_dummy == false (Real Camera Capture):
 *       Sends 0xCA trigger byte to ADCS and waits up to 30 seconds per image
 *       for up to two JPEG photos (FFD8 ... FFD9), storing into
 *       /mnt/camera/capture_01.raw and /mnt/camera/capture_02.raw.
 *     - When is_dummy == true (Dummy Camera Capture):
 *       Sends "CAM" command to ADCS and waits up to 30 seconds for the dummy
 *       JPEG photo (FFD8 ... FFD9) sent by ADCS, storing into the same Flash
 *       CAM partition (/mnt/camera/capture_01.raw).
 ****************************************************************************/

static size_t camera_lpuart1_op(const uint8_t *tx_cmd, size_t tx_len,
                                bool expect_logs, bool expect_photos)
{
  const int max_photos = expect_photos ? 2 : 0; /* Capture 2 JPEG images (RGB + NIR, FFD8..FFD9 x2) */
  g_camera_capture_active = true;
  g_cam_rb_drops = 0;
  rb_init();
  storage_reset_last_final_stats(STORAGE_PART_CAM_RGB);
  storage_reset_last_final_stats(STORAGE_PART_CAM_NIR);
  storage_reset_last_final_stats(STORAGE_PART_CAM_LOG);

  /* Flush any pending HK writes/mounts BEFORE pre-mounting CAM RGB/LOG so
   * LittleFS mount latency never delays handshake or drops LPUART1 bytes. */
  storage_rb_flush();
  int rgb_prep_ret = -1;
  if (expect_logs)
    {
      storage_set_hold_mount(true);
      storage_prepare_partition(STORAGE_PART_CAM_LOG, true, NULL);
    }
  else if (expect_photos)
    {
      storage_set_hold_mount(true);
      rgb_prep_ret = storage_prepare_partition(STORAGE_PART_CAM_RGB, true, NULL);
      if (rgb_prep_ret < 0)
        {
          printf("[OBC_MAIN] WARNING: Pre-mount CAM_RGB failed (ret=%d) -> will retry on Photo 1 SOI\n",
                 rgb_prep_ret);
        }
    }

  /* 1. First enable PA0 (5V DC/DC) & PA12 (3.3V DC/DC), then trigger PC13 (MSN Board EN) */
  printf("\n[OBC] Power ON: PA0(5V), PA12(3V3), PC13(MSN) (Camera)\n");
  obc_msn_power(true);

  int fd = open(CAM_UART_DEV, O_RDWR | O_NOCTTY | O_NONBLOCK);
  if (fd < 0)
    {
      printf("[OBC] Error: UART %s open failed (errno=%d)\n", CAM_UART_DEV, errno);
      printf("[OBC] Power OFF: PC13(MSN), PA12(3V3), PA0(5V)\n");
      storage_set_hold_mount(false);
      storage_rb_flush();
      obc_msn_power(false);
      g_camera_capture_active = false;
      return 0;
    }
  else
    {
      struct termios tio;
      if (tcgetattr(fd, &tio) == 0)
        {
          cfmakeraw(&tio);
          cfsetspeed(&tio, B115200);
          tio.c_cflag |= (CLOCAL | CREAD);
          tio.c_cflag &= ~PARENB;
          tio.c_cflag &= ~CSTOPB;
          tio.c_cflag &= ~CSIZE;
          tio.c_cflag |= CS8;
          tio.c_cc[VMIN]  = 0;
          tio.c_cc[VTIME] = 0;
          tcsetattr(fd, TCSANOW, &tio);
        }

      /* Configure LPUART1 hardware on PC0 (RX, AF8) and PC1 (TX, AF8) @ 115200 8N1 */
      lpuart1_pc0_pc1_hw_setup();

      /* Allow 5V / 3.3V power rails and camera MCU to stabilize, then flush any power-up glitch bytes */
      usleep(200000); /* 200 ms power rail & camera boot stabilization */
      lpuart1_pc0_pc1_hw_setup();
      tcflush(fd, TCIOFLUSH);

      /* 2. Handshake: Send "MSN" command and verify "MSN" response */
      bool handshake_ok = false;
      const char msn_handshake_cmd[] = "MSN";
      int hs_attempts = 16; /* Up to 16 attempts, 500 ms each = 8s total */

      while (hs_attempts-- > 0 && !handshake_ok)
        {
          if (WL55_LPUART1_ISR & 0x0FUL)
            {
              WL55_LPUART1_ICR = 0x0FUL;
            }
          tcflush(fd, TCIOFLUSH);
          write(fd, msn_handshake_cmd, 3);

          struct timespec hs_start;
          clock_gettime(CLOCK_MONOTONIC, &hs_start);
          int match_idx = 0;

          while (cam_elapsed_ms(&hs_start) < 500)
            {
              if (WL55_LPUART1_ISR & 0x0FUL)
                {
                  WL55_LPUART1_ICR = 0x0FUL;
                }

              struct pollfd hs_pfd;
              hs_pfd.fd = fd;
              hs_pfd.events = POLLIN;

              if (poll(&hs_pfd, 1, 50) > 0 && (hs_pfd.revents & POLLIN))
                {
                  uint8_t ch = 0;
                  if (read(fd, &ch, 1) == 1)
                    {
                      if (match_idx == 0 && ch == 'M')
                        {
                          match_idx = 1;
                        }
                      else if (match_idx == 1 && ch == 'S')
                        {
                          match_idx = 2;
                        }
                      else if (match_idx == 2 && ch == 'N')
                        {
                          match_idx = 3;
                          handshake_ok = true;
                          break;
                        }
                      else
                        {
                          match_idx = (ch == 'M') ? 1 : 0;
                        }
                    }
                }
            }
        }

      if (!handshake_ok)
        {
          printf("[OBC] Handshake 'MSN' FAILED\n");
          printf("[OBC] Power OFF: PC13(MSN), PA12(3V3), PA0(5V)\n");
          close(fd);
          storage_set_hold_mount(false);
          storage_rb_flush();
          obc_msn_power(false);
          g_camera_capture_active = false;
          return 0;
        }

      printf("[OBC] Handshake 'MSN' OK\n");

      /* Allow ADCS MCU to prepare for command, then clear UART */
      usleep(50000);
      tcflush(fd, TCIOFLUSH);

      /* 3. Send camera command over LPUART1 and enter receiving mode */
      write(fd, tx_cmd, tx_len);
      if (tx_len == 3)
        {
          printf("[OBC] Triggered 0x%02X 0x%02X 0x%02X (Camera) -> waiting for data...\n",
                 tx_cmd[0], tx_cmd[1], tx_cmd[2]);
        }
      else
        {
          printf("[OBC] Triggered 0x%02X (Camera) -> waiting for data...\n", tx_cmd[0]);
        }

      if (!expect_logs && !expect_photos)
        {
          /* Delete camera payload flash command (0xCD): allow ADCS/CAM to execute */
          usleep(3500000);
          close(fd);
          storage_set_hold_mount(false);
          storage_rb_flush();
          obc_msn_power(false);
          g_camera_capture_active = false;
          printf("[OBC] Camera payload delete (0x%02X) completed\n", tx_cmd[0]);
          return 1;
        }

      size_t photo1_len = 0;
      size_t photo2_len = 0;
      size_t cam_log_len = 0;
      size_t total_lpuart_rx = 0;
      uint32_t lpuart_ore_cnt = 0;
      uint32_t photo1_soi_ms = 0;
      uint32_t photo2_soi_ms = 0;
      bool rgb_prep_queued = (rgb_prep_ret == 0);
      bool nir_prep_queued = false;

      uint8_t rx_buf[256];
      uint8_t write_buf[512];
      size_t write_buf_len = 0;
      size_t eoi_write_buf_len = 0;
      size_t eoi_captured_len = 0;

      int current_photo = 1;
      bool in_cam_log = false;
      uint8_t cam_log_cad9 = 0;
      bool in_photo = false;
      bool seen_eoi = false;
      unsigned int eoi_count = 0;
      size_t non_pad_after_eoi = 0;
      uint8_t prev_b = 0;
      size_t current_captured_len = 0;

      if (expect_photos)
        {
          printf("[OBC_MAIN] [CAMERA LPUART1] Waiting up to %d ms for %sPhoto 1 SOI (0xFFD8) -> %s\n",
                 CAM_SOI_WAIT_MS, expect_logs ? "CAM_LOG (0xCAD8) / " : "", CAM_FLASH_STORAGE_PATH);
        }
      else
        {
          printf("[OBC_MAIN] [CAMERA LPUART1] Waiting up to %d ms for CAM_LOG (0xCAD8) -> /mnt/cam_log/cam_log.bin\n",
                 CAM_SOI_WAIT_MS);
        }

      struct pollfd pfd;
      pfd.fd = fd;
      pfd.events = POLLIN;

      struct timespec t_total_start;
      struct timespec t_photo_start;
      struct timespec t_last;
      struct timespec t_last_eoi;
      clock_gettime(CLOCK_MONOTONIC, &t_total_start);
      t_photo_start = t_total_start;
      t_last = t_total_start;
      t_last_eoi = t_total_start;

      bool adcs_nack = false;

      bool cam_log_done = false;
      bool waiting_post_log = false;
      struct timespec t_post_log_start = t_total_start;
      while ((expect_photos ? (current_photo <= max_photos || waiting_post_log) : !cam_log_done) && !adcs_nack)
        {
          uint32_t isr_err = WL55_LPUART1_ISR & 0x0FUL;
          if (isr_err)
            {
              if (isr_err & (1UL << 3))
                {
                  lpuart_ore_cnt++;
                }
              WL55_LPUART1_ICR = 0x0FUL;
            }

          /* Overall session timeout */
          if (cam_elapsed_ms(&t_total_start) >= CAM_TOTAL_TIMEOUT_MS)
            {
              printf("[OBC_MAIN] [CAMERA LPUART1] Timeout: %d ms total capture window elapsed\n",
                     CAM_TOTAL_TIMEOUT_MS);
              break;
            }

          /* Trailing post-NIR CAM_LOG wait timeout (6000 ms max) */
          if (waiting_post_log && !in_cam_log &&
              cam_elapsed_ms(&t_post_log_start) >= 6000)
            {
              waiting_post_log = false;
              break;
            }

          /* Waiting for SOI (0xFF 0xD8):
           * - Image 1: wait CAM_SOI_WAIT_MS after sending command.
           * - Image 2: wait CAM_SOI_WAIT_MS AFTER Image 1 was received.
           * If nothing is received within CAM_SOI_WAIT_MS, stop immediately. */
          if (!in_photo && !in_cam_log && (!cam_log_done || expect_photos) && !waiting_post_log &&
              cam_elapsed_ms(&t_photo_start) >= CAM_SOI_WAIT_MS)
            {
              if (current_photo == 1)
                {
                  printf("[OBC_MAIN] [CAMERA LPUART1] Timeout: nothing received in %d ms for Image 1 -> Stopping!\n",
                         CAM_SOI_WAIT_MS);
                }
              else
                {
                  printf("[OBC_MAIN] [CAMERA LPUART1] Timeout: nothing received in %d ms after Image 1 for Image 2 -> Stopping!\n",
                         CAM_SOI_WAIT_MS);
                }
              break;
            }

          /* Post-EOI check: after seeing FFD9, finalize immediately when 5x FFD9
           * is received, or after CAM_POST_EOI_SILENCE_MS with no non-padding bytes. */
          if (in_photo && seen_eoi && non_pad_after_eoi == 0 &&
              (eoi_count >= 5 ||
               cam_elapsed_ms(&t_last_eoi) >= CAM_POST_EOI_SILENCE_MS))
            {
              write_buf_len = eoi_write_buf_len;
              current_captured_len = eoi_captured_len;
              flush_cam_write_buf_to_rb((uint32_t)current_photo, write_buf, &write_buf_len, true);
              sem_post(&g_telemetry_sem);

              if (current_photo == 1)
                {
                  photo1_len = current_captured_len;
                  if (max_photos == 1)
                    {
                      current_photo = 2;
                      in_photo = false;
                      break;
                    }
                  current_photo = 2;
                  in_photo = false;
                  seen_eoi = false;
                  eoi_count = 0;
                  non_pad_after_eoi = 0;
                  prev_b = 0;
                  /* Queue CAM NIR mount/align NON-BLOCKING so obc_main returns to
                   * poll(LPUART1) immediately (<0.1 ms) and NEVER drops NIR's FFD8
                   * during MSN_BUS's 2500 ms inter-image pause (camera_MSN2's 2000 ms gap).
                   * Also avoid blocking printf() here between Photo 1 and Photo 2. */
                  if (storage_rb_push(STORAGE_PART_CAM_NIR, STORAGE_FLAG_ALIGN128, NULL, 0) == 0)
                    {
                      nir_prep_queued = true;
                    }
                  /* Start fresh wait timer for Image 2 AFTER Image 1 is received */
                  clock_gettime(CLOCK_MONOTONIC, &t_photo_start);
                  t_last = t_photo_start;
                  continue;
                }
              else
                {
                  photo2_len = current_captured_len;
                  current_photo = 3;
                  in_photo = false;
                  seen_eoi = false;
                  eoi_count = 0;
                  non_pad_after_eoi = 0;
                  prev_b = 0;
                  if (expect_logs && cam_log_len == 0)
                    {
                      waiting_post_log = true;
                      clock_gettime(CLOCK_MONOTONIC, &t_post_log_start);
                      continue;
                    }
                  break;
                }
            }

          /* Inside photo data stream: silence timeout if camera stalls mid-image */
          if (in_photo && cam_elapsed_ms(&t_last) >= CAM_IDLE_TIMEOUT_MS)
            {
              printf("[OBC_MAIN] [CAMERA LPUART1] Timeout: camera silent for %d ms during Photo %d\n",
                     CAM_IDLE_TIMEOUT_MS, current_photo);
              break;
            }

          if (poll(&pfd, 1, 20) <= 0 || (pfd.revents & POLLIN) == 0)
            {
              if (rb_count() > 0)
                {
                  sem_post(&g_telemetry_sem);
                }
              continue;
            }

          ssize_t n = read(fd, rx_buf, sizeof(rx_buf));
          if (n > 0)
            {
              total_lpuart_rx += (size_t)n;
              clock_gettime(CLOCK_MONOTONIC, &t_last);

              for (ssize_t i = 0; i < n; i++)
                {
                  uint8_t b = rx_buf[i];

                  if (!in_photo)
                    {
                      if (in_cam_log)
                        {
                          write_buf[write_buf_len++] = b;
                          cam_log_len++;
                          if (write_buf_len >= (CHUNK_SIZE + 2))
                            {
                              push_cam_chunk_to_rb(3, write_buf, CHUNK_SIZE, 0, 0);
                              write_buf_len -= CHUNK_SIZE;
                              memmove(write_buf, &write_buf[CHUNK_SIZE], write_buf_len);
                            }
                          if (prev_b == 0xCA && b == 0xD9)
                            {
                              cam_log_cad9++;
                              if (cam_log_cad9 >= 5)
                                {
                                  flush_cam_write_buf_to_rb(3, write_buf, &write_buf_len, true);
                                  in_cam_log = false;
                                  cam_log_done = true;
                                  prev_b = 0;
                                  if (!expect_photos || waiting_post_log)
                                    {
                                      waiting_post_log = false;
                                      break;
                                    }
                                  /* Log arrived first: pre-mount CAM_RGB non-blocking for Photo 1 */
                                  if (storage_rb_push(STORAGE_PART_CAM_RGB, STORAGE_FLAG_ALIGN128, NULL, 0) == 0)
                                    {
                                      rgb_prep_queued = true;
                                    }
                                  clock_gettime(CLOCK_MONOTONIC, &t_photo_start);
                                  t_last = t_photo_start;
                                  continue;
                                }
                            }
                          else if (prev_b == 0xFF && b == 0xD8)
                            {
                              if (write_buf_len >= 2)
                                {
                                  write_buf_len -= 2;
                                }
                              flush_cam_write_buf_to_rb(3, write_buf, &write_buf_len, true);
                              in_cam_log = false;
                              /* Fall through to start Photo 1 below */
                            }
                          else
                            {
                              prev_b = b;
                              continue;
                            }
                        }

                      if (!in_cam_log && expect_logs && prev_b == 0xCA && b == 0xD8)
                        {
                          in_cam_log = true;
                          cam_log_cad9 = 0;
                          write_buf_len = 0;
                          push_cam_chunk_to_rb(3, NULL, 0, 0, 1);
                          write_buf[write_buf_len++] = 0xCA;
                          write_buf[write_buf_len++] = 0xD8;
                          cam_log_len += 2;
                          prev_b = b;
                          continue;
                        }

                      /* Detect SOI: 0xFF followed by 0xD8 (MSN_BUS / camera_MSN2 never send
                       * a single-byte 0xEE NACK, so ignore non-SOI bytes before FFD8). */
                      if (expect_photos && prev_b == 0xFF && b == 0xD8)
                        {
                          in_photo = true;
                          seen_eoi = false;
                          eoi_count = 0;
                          non_pad_after_eoi = 0;
                          current_captured_len = 2;
                          write_buf_len = 0;

                          if (current_photo == 1)
                            {
                              photo1_soi_ms = cam_elapsed_ms(&t_photo_start);
                              if (!rgb_prep_queued ||
                                  storage_get_active_part() != STORAGE_PART_CAM_RGB)
                                {
                                  push_cam_chunk_to_rb(1, NULL, 0, 0, 1);
                                  rgb_prep_queued = true;
                                }
                            }
                          else
                            {
                              photo2_soi_ms = cam_elapsed_ms(&t_photo_start);
                              if (!nir_prep_queued)
                                {
                                  push_cam_chunk_to_rb(2, NULL, 0, 0, 1);
                                  nir_prep_queued = true;
                                }
                            }

                          write_buf[write_buf_len++] = 0xFF;
                          write_buf[write_buf_len++] = 0xD8;
                        }
                    }
                  else
                    {
                      /* Currently inside photo: append byte to local burst buffer */
                      write_buf[write_buf_len++] = b;
                      current_captured_len++;

                      if (!seen_eoi)
                        {
                          /* Keep last 2 bytes in write_buf so marker detection has full context */
                          if (write_buf_len >= (CHUNK_SIZE + 2))
                            {
                              push_cam_chunk_to_rb((uint32_t)current_photo, write_buf, CHUNK_SIZE, 0, 0);
                              write_buf_len -= CHUNK_SIZE;
                              memmove(write_buf, &write_buf[CHUNK_SIZE], write_buf_len);
                            }

                          /* Detect first JPEG EOI: 0xFF followed by 0xD9 */
                          if (prev_b == 0xFF && b == 0xD9)
                            {
                              seen_eoi = true;
                              eoi_count = 1;
                              non_pad_after_eoi = 0;
                              eoi_write_buf_len = write_buf_len;
                              eoi_captured_len = current_captured_len;
                              clock_gettime(CLOCK_MONOTONIC, &t_last_eoi);
                            }
                        }
                      else
                        {
                          /* Already saw at least one 0xFFD9 in this photo!
                           * Camera may send 0xFFD9 multiple times (~5 times) and then start
                           * the second image with 0xFFD8. */
                          if (prev_b == 0xFF && b == 0xD9)
                            {
                              eoi_count++;
                              clock_gettime(CLOCK_MONOTONIC, &t_last_eoi);
                              if (non_pad_after_eoi == 0)
                                {
                                  /* Repeated trailing 0xFFD9: collapse duplicate 0xFFD9 */
                                  write_buf_len = eoi_write_buf_len;
                                  current_captured_len = eoi_captured_len;
                                  if (eoi_count >= 5)
                                    {
                                      prev_b = b;
                                      break;
                                    }
                                }
                              else
                                {
                                  /* Real data existed before this 0xFFD9: advance EOI position */
                                  eoi_write_buf_len = write_buf_len;
                                  eoi_captured_len = current_captured_len;
                                  non_pad_after_eoi = 0;
                                }
                            }
                          else if (prev_b == 0xFF && b == 0xD8)
                            {
                              /* Next image SOI (0xFFD8) arrived immediately after Photo 1's 0xFFD9s! */
                              write_buf_len = eoi_write_buf_len;
                              current_captured_len = eoi_captured_len;
                              flush_cam_write_buf_to_rb((uint32_t)current_photo, write_buf, &write_buf_len, true);
                              sem_post(&g_telemetry_sem);

                              if (current_photo == 1 && max_photos >= 2)
                                {
                                  photo1_len = current_captured_len;
                                  current_photo = 2;
                                  in_photo = true;
                                  seen_eoi = false;
                                  eoi_count = 0;
                                  non_pad_after_eoi = 0;
                                  current_captured_len = 2;
                                  write_buf_len = 0;

                                  push_cam_chunk_to_rb(2, NULL, 0, 0, 1);
                                  nir_prep_queued = true;
                                  photo2_soi_ms = 0;
                                  write_buf[write_buf_len++] = 0xFF;
                                  write_buf[write_buf_len++] = 0xD8;

                                  clock_gettime(CLOCK_MONOTONIC, &t_photo_start);
                                  t_last = t_photo_start;
                                }
                              else
                                {
                                  if (current_photo == 1)
                                    {
                                      photo1_len = current_captured_len;
                                    }
                                  else
                                    {
                                      photo2_len = current_captured_len;
                                    }
                                  current_photo = max_photos + 1;
                                  in_photo = false;
                                  break;
                                }
                            }
                          else
                            {
                              if (b != 0xFF && b != 0x00 && b != 0xD9)
                                {
                                  non_pad_after_eoi++;
                                }

                              /* If real image data continues past an embedded 0xFFD9, resume normal streaming */
                              if (write_buf_len >= (CHUNK_SIZE + 16))
                                {
                                  if (non_pad_after_eoi > 0)
                                    {
                                      seen_eoi = false;
                                      non_pad_after_eoi = 0;
                                      push_cam_chunk_to_rb((uint32_t)current_photo, write_buf, CHUNK_SIZE, 0, 0);
                                      write_buf_len -= CHUNK_SIZE;
                                      memmove(write_buf, &write_buf[CHUNK_SIZE], write_buf_len);
                                    }
                                  else
                                    {
                                      /* Only padding after EOI: rewind to EOI */
                                      write_buf_len = eoi_write_buf_len;
                                      current_captured_len = eoi_captured_len;
                                    }
                                }
                            }
                        }
                    }

                  prev_b = b;
                }
            }
        }

      /* If loop exited while still in_photo, flush any captured data to ring buffer */
      if (in_photo && current_photo <= max_photos)
        {
          if (seen_eoi && non_pad_after_eoi == 0)
            {
              write_buf_len = eoi_write_buf_len;
              current_captured_len = eoi_captured_len;
            }
          flush_cam_write_buf_to_rb((uint32_t)current_photo, write_buf, &write_buf_len, true);
          if (current_photo == 1)
            {
              photo1_len = current_captured_len;
            }
          else if (current_photo == 2)
            {
              photo2_len = current_captured_len;
            }
        }

      /* Flush any pending CAM_LOG data BEFORE draining ring buffer and closing files */
      if (in_cam_log && write_buf_len > 0)
        {
          flush_cam_write_buf_to_rb(3, write_buf, &write_buf_len, true);
          in_cam_log = false;
        }

      close(fd);

      /* Ensure all ring buffer chunks are drained and synced to Flash CAM partition */
      storage_set_hold_mount(false);
      sem_post(&g_telemetry_sem);
      for (int wait_rb = 0; wait_rb < 1000 && !rb_empty(); wait_rb++)
        {
          usleep(10000);
        }
      cam_rb_close_all_files();

      /* Mission finished: Disable PC13 (MSN), PA12 (3.3V), and PA0 (5V) to save power */
      size_t rgb_written = storage_get_last_final_written(STORAGE_PART_CAM_RGB);
      long   rgb_file_sz = storage_get_last_final_filesize(STORAGE_PART_CAM_RGB);
      size_t nir_written = storage_get_last_final_written(STORAGE_PART_CAM_NIR);
      long   nir_file_sz = storage_get_last_final_filesize(STORAGE_PART_CAM_NIR);
      size_t log_written = storage_get_last_final_written(STORAGE_PART_CAM_LOG);
      long   log_file_sz = storage_get_last_final_filesize(STORAGE_PART_CAM_LOG);

      printf("[OBC] Power OFF: PC13(MSN), PA12(3V3), PA0(5V)\n");
      printf("[OBC_MAIN] [CAMERA SUMMARY] LPUART1 RX=%u B | ore=%lu | rb_drops=%lu | "
             "LOG rx=%u B flash=+%u B (file=%ld B) | "
             "RGB rx=%u B flash=+%u B (file=%ld B, SOI@%lu ms) | "
             "NIR rx=%u B flash=+%u B (file=%ld B, SOI@%lu ms)\n",
             (unsigned)total_lpuart_rx, (unsigned long)lpuart_ore_cnt,
             (unsigned long)g_cam_rb_drops,
             (unsigned)cam_log_len, (unsigned)log_written, log_file_sz,
             (unsigned)photo1_len, (unsigned)rgb_written, rgb_file_sz, (unsigned long)photo1_soi_ms,
             (unsigned)photo2_len, (unsigned)nir_written, nir_file_sz, (unsigned long)photo2_soi_ms);
      obc_msn_power(false);
      usleep(50000); /* 50 ms stabilization */
      g_camera_capture_active = false;

      long flash_sz1 = (rgb_file_sz > 0) ? rgb_file_sz : 0;
      long flash_sz2 = (nir_file_sz > 0) ? nir_file_sz : 0;

      if (!expect_photos)
        {
          return (log_written > 0) ? log_written : cam_log_len;
        }

      if ((photo1_len >= 4 || photo2_len >= 4) &&
          rgb_written == 0 && nir_written == 0)
        {
          printf("[OBC] ERROR: Camera bytes received over UART but 0 B written to flash!\n");
          return 0;
        }

      if ((photo1_len >= 4 || flash_sz1 >= 4) && (photo2_len >= 4 || flash_sz2 >= 4))
        {
          printf("[OBC] Received 2 images successfully (img1=%ld B, img2=%ld B) -> stored to flash\n",
                 flash_sz1 > 0 ? flash_sz1 : (long)photo1_len,
                 flash_sz2 > 0 ? flash_sz2 : (long)photo2_len);
          return photo1_len + photo2_len;
        }
      else if (photo1_len >= 4 || flash_sz1 >= 4)
        {
          printf("[OBC] Received 1 image successfully (img1=%ld B) -> stored to flash\n",
                 flash_sz1 > 0 ? flash_sz1 : (long)photo1_len);
          return photo1_len;
        }
      else if (photo2_len >= 4 || flash_sz2 >= 4)
        {
          printf("[OBC] Received 1 image successfully (img2=%ld B) -> stored to flash\n",
                 flash_sz2 > 0 ? flash_sz2 : (long)photo2_len);
          return photo2_len;
        }

      printf("[OBC] No image received (timeout)\n");
      return 0;
    }

  printf("[OBC_MAIN] [CAMERA LPUART1] UART open failed, cannot capture camera photo.\n");
  g_camera_capture_active = false;
  return 0;
}

static bool is_camera_mission_cmd(const uint8_t *cmd13)
{
  if (cmd13 == NULL)
    {
      return false;
    }
  if ((cmd13[1] == CMD_TYPE_CAMERA || cmd13[1] == 0x09U || cmd13[1] == 0x0AU) &&
      ((cmd13[2] == 0xCC &&
        (cmd13[4] == 0xBD || cmd13[4] == 0xBC || cmd13[4] == 0xCA)) ||
       cmd13[2] == 0xCA))
    {
      return true;
    }
  if (cmd13[1] == CMD_TYPE_CAMERA && cmd13[2] == 0x1DU && cmd13[3] == 0xD3U &&
      (cmd13[4] == 0xF2U || cmd13[4] == 0xF3U))
    {
      return true;
    }
  if (cmd13[1] == CMD_TYPE_CAMERA && cmd13[2] == 0x1EU && cmd13[3] == 0xD3U &&
      cmd13[4] == 0xF3U)
    {
      return true;
    }
  return false;
}

static size_t camera_capture_for_cmd(const uint8_t *cmd13)
{
  const uint8_t cb = 0xCBU;

  if (cmd13 != NULL && cmd13[1] == 0x09U)
    {
      const uint8_t ce = 0xCEU;
      printf("[OBC] Camera VGA mission -> sending 0xCE (CAM_LOG + RGB + NIR)\n");
      return camera_lpuart1_op(&ce, 1, true, true);
    }
  if (cmd13 != NULL && cmd13[1] == CMD_TYPE_CAMERA &&
      cmd13[2] == 0x1EU && cmd13[3] == 0xD3U && cmd13[4] == 0xF3U)
    {
      const uint8_t cd = 0xCDU;
      printf("[OBC] Camera delete payload -> sending 0xCD\n");
      return camera_lpuart1_op(&cd, 1, false, false);
    }
  if (cmd13 != NULL && cmd13[1] == CMD_TYPE_CAMERA &&
      cmd13[2] == 0x1DU && cmd13[3] == 0xD3U && cmd13[4] == 0xF2U)
    {
      printf("[OBC] Camera fetch logs -> sending 0xCB\n");
      return camera_lpuart1_op(&cb, 1, true, false);
    }
  if (cmd13 != NULL && cmd13[1] == CMD_TYPE_CAMERA &&
      cmd13[2] == 0x1DU && cmd13[3] == 0xD3U && cmd13[4] == 0xF3U)
    {
      uint8_t pair_id = (cmd13[5] != 0x00U) ? cmd13[5]
                      : ((cmd13[12] != 0x00U) ? cmd13[12] : 0x01U);
      uint8_t cc_cmd[3] = { 0xCCU, pair_id, 0x00U };
      printf("[OBC] Camera fetch stored pair #%u -> sending CC %02X 00\n",
             (unsigned)pair_id, cc_cmd[1]);
      return camera_lpuart1_op(cc_cmd, 3, true, true);
    }

  const uint8_t ca = 0xCAU;
  printf("[OBC] Camera QVGA mission -> sending 0xCA (CAM_LOG + RGB + NIR)\n");
  return camera_lpuart1_op(&ca, 1, true, true);
}

/****************************************************************************
 * External MT25QL01G (128 MB) Partition Table
 ****************************************************************************/

#define FLASH_PART_HK1_ADDR        0x00000000U
#define FLASH_PART_HK1_SIZE        (32U * 1024U * 1024U)
#define FLASH_PART_HK2_ADDR        0x02000000U
#define FLASH_PART_HK2_SIZE        (32U * 1024U * 1024U)
#define FLASH_PART_ADCS_ADDR       0x04000000U
#define FLASH_PART_ADCS_SIZE       (2U * 1024U * 1024U)
#define FLASH_PART_ADCS_MTQ_ADDR   0x04200000U
#define FLASH_PART_ADCS_MTQ_SIZE   (6U * 1024U * 1024U)
#define FLASH_PART_CAM_RGB_ADDR    0x04800000U
#define FLASH_PART_CAM_RGB_SIZE    (14U * 1024U * 1024U)
#define FLASH_PART_CAM_NIR_ADDR    0x05600000U
#define FLASH_PART_CAM_NIR_SIZE    (14U * 1024U * 1024U)
#define FLASH_PART_CAM_LOG_ADDR    0x06400000U
#define FLASH_PART_CAM_LOG_SIZE    (4U * 1024U * 1024U)
#define FLASH_PART_SEEK_ADDR       0x06800000U
#define FLASH_PART_SEEK_SIZE       (2U * 1024U * 1024U)
#define FLASH_PART_EPDM_ADDR       0x06A00000U
#define FLASH_PART_EPDM_SIZE       (8U * 1024U * 1024U)
#define FLASH_PART_DPM_ADDR        0x07200000U
#define FLASH_PART_DPM_SIZE        (8U * 1024U * 1024U)
#define FLASH_PART_RSV_ADDR        0x07A00000U
#define FLASH_PART_RSV_SIZE        (2U * 1024U * 1024U)
#define FLASH_PART_FLAGS_ADDR      0x07C00000U
#define FLASH_PART_FLAGS_SIZE      (2U * 1024U * 1024U)
#define FLASH_PART_FSIZE_ADDR      0x07E00000U
#define FLASH_PART_FSIZE_SIZE      (2U * 1024U * 1024U)

struct flash_part_desc_s
{
  const char *name;
  const char *dev_path;
  const char *mnt_path;
  const char *file_path;
  uint32_t    base_addr;
  uint32_t    size_bytes;
};

static const struct flash_part_desc_s g_flash_parts[] =
{
  { "HK_1",        "/dev/hk1",       "/mnt/hk1",       "/mnt/hk1/telemetry.bin",      FLASH_PART_HK1_ADDR,      FLASH_PART_HK1_SIZE      },
  { "HK_2",        "/dev/hk2",       "/mnt/hk2",       "/mnt/hk2/imu.bin",            FLASH_PART_HK2_ADDR,      FLASH_PART_HK2_SIZE      },
  { "ADCS_MSN",    "/dev/adcs",      "/mnt/adcs",      "/mnt/adcs/adcs.bin",          FLASH_PART_ADCS_ADDR,     FLASH_PART_ADCS_SIZE     },
  { "ADCS_MTQ",    "/dev/adcs_mtq",  "/mnt/adcs_mtq",  "/mnt/adcs_mtq/adcs_mtq.bin",  FLASH_PART_ADCS_MTQ_ADDR, FLASH_PART_ADCS_MTQ_SIZE },
  { "CAM_RGB_MSN", "/dev/cam_rgb",   "/mnt/cam_rgb",   "/mnt/cam_rgb/capture_01.raw", FLASH_PART_CAM_RGB_ADDR,  FLASH_PART_CAM_RGB_SIZE  },
  { "CAM_NIR_MSN", "/dev/cam_nir",   "/mnt/cam_nir",   "/mnt/cam_nir/capture_02.raw", FLASH_PART_CAM_NIR_ADDR,  FLASH_PART_CAM_NIR_SIZE  },
  { "CAM_LOG",     "/dev/cam_log",   "/mnt/cam_log",   "/mnt/cam_log/cam_log.bin",    FLASH_PART_CAM_LOG_ADDR,  FLASH_PART_CAM_LOG_SIZE  },
  { "Seek_Ptr",    "/dev/seek_ptr",  "/mnt/seek_ptr",  "/mnt/seek_ptr/seek.bin",      FLASH_PART_SEEK_ADDR,     FLASH_PART_SEEK_SIZE     },
  { "EPDM_MSN",    "/dev/epdm",      "/mnt/epdm",      "/mnt/epdm/epdm.bin",          FLASH_PART_EPDM_ADDR,     FLASH_PART_EPDM_SIZE     },
  { "DP_M_MSN",    "/dev/dpm",       "/mnt/dpm",       "/mnt/dpm/dpm.bin",            FLASH_PART_DPM_ADDR,      FLASH_PART_DPM_SIZE      },
  { "RSV_Table",   "/dev/rsv_table", "/mnt/rsv_table", "/mnt/rsv_table/rsv.bin",      FLASH_PART_RSV_ADDR,      FLASH_PART_RSV_SIZE      },
  { "Imp_Flags",   "/dev/imp_flags", "/mnt/imp_flags", "/mnt/imp_flags/flags.bin",    FLASH_PART_FLAGS_ADDR,    FLASH_PART_FLAGS_SIZE    },
  { "Part_Size",   "/dev/part_size", "/mnt/part_size", "/mnt/part_size/size.bin",     FLASH_PART_FSIZE_ADDR,    FLASH_PART_FSIZE_SIZE    },
};

static int obc_umount_checked(const char *mnt)
{
  int last_err = 0;
  for (int attempt = 0; attempt < 3; attempt++)
    {
      int uret = umount(mnt);
      if (uret == 0 || errno == ENOENT || errno == EINVAL)
        {
          return 0;
        }
      last_err = errno;
      printf("[OBC_MAIN] WARN: umount(%s) attempt %d/3 failed (errno=%d)\n",
             mnt, attempt + 1, last_err);
      if (attempt < 2)
        {
          usleep(20000);
        }
    }

  printf("[OBC_MAIN] ERROR: umount(%s) failed after 3 attempts (errno=%d)\n",
         mnt, last_err);
  obc_trigger_wdt_reset("unmount failed while reading/storing");
  return -last_err;
}

static int ensure_named_partition_mounted_ex(const char *dev, const char *mnt,
                                              bool trigger_wdt)
{
  struct stat st;
  mkdir("/mnt", 0777);
  if (stat(mnt, &st) != 0)
    {
      mkdir(mnt, 0777);
    }

  int last_err = 0;
  for (int attempt = 0; attempt < 3; attempt++)
    {
      int ret = mount(dev, mnt, "littlefs", 0, "autoformat");
      if (ret == 0 || errno == EBUSY || errno == EEXIST || errno == ENOTDIR)
        {
          return 0;
        }
      last_err = errno;
      printf("[OBC_MAIN] WARN: mount(%s -> %s) attempt %d/3 failed (errno=%d)\n",
             dev, mnt, attempt + 1, last_err);
      if (attempt < 2)
        {
          /* Flush storage daemon, sweep-unmount any active LittleFS mounts, and retry */
          storage_rb_flush();
          for (size_t i = 0; i < sizeof(g_flash_parts) / sizeof(g_flash_parts[0]); i++)
            {
              umount(g_flash_parts[i].mnt_path);
            }
          usleep(20000);
        }
    }

  if (last_err == ENOMEM)
    {
      printf("[OBC_MAIN] ERROR: mount(%s -> %s) out of memory after 3 attempts (ENOMEM)\n",
             dev, mnt);
      if (trigger_wdt)
        {
          obc_trigger_wdt_reset("mount ENOMEM while reading/storing");
        }
      return -ENOMEM;
    }
  printf("[OBC_MAIN] ERROR: mount(%s -> %s) failed after 3 attempts (errno=%d) - preserving flash data (no forceformat)\n",
         dev, mnt, last_err);
  if (trigger_wdt)
    {
      obc_trigger_wdt_reset("mount failed while reading/storing");
    }
  return -last_err;
}

static int ensure_named_partition_mounted(const char *dev, const char *mnt)
{
  return ensure_named_partition_mounted_ex(dev, mnt, true);
}

static void obc_log_partition_sizes(bool write_file)
{
  const size_t count = sizeof(g_flash_parts) / sizeof(g_flash_parts[0]);
  uint32_t used_arr[16];
  uint32_t total_flash = 0U;
  uint32_t total_used  = 0U;

  storage_rb_flush();
  mkdir("/mnt", 0777);

  printf("\n[OBC_MAIN] ================= FM-1 EXTERNAL FLASH PARTITIONS =================\n");
  printf("  Idx | Name        | Base Addr  | Total Size         | Used Data   | Free        | Used%%\n");
  printf("  ----+-------------+------------+--------------------+-------------+-------------+------\n");

  for (size_t i = 0U; i < count && i < 16U; i++)
    {
      const struct flash_part_desc_s *p = &g_flash_parts[i];
      uint32_t used = 0U;
      bool need_umount = false;

      mkdir(p->mnt_path, 0777);
      int mret = mount(p->dev_path, p->mnt_path, "littlefs", 0, "autoformat");
      if (mret == 0)
        {
          /* Unmount non-HK partitions after stat to preserve CPU1 SRAM heap */
          if (p->base_addr != FLASH_PART_HK1_ADDR &&
              p->base_addr != FLASH_PART_HK2_ADDR)
            {
              need_umount = true;
            }
        }

      if (mret == 0 || errno == EBUSY || errno == EEXIST || errno == ENOTDIR)
        {
          struct stat st;
          if (stat(p->file_path, &st) == 0 && st.st_size > 0)
            {
              used = (uint32_t)st.st_size;
            }
          if (need_umount)
            {
              umount(p->mnt_path);
            }
        }

      used_arr[i] = used;
      total_flash += p->size_bytes;
      total_used  += used;

      uint32_t free_b = (used <= p->size_bytes) ? (p->size_bytes - used) : 0U;
      uint32_t mb     = p->size_bytes / (1024U * 1024U);
      uint32_t pct10  = (p->size_bytes > 0U)
                        ? (uint32_t)(((uint64_t)used * 1000ULL) / p->size_bytes)
                        : 0U;

      printf("   %02u | %-11s | 0x%08lX | %2lu MB (%8lu B) | %9lu B | %9lu B | %3lu.%lu%%\n",
             (unsigned)i, p->name, (unsigned long)p->base_addr,
             (unsigned long)mb, (unsigned long)p->size_bytes,
             (unsigned long)used, (unsigned long)free_b,
             (unsigned long)(pct10 / 10U), (unsigned long)(pct10 % 10U));
    }

  uint32_t total_free = (total_used <= total_flash) ? (total_flash - total_used) : 0U;
  printf("  ----+-------------+------------+--------------------+-------------+-------------+------\n");
  printf("  TOTAL FM-1: %lu MB (%lu B) | Used: %lu B | Free: %lu B\n",
         (unsigned long)(total_flash / (1024U * 1024U)),
         (unsigned long)total_flash, (unsigned long)total_used, (unsigned long)total_free);
  printf("===========================================================================\n\n");

  if (write_file)
    {
      const struct flash_part_desc_s *fpart = &g_flash_parts[count - 1U];
      mkdir(fpart->mnt_path, 0777);
      int mret = mount(fpart->dev_path, fpart->mnt_path, "littlefs", 0, "autoformat");
      if (mret == 0 || errno == EBUSY || errno == EEXIST || errno == ENOTDIR)
        {
          int fd = open(fpart->file_path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
          if (fd >= 0)
            {
              uint8_t buf[16U + 16U * 24U];
              size_t pos = 0U;
              memset(buf, 0, sizeof(buf));
              buf[0] = 'P'; buf[1] = 'S'; buf[2] = 'I'; buf[3] = 'Z';
              buf[4] = 1U;
              buf[5] = 1U; /* FM-1 */
              buf[6] = (uint8_t)count;
              buf[7] = 0U;
              memcpy(&buf[8],  &total_flash, 4U);
              memcpy(&buf[12], &total_used,  4U);
              pos = 16U;
              for (size_t i = 0U; i < count && i < 16U; i++)
                {
                  snprintf((char *)&buf[pos], 12U, "%s", g_flash_parts[i].name);
                  memcpy(&buf[pos + 12U], &g_flash_parts[i].base_addr,  4U);
                  memcpy(&buf[pos + 16U], &g_flash_parts[i].size_bytes, 4U);
                  memcpy(&buf[pos + 20U], &used_arr[i],                 4U);
                  pos += 24U;
                }
              (void)write(fd, buf, pos);
              close(fd);
            }
          if (mret == 0)
            {
              umount(fpart->mnt_path);
            }
        }
    }

  ensure_hk_partition_mounted();
}

/****************************************************************************
 * Satellite Lifetime & Status Flags (Internal WL55 Flash + Micron imp_flags)
 * and 24-Hour Global Reset (PA11)
 ****************************************************************************/

static uint32_t sat_flags_crc32(const struct sat_lifetime_flags_s *f)
{
  const uint8_t *p = (const uint8_t *)f;
  size_t len = offsetof(struct sat_lifetime_flags_s, crc32);
  uint32_t crc = 0xFFFFFFFFUL;

  for (size_t i = 0; i < len; i++)
    {
      crc ^= (uint32_t)p[i];
      for (int b = 0; b < 8; b++)
        {
          crc = (crc & 1UL) ? ((crc >> 1) ^ 0xEDB88320UL) : (crc >> 1);
        }
    }

  return ~crc;
}

static bool sat_flags_is_valid(const struct sat_lifetime_flags_s *f)
{
  if (f == NULL)
    {
      return false;
    }

  return (f->magic == SAT_FLAGS_MAGIC) &&
         (f->version == SAT_FLAGS_VERSION) &&
         (f->crc32 == sat_flags_crc32(f));
}

static bool sat_flags_slot_erased(uint32_t addr)
{
  const volatile uint32_t *w = (const volatile uint32_t *)addr;
  size_t nwords = sizeof(struct sat_lifetime_flags_s) / sizeof(uint32_t);

  for (size_t i = 0; i < nwords; i++)
    {
      if (w[i] != 0xFFFFFFFFUL)
        {
          return false;
        }
    }

  return true;
}

static bool sat_flags_read_internal(struct sat_lifetime_flags_s *out)
{
  const size_t slot_sz  = sizeof(struct sat_lifetime_flags_s);
  const size_t nslots   = WL55_INT_FLAGS_PAGE_SIZE / slot_sz;
  bool found = false;
  struct sat_lifetime_flags_s tmp;

  for (size_t i = 0; i < nslots; i++)
    {
      uint32_t addr = WL55_INT_FLAGS_ADDR + (uint32_t)(i * slot_sz);
      memcpy(&tmp, (const void *)addr, slot_sz);
      if (sat_flags_is_valid(&tmp))
        {
          *out = tmp;
          found = true;
        }
    }

  return found;
}

static bool sat_flags_write_internal(const struct sat_lifetime_flags_s *in)
{
  const size_t slot_sz = sizeof(struct sat_lifetime_flags_s);
  const size_t nslots  = WL55_INT_FLAGS_PAGE_SIZE / slot_sz;
  uint32_t target_addr = 0;
  bool need_erase = true;

  for (size_t i = 0; i < nslots; i++)
    {
      uint32_t addr = WL55_INT_FLAGS_ADDR + (uint32_t)(i * slot_sz);
      if (sat_flags_slot_erased(addr))
        {
          target_addr = addr;
          need_erase = false;
          break;
        }
    }

  if (need_erase)
    {
      target_addr = WL55_INT_FLAGS_ADDR;
    }

  irqstate_t flags = enter_critical_section();

  /* Wait for any ongoing flash operation to finish */
  uint32_t guard = 200000UL;
  while (((WL55_FLASH_SR & (WL55_FLASH_SR_BSY | WL55_FLASH_SR_CFGBSY |
                            WL55_FLASH_SR_PESD)) != 0UL) && (guard-- > 0UL))
    {
    }

  /* Clear sticky error & EOP flags */
  WL55_FLASH_SR = WL55_FLASH_SR_ERR_MASK | WL55_FLASH_SR_EOP;

  /* Unlock FLASH_CR */
  if (WL55_FLASH_CR & WL55_FLASH_CR_LOCK)
    {
      WL55_FLASH_KEYR = 0x45670123UL;
      WL55_FLASH_KEYR = 0xCDEF89ABUL;
    }

  bool ok = true;

  if (need_erase)
    {
      WL55_FLASH_CR = (WL55_FLASH_CR & ~(WL55_FLASH_CR_PG | WL55_FLASH_CR_MER |
                                         WL55_FLASH_CR_PNB_MASK)) |
                      WL55_FLASH_CR_PER |
                      (WL55_INT_FLAGS_PAGE << WL55_FLASH_CR_PNB_SHIFT);
      WL55_FLASH_CR |= WL55_FLASH_CR_START;

      guard = 500000UL;
      while (((WL55_FLASH_SR & (WL55_FLASH_SR_BSY | WL55_FLASH_SR_CFGBSY)) != 0UL) &&
             (guard-- > 0UL))
        {
        }

      WL55_FLASH_CR &= ~(WL55_FLASH_CR_PER | WL55_FLASH_CR_PNB_MASK);
      if ((WL55_FLASH_SR & WL55_FLASH_SR_ERR_MASK) != 0UL)
        {
          ok = false;
        }
      WL55_FLASH_SR = WL55_FLASH_SR_ERR_MASK | WL55_FLASH_SR_EOP;
    }

  if (ok)
    {
      const uint32_t *words = (const uint32_t *)in;
      const size_t ndwords  = slot_sz / 8U;

      WL55_FLASH_CR |= WL55_FLASH_CR_PG;
      for (size_t d = 0; d < ndwords; d++)
        {
          uint32_t dw_addr = target_addr + (uint32_t)(d * 8U);
          *(volatile uint32_t *)(dw_addr)     = words[d * 2U];
          *(volatile uint32_t *)(dw_addr + 4U) = words[d * 2U + 1U];
          __asm__ volatile ("dsb" ::: "memory");

          guard = 200000UL;
          while (((WL55_FLASH_SR & (WL55_FLASH_SR_BSY | WL55_FLASH_SR_CFGBSY)) != 0UL) &&
                 (guard-- > 0UL))
            {
            }

          if ((WL55_FLASH_SR & WL55_FLASH_SR_ERR_MASK) != 0UL)
            {
              ok = false;
              break;
            }
          WL55_FLASH_SR = WL55_FLASH_SR_EOP;
        }

      WL55_FLASH_CR &= ~WL55_FLASH_CR_PG;
    }

  /* Flush flash caches so subsequent reads see freshly written words */
  uint32_t acr = WL55_FLASH_ACR;
  WL55_FLASH_ACR = acr & ~(WL55_FLASH_ACR_ICEN | WL55_FLASH_ACR_DCEN);
  WL55_FLASH_ACR = (acr & ~(WL55_FLASH_ACR_ICEN | WL55_FLASH_ACR_DCEN)) |
                   WL55_FLASH_ACR_ICRST | WL55_FLASH_ACR_DCRST;
  WL55_FLASH_ACR = acr;
  __asm__ volatile ("dsb\n\tisb" ::: "memory");

  /* Re-lock FLASH_CR */
  WL55_FLASH_CR |= WL55_FLASH_CR_LOCK;

  leave_critical_section(flags);

  if (ok && memcmp((const void *)target_addr, in, slot_sz) != 0)
    {
      ok = false;
    }

  return ok;
}

static bool sat_flags_erase_internal_page(void)
{
  irqstate_t flags = enter_critical_section();

  uint32_t guard = 200000UL;
  while (((WL55_FLASH_SR & (WL55_FLASH_SR_BSY | WL55_FLASH_SR_CFGBSY |
                            WL55_FLASH_SR_PESD)) != 0UL) && (guard-- > 0UL))
    {
    }

  WL55_FLASH_SR = WL55_FLASH_SR_ERR_MASK | WL55_FLASH_SR_EOP;

  if (WL55_FLASH_CR & WL55_FLASH_CR_LOCK)
    {
      WL55_FLASH_KEYR = 0x45670123UL;
      WL55_FLASH_KEYR = 0xCDEF89ABUL;
    }

  WL55_FLASH_CR = (WL55_FLASH_CR & ~(WL55_FLASH_CR_PG | WL55_FLASH_CR_MER |
                                     WL55_FLASH_CR_PNB_MASK)) |
                  WL55_FLASH_CR_PER |
                  (WL55_INT_FLAGS_PAGE << WL55_FLASH_CR_PNB_SHIFT);
  WL55_FLASH_CR |= WL55_FLASH_CR_START;

  guard = 500000UL;
  while (((WL55_FLASH_SR & (WL55_FLASH_SR_BSY | WL55_FLASH_SR_CFGBSY)) != 0UL) &&
         (guard-- > 0UL))
    {
    }

  WL55_FLASH_CR &= ~(WL55_FLASH_CR_PER | WL55_FLASH_CR_PNB_MASK);
  bool ok = ((WL55_FLASH_SR & WL55_FLASH_SR_ERR_MASK) == 0UL);
  WL55_FLASH_SR = WL55_FLASH_SR_ERR_MASK | WL55_FLASH_SR_EOP;

  uint32_t acr = WL55_FLASH_ACR;
  WL55_FLASH_ACR = acr & ~(WL55_FLASH_ACR_ICEN | WL55_FLASH_ACR_DCEN);
  WL55_FLASH_ACR = (acr & ~(WL55_FLASH_ACR_ICEN | WL55_FLASH_ACR_DCEN)) |
                   WL55_FLASH_ACR_ICRST | WL55_FLASH_ACR_DCRST;
  WL55_FLASH_ACR = acr;
  __asm__ volatile ("dsb\n\tisb" ::: "memory");

  WL55_FLASH_CR |= WL55_FLASH_CR_LOCK;
  leave_critical_section(flags);

  return ok;
}

static bool sat_flags_read_external(struct sat_lifetime_flags_s *out)
{
  bool ok = false;

  if (ensure_named_partition_mounted_ex(IMP_FLAGS_DEV, IMP_FLAGS_MNT, false) != 0)
    {
      return false;
    }

  int fd = open(IMP_FLAGS_FILE, O_RDONLY);
  if (fd >= 0)
    {
      struct sat_lifetime_flags_s tmp;
      ssize_t n = read(fd, &tmp, sizeof(tmp));
      close(fd);
      if (n == (ssize_t)sizeof(tmp) && sat_flags_is_valid(&tmp))
        {
          *out = tmp;
          ok = true;
        }
    }

  umount(IMP_FLAGS_MNT);
  return ok;
}

static bool sat_flags_write_external(const struct sat_lifetime_flags_s *in)
{
  bool ok = false;

  if (ensure_named_partition_mounted_ex(IMP_FLAGS_DEV, IMP_FLAGS_MNT, false) != 0)
    {
      return false;
    }

  int fd = open(IMP_FLAGS_FILE, O_WRONLY | O_CREAT | O_TRUNC, 0666);
  if (fd >= 0)
    {
      ssize_t n = write(fd, in, sizeof(*in));
      fsync(fd);
      close(fd);
      ok = (n == (ssize_t)sizeof(*in));
    }

  umount(IMP_FLAGS_MNT);
  return ok;
}

static void sat_lifetime_flags_save_both(void)
{
  g_sat_flags.magic   = SAT_FLAGS_MAGIC;
  g_sat_flags.version = SAT_FLAGS_VERSION;
  g_sat_flags.status_flags |= (SAT_STATUS_WDT_PB8_HIGH |
                               SAT_STATUS_INT_FLASH_OK |
                               SAT_STATUS_EXT_FLASH_OK);
  g_sat_flags.crc32 = sat_flags_crc32(&g_sat_flags);

  bool int_ok = sat_flags_write_internal(&g_sat_flags);
  bool ext_ok = sat_flags_write_external(&g_sat_flags);

  /* If either storage failed, record exact health bit in the surviving copy */
  if (!int_ok || !ext_ok)
    {
      if (!int_ok)
        {
          g_sat_flags.status_flags &= ~SAT_STATUS_INT_FLASH_OK;
        }
      if (!ext_ok)
        {
          g_sat_flags.status_flags &= ~SAT_STATUS_EXT_FLASH_OK;
        }
      g_sat_flags.crc32 = sat_flags_crc32(&g_sat_flags);
      if (int_ok)
        {
          sat_flags_write_internal(&g_sat_flags);
        }
      if (ext_ok)
        {
          sat_flags_write_external(&g_sat_flags);
        }
    }

  printf("[OBC_MAIN] [FLAGS] Saved lifetime_days=%lu boot=%lu resets=%lu "
         "status=0x%02lX (WL55_INT=%s, MICRON_IMP=%s)\n",
         (unsigned long)g_sat_flags.lifetime_days,
         (unsigned long)g_sat_flags.boot_count,
         (unsigned long)g_sat_flags.global_reset_cnt,
         (unsigned long)g_sat_flags.status_flags,
         int_ok ? "OK" : "FAIL",
         ext_ok ? "OK" : "FAIL");
}

static void sat_lifetime_flags_init(void)
{
  if (g_sat_flags_boot_initialized)
    {
      /* Already reconciled, boot_count incremented, and saved to both flashes
       * in obc_ant_deploy_boot_check() BEFORE CPU2 (M0+) booted — avoiding
       * concurrent Internal Flash erase/write while CPU2 executes from Flash.
       */
      printf("[OBC_MAIN] [FLAGS] Active (pre-M0+ init): lifetime_days=%lu boot=%lu resets=%lu status=0x%02lX\n",
             (unsigned long)g_sat_flags.lifetime_days,
             (unsigned long)g_sat_flags.boot_count,
             (unsigned long)g_sat_flags.global_reset_cnt,
             (unsigned long)g_sat_flags.status_flags);
      return;
    }

  struct sat_lifetime_flags_s int_rec;
  struct sat_lifetime_flags_s ext_rec;
  bool int_valid = sat_flags_read_internal(&int_rec);
  bool ext_valid = sat_flags_read_external(&ext_rec);

  memset(&g_sat_flags, 0, sizeof(g_sat_flags));

  if (int_valid && ext_valid)
    {
      if (ext_rec.lifetime_days > int_rec.lifetime_days ||
          (ext_rec.lifetime_days == int_rec.lifetime_days &&
           ext_rec.boot_count > int_rec.boot_count))
        {
          g_sat_flags = ext_rec;
        }
      else
        {
          g_sat_flags = int_rec;
        }
    }
  else if (int_valid)
    {
      g_sat_flags = int_rec;
      printf("[OBC_MAIN] [FLAGS] Restored lifetime flags from Internal WL55 Flash\n");
    }
  else if (ext_valid)
    {
      g_sat_flags = ext_rec;
      printf("[OBC_MAIN] [FLAGS] Restored lifetime flags from Micron /mnt/imp_flags\n");
    }
  else
    {
      printf("[OBC_MAIN] [FLAGS] Fresh satellite boot: initializing lifetime_days=0\n");
    }

  if ((int_valid && ((int_rec.status_flags & SAT_STATUS_ANT_DEPLOYED) != 0UL)) ||
      (ext_valid && ((ext_rec.status_flags & SAT_STATUS_ANT_DEPLOYED) != 0UL)))
    {
      g_sat_flags.status_flags |= SAT_STATUS_ANT_DEPLOYED;
    }

  g_sat_flags.boot_count++;
  g_sat_flags.status_flags |= (SAT_STATUS_BOOT_OK | SAT_STATUS_WDT_PB8_HIGH);

  sat_lifetime_flags_save_both();
}

static uint32_t ant_uptime_sec(void)
{
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint32_t)ts.tv_sec;
}

static void ant_wait_seconds(uint32_t total_sec, uint32_t log_every_sec,
                             const char *label, const char *pin_status)
{
  struct timespec start_ts;
  struct timespec now_ts;
  uint32_t last_log = 0;
  bool first_log = true;

  clock_gettime(CLOCK_MONOTONIC, &start_ts);

  while (1)
    {
      clock_gettime(CLOCK_MONOTONIC, &now_ts);

      uint32_t elapsed = (uint32_t)(now_ts.tv_sec - start_ts.tv_sec);
      if (elapsed >= total_sec)
        {
          uint32_t up = ant_uptime_sec();
          printf("[T+%02lu:%02lu] [DEPLOY] %s DONE (%02lu:%02lu / %02lu:%02lu) | %s\n",
                 (unsigned long)(up / 60UL), (unsigned long)(up % 60UL),
                 label,
                 (unsigned long)(total_sec / 60UL), (unsigned long)(total_sec % 60UL),
                 (unsigned long)(total_sec / 60UL), (unsigned long)(total_sec % 60UL),
                 pin_status);
          fflush(stdout);
          break;
        }

      if (first_log || (log_every_sec > 0 && elapsed >= (last_log + log_every_sec)))
        {
          uint32_t rem = total_sec - elapsed;
          uint32_t up  = ant_uptime_sec();
          first_log = false;
          last_log = elapsed;
          printf("[T+%02lu:%02lu] [DEPLOY] %s %02lu:%02lu / %02lu:%02lu (Left: %02lu:%02lu) | %s\n",
                 (unsigned long)(up / 60UL), (unsigned long)(up % 60UL),
                 label,
                 (unsigned long)(elapsed / 60UL), (unsigned long)(elapsed % 60UL),
                 (unsigned long)(total_sec / 60UL), (unsigned long)(total_sec % 60UL),
                 (unsigned long)(rem / 60UL), (unsigned long)(rem % 60UL),
                 pin_status);
          fflush(stdout);
        }

      sleep(1);
    }
}

static void obc_ant_push_beacon2_flag(void)
{
  int16_t flag1 = (g_sat_flags.global_reset_cnt <= 32767UL)
                  ? (int16_t)g_sat_flags.global_reset_cnt
                  : (int16_t)32767;
  int16_t flag2 = ((g_sat_flags.status_flags & SAT_STATUS_ANT_DEPLOYED) != 0UL)
                  ? (int16_t)1
                  : (int16_t)0;

  int16_t wdt_cnt = (g_sat_flags.wdt_reset_cnt <= 32767U)
                    ? (int16_t)g_sat_flags.wdt_reset_cnt
                    : (int16_t)32767;

  pthread_mutex_lock(&g_beacon_mutex);
  live_telem_update_float(TELEM_ID_B2,
                          g_last_b2_i3v3,
                          g_last_b2_i5v,
                          g_last_b2_ibat,
                          flag1,
                          flag2);
  live_telem_update_float(TELEM_ID_B2_EXT, wdt_cnt, 0, 0, 0, 0);
  ipcc_m4_send(IPCC_CH_BEACON);
  pthread_mutex_unlock(&g_beacon_mutex);
}

static void obc_ant_run_burn_and_set_flag(void)
{
  uint32_t up;

  /* Guarantee all other power rails are OFF before enabling EN_UNREG + BURNER */
  obc_power_rails_init_off();

  up = ant_uptime_sec();
  printf("\n=======================================================\n");
  printf("[T+%02lu:%02lu] [DEPLOY] ANTENNA BURN START (%lu sec)\n",
         (unsigned long)(up / 60UL), (unsigned long)(up % 60UL),
         (unsigned long)ANT_BURNER_DURATION_SEC);
  printf("[T+%02lu:%02lu] [DEPLOY] Step 1: PA8 (EN_UNREG)     -> ON\n",
         (unsigned long)(up / 60UL), (unsigned long)(up % 60UL));
  fflush(stdout);

  ant_en_unreg_set(true);
  usleep(ANT_UNREG_SETTLE_US);

  for (uint32_t pulse = 1; pulse <= ANT_BURNER_PULSES; pulse++)
    {
      up = ant_uptime_sec();
      printf("[T+%02lu:%02lu] [DEPLOY] Pulse %lu/%lu: PA15 (BURNER) -> ON (%lu sec)\n",
             (unsigned long)(up / 60UL), (unsigned long)(up % 60UL),
             (unsigned long)pulse, (unsigned long)ANT_BURNER_PULSES,
             (unsigned long)ANT_BURNER_DURATION_SEC);
      fflush(stdout);

      ant_burner_set(true);
      ant_wait_seconds(ANT_BURNER_DURATION_SEC, 1, "BURN", "PA8=ON PA15=ON");

      ant_burner_set(false);
      up = ant_uptime_sec();
      printf("[T+%02lu:%02lu] [DEPLOY] Pulse %lu/%lu: PA15 (BURNER) -> OFF\n",
             (unsigned long)(up / 60UL), (unsigned long)(up % 60UL),
             (unsigned long)pulse, (unsigned long)ANT_BURNER_PULSES);
      fflush(stdout);

      if (pulse < ANT_BURNER_PULSES)
        {
          ant_wait_seconds(ANT_BURNER_OFF_SEC, 1, "BURN_OFF", "PA8=ON PA15=OFF");
        }
    }

  usleep(100000);
  ant_en_unreg_set(false);
  up = ant_uptime_sec();
  printf("[T+%02lu:%02lu] [DEPLOY] Step 4: PA8 (EN_UNREG)     -> OFF\n",
         (unsigned long)(up / 60UL), (unsigned long)(up % 60UL));

  /* Increment deployment count; set ANT_FLAG=1 ONLY after 3 deployments (every 24h) */
  g_sat_flags.ant_deploy_count++;
  if (g_sat_flags.ant_deploy_count >= ANT_DEPLOY_MAX_ATTEMPTS)
    {
      g_sat_flags.status_flags |= SAT_STATUS_ANT_DEPLOYED;
      printf("[T+%02lu:%02lu] [DEPLOY] Step 5: Deploy count=%lu/%lu -> Saving ANT_FLAG=1 to BOTH flashes...\n",
             (unsigned long)(up / 60UL), (unsigned long)(up % 60UL),
             (unsigned long)g_sat_flags.ant_deploy_count,
             (unsigned long)ANT_DEPLOY_MAX_ATTEMPTS);
    }
  else
    {
      g_sat_flags.status_flags &= ~SAT_STATUS_ANT_DEPLOYED;
      printf("[T+%02lu:%02lu] [DEPLOY] Step 5: Deploy count=%lu/%lu -> Keeping ANT_FLAG=0 until 3rd 24h attempt\n",
             (unsigned long)(up / 60UL), (unsigned long)(up % 60UL),
             (unsigned long)g_sat_flags.ant_deploy_count,
             (unsigned long)ANT_DEPLOY_MAX_ATTEMPTS);
    }
  fflush(stdout);

  sat_lifetime_flags_save_both();
  printf("=======================================================\n");
  fflush(stdout);
}

static void obc_ant_set_flag_both(bool deployed)
{
  uint32_t up = ant_uptime_sec();
  if (deployed)
    {
      g_sat_flags.status_flags |= SAT_STATUS_ANT_DEPLOYED;
      g_sat_flags.ant_deploy_count = ANT_DEPLOY_MAX_ATTEMPTS;
    }
  else
    {
      g_sat_flags.status_flags &= ~SAT_STATUS_ANT_DEPLOYED;
      g_sat_flags.ant_deploy_count = 0;
    }

  sat_lifetime_flags_save_both();
  obc_ant_push_beacon2_flag();

  printf("[T+%02lu:%02lu] [DEPLOY] ANT_FLAG %s (= %d) in Internal + External Flash | Beacon2 flag2 = %d\n",
         (unsigned long)(up / 60UL), (unsigned long)(up % 60UL),
         deployed ? "SET" : "RESET", deployed ? 1 : 0, deployed ? 1 : 0);
  fflush(stdout);
}

void obc_ant_deploy_boot_check(void)
{
  struct sat_lifetime_flags_s int_rec;
  struct sat_lifetime_flags_s ext_rec;
  uint32_t up;

  /* Guarantee all power rails, PA8 (EN_UNREG), and PA15 (BURNER_SIGNAL) are OFF */
  obc_power_rails_init_off();

  /* 1. Read stored flags from BOTH Internal (WL55 Page 99) and External (Micron) flash */
  bool int_valid = sat_flags_read_internal(&int_rec);
  bool ext_valid = sat_flags_read_external(&ext_rec);

  bool int_flag = int_valid && ((int_rec.status_flags & SAT_STATUS_ANT_DEPLOYED) != 0);
  bool ext_flag = ext_valid && ((ext_rec.status_flags & SAT_STATUS_ANT_DEPLOYED) != 0);

  up = ant_uptime_sec();
  printf("\n=======================================================\n");
  printf("[T+%02lu:%02lu] [DEPLOY] POWER-ON ANTENNA FLAG CHECK\n",
         (unsigned long)(up / 60UL), (unsigned long)(up % 60UL));
  printf("  Internal Flash (WL55 P99) : %s | ANT_FLAG = %d\n",
         int_valid ? "VALID" : "EMPTY", int_flag ? 1 : 0);
  printf("  External Flash (Micron)   : %s | ANT_FLAG = %d\n",
         ext_valid ? "VALID" : "EMPTY", ext_flag ? 1 : 0);
  printf("  Pins Safe State           : PA8=OFF, PA15=OFF, M0+=STOPPED\n");
  fflush(stdout);

  /* 2. Reconcile lifetime flags and increment boot_count NOW while CPU2 is still
   *    held in reset so Internal Flash Page 99 is never erased/written concurrently
   *    with CPU2 instruction fetches during early boot / first CW beacon. */
  memset(&g_sat_flags, 0, sizeof(g_sat_flags));
  if (int_valid && ext_valid)
    {
      if (ext_rec.lifetime_days > int_rec.lifetime_days ||
          (ext_rec.lifetime_days == int_rec.lifetime_days &&
           ext_rec.boot_count > int_rec.boot_count))
        {
          g_sat_flags = ext_rec;
        }
      else
        {
          g_sat_flags = int_rec;
        }
    }
  else if (int_valid)
    {
      g_sat_flags = int_rec;
    }
  else if (ext_valid)
    {
      g_sat_flags = ext_rec;
    }

  if (int_flag || ext_flag)
    {
      g_sat_flags.status_flags |= SAT_STATUS_ANT_DEPLOYED;
    }
  if (int_valid && ext_valid)
    {
      uint16_t max_cnt = (int_rec.ant_deploy_count > ext_rec.ant_deploy_count)
                       ? int_rec.ant_deploy_count : ext_rec.ant_deploy_count;
      if (max_cnt > g_sat_flags.ant_deploy_count)
        {
          g_sat_flags.ant_deploy_count = max_cnt;
        }
      uint16_t max_wdt = (int_rec.wdt_reset_cnt > ext_rec.wdt_reset_cnt)
                       ? int_rec.wdt_reset_cnt : ext_rec.wdt_reset_cnt;
      if (max_wdt > g_sat_flags.wdt_reset_cnt)
        {
          g_sat_flags.wdt_reset_cnt = max_wdt;
        }
    }
  printf("  Deploy Attempts          : %lu / %lu\n",
         (unsigned long)g_sat_flags.ant_deploy_count,
         (unsigned long)ANT_DEPLOY_MAX_ATTEMPTS);
  bool is_24h_reset = ((g_sat_flags.status_flags & SAT_STATUS_GLOBAL_RST_24H) != 0UL);
  g_sat_flags.status_flags &= ~SAT_STATUS_GLOBAL_RST_24H;
  g_sat_flags.boot_count++;
  g_sat_flags.status_flags |= (SAT_STATUS_BOOT_OK | SAT_STATUS_WDT_PB8_HIGH);

  /* Count unexpected warm/WDT resets (backup magic preserved, not 24h or commanded reset) */
  wl55_bkp_domain_enable();
  if (WL55_TAMP_BKP5R == 0x434D4452UL) /* "CMDR": commanded reset (53 01 DF FE 52) */
    {
      WL55_TAMP_BKP5R = 0UL;
      printf("  Commanded Reset Detected : wdt_reset_cnt unchanged (%u)\n",
             (unsigned)g_sat_flags.wdt_reset_cnt);
    }
  else if (!is_24h_reset && (WL55_TAMP_BKP3R == GLOBAL_RST_BKP_MAGIC))
    {
      if (g_sat_flags.wdt_reset_cnt < 0xFFFFU)
        {
          g_sat_flags.wdt_reset_cnt++;
        }
      printf("  WDT/Warm Reset Detected  : wdt_reset_cnt = %u\n",
             (unsigned)g_sat_flags.wdt_reset_cnt);
    }

  /* 3. Skip 30:00 hold & burn if:
   *    (a) ANT_FLAG is already 1 (or all 3 attempts completed), OR
   *    (b) Attempt 1/3 (or 2/3) already ran and this reboot was NOT the 24h Global Reset.
   *        Next deploy attempt waits for the 24h PA11 Global Reset (SAT_STATUS_GLOBAL_RST_24H). */
  if (int_flag || ext_flag || g_sat_flags.ant_deploy_count >= ANT_DEPLOY_MAX_ATTEMPTS)
    {
      g_sat_flags.status_flags |= SAT_STATUS_ANT_DEPLOYED;
      sat_lifetime_flags_save_both();
      g_sat_flags_boot_initialized = true;
      printf("  Decision : FLAG = 1 (Already Deployed)\n");
      printf("  Action   : Skip 30:00 wait & burner -> Start M0+ and M4 NOW\n");
      printf("=======================================================\n\n");
      fflush(stdout);
      return;
    }

  if (g_sat_flags.ant_deploy_count > 0UL && !is_24h_reset)
    {
      sat_lifetime_flags_save_both();
      g_sat_flags_boot_initialized = true;
      printf("  Decision : Attempt %lu/%lu done (NOT 24h reset -> waiting 24h gap)\n",
             (unsigned long)g_sat_flags.ant_deploy_count,
             (unsigned long)ANT_DEPLOY_MAX_ATTEMPTS);
      printf("  Action   : Skip 30:00 wait & burner -> Start M0+ and M4 NOW\n");
      printf("=======================================================\n\n");
      fflush(stdout);
      return;
    }

  /* 4. Flag is 0 -> stop all subsystems for 30 minutes */

  printf("  Decision : FLAG = 0 (Not Deployed Yet)\n");
  printf("  Action   : Stop ALL for %02lu:%02lu -> Burn PA8+PA15 for %lu sec -> Save FLAG=1\n",
         (unsigned long)(ANT_DEPLOY_WAIT_SEC / 60UL),
         (unsigned long)(ANT_DEPLOY_WAIT_SEC % 60UL),
         (unsigned long)ANT_BURNER_DURATION_SEC);
  printf("=======================================================\n");
  fflush(stdout);

  ant_wait_seconds(ANT_DEPLOY_WAIT_SEC, 10, "HOLD", "PA8=OFF PA15=OFF M0+=STOPPED");

  /* 5. After 30 min -> enable PA8 (EN_UNREG) & PA15 (BURNER_SIGNAL) for 10 sec, then disable */
  obc_ant_run_burn_and_set_flag();
  g_sat_flags_boot_initialized = true;

  up = ant_uptime_sec();
  printf("[T+%02lu:%02lu] [DEPLOY] ALL DONE -> Starting M0+ (Radio) and M4 (OBC) now!\n\n",
         (unsigned long)(up / 60UL), (unsigned long)(up % 60UL));
  fflush(stdout);
}

static uint32_t g_global_reset_base_elapsed_sec = 0UL;
static uint32_t g_global_reset_last_bkp_sec     = 0UL;
static uint32_t g_global_reset_last_log_sec     = 0UL;

static void sat_global_reset_bkp_clear(void)
{
  wl55_bkp_domain_enable();
  WL55_TAMP_BKP3R = 0UL;
  WL55_TAMP_BKP4R = 0UL;
  g_global_reset_base_elapsed_sec = 0UL;
  g_global_reset_last_bkp_sec     = 0UL;
  g_global_reset_last_log_sec     = 0UL;
}

static void sat_global_reset_bkp_init(void)
{
  wl55_bkp_domain_enable();
  if (WL55_TAMP_BKP3R == GLOBAL_RST_BKP_MAGIC)
    {
      uint32_t saved_elapsed = WL55_TAMP_BKP4R;
      if (saved_elapsed > GLOBAL_RESET_INTERVAL_SEC)
        {
          saved_elapsed = GLOBAL_RESET_INTERVAL_SEC;
        }
      uint32_t adj = saved_elapsed + RSV_WDT_DOWNTIME_SEC;
      if (adj > GLOBAL_RESET_INTERVAL_SEC)
        {
          adj = GLOBAL_RESET_INTERVAL_SEC;
        }
      g_global_reset_base_elapsed_sec = adj;
      g_global_reset_last_bkp_sec     = adj;
      g_global_reset_last_log_sec     = adj;
      WL55_TAMP_BKP4R = adj;
      printf("[OBC_MAIN] [GLOBAL_RESET] Resumed 24h timer after reset: %lu / %lu s elapsed | ANT_DEPLOY=%u/%lu ANT_FLAG=%u\n",
             (unsigned long)adj, (unsigned long)GLOBAL_RESET_INTERVAL_SEC,
             (unsigned)g_sat_flags.ant_deploy_count,
             (unsigned long)ANT_DEPLOY_MAX_ATTEMPTS,
             ((g_sat_flags.status_flags & SAT_STATUS_ANT_DEPLOYED) != 0UL) ? 1U : 0U);
    }
  else
    {
      g_global_reset_base_elapsed_sec = 0UL;
      g_global_reset_last_bkp_sec     = 0UL;
      g_global_reset_last_log_sec     = 0UL;
      WL55_TAMP_BKP4R = 0UL;
      WL55_TAMP_BKP3R = GLOBAL_RST_BKP_MAGIC;
      printf("[OBC_MAIN] [GLOBAL_RESET] 24h Timer started: 00h 00m 00s elapsed (24h 00m 00s left) | ANT_DEPLOY=%u/%lu ANT_FLAG=%u WDT_RST=%u\n",
             (unsigned)g_sat_flags.ant_deploy_count,
             (unsigned long)ANT_DEPLOY_MAX_ATTEMPTS,
             ((g_sat_flags.status_flags & SAT_STATUS_ANT_DEPLOYED) != 0UL) ? 1U : 0U,
             (unsigned)g_sat_flags.wdt_reset_cnt);
    }
}

static void sat_check_24h_global_reset(struct timespec *reset_ref_ts)
{
  struct timespec now_ts;
  clock_gettime(CLOCK_MONOTONIC, &now_ts);

  if (now_ts.tv_sec < reset_ref_ts->tv_sec)
    {
      *reset_ref_ts = now_ts;
      return;
    }

  uint32_t mono_elapsed = (uint32_t)(now_ts.tv_sec - reset_ref_ts->tv_sec);
  uint32_t elapsed = g_global_reset_base_elapsed_sec + mono_elapsed;
  if (elapsed < GLOBAL_RESET_INTERVAL_SEC)
    {
      if ((elapsed - g_global_reset_last_bkp_sec) >= GLOBAL_RST_BKP_SAVE_INTERVAL_S)
        {
          wl55_bkp_domain_enable();
          WL55_TAMP_BKP4R = elapsed;
          WL55_TAMP_BKP3R = GLOBAL_RST_BKP_MAGIC;
          g_global_reset_last_bkp_sec = elapsed;
        }
      if ((elapsed - g_global_reset_last_log_sec) >= 60UL)
        {
          uint32_t rem = GLOBAL_RESET_INTERVAL_SEC - elapsed;
          g_global_reset_last_log_sec = elapsed;
          printf("[OBC_MAIN] [GLOBAL_RESET] 24h Timer: %02luh %02lum %02lus elapsed (%02luh %02lum %02lus left) | ANT_DEPLOY=%u/%lu ANT_FLAG=%u WDT_RST=%u\n",
                 (unsigned long)(elapsed / 3600UL),
                 (unsigned long)((elapsed % 3600UL) / 60UL),
                 (unsigned long)(elapsed % 60UL),
                 (unsigned long)(rem / 3600UL),
                 (unsigned long)((rem % 3600UL) / 60UL),
                 (unsigned long)(rem % 60UL),
                 (unsigned)g_sat_flags.ant_deploy_count,
                 (unsigned long)ANT_DEPLOY_MAX_ATTEMPTS,
                 ((g_sat_flags.status_flags & SAT_STATUS_ANT_DEPLOYED) != 0UL) ? 1U : 0U,
                 (unsigned)g_sat_flags.wdt_reset_cnt);
        }
      return;
    }

  /* Brief grace window so we don't cut an active RF downlink or camera capture */
  if ((sat_is_downlink_active() || g_camera_capture_active) &&
      elapsed < (GLOBAL_RESET_INTERVAL_SEC + GLOBAL_RESET_GRACE_SEC))
    {
      return;
    }

  /* 24 hours elapsed: increment lifetime days & persist to BOTH flashes */
  g_sat_flags.lifetime_days++;
  g_sat_flags.global_reset_cnt++;
  g_sat_flags.status_flags |= (SAT_STATUS_GLOBAL_RST_24H | SAT_STATUS_WDT_PB8_HIGH);

  printf("\n=============================================================\n");
  printf("[OBC_MAIN] [GLOBAL_RESET] 24h elapsed! Updating lifetime_days=%lu\n",
         (unsigned long)g_sat_flags.lifetime_days);
  printf("=============================================================\n");

  sat_lifetime_flags_save_both();
  /* Clear backup timer before asserting 24h reset so the next cycle starts at 0 */
  sat_global_reset_bkp_clear();
  fflush(stdout);
  usleep(50000); /* 50 ms settle after flash writes */

  /* Trigger PA11 Global Reset HIGH pulse (500 ms) */
  printf("[OBC_MAIN] [GLOBAL_RESET] Asserting PA11 HIGH...\n");
  fflush(stdout);

  WL55_RCC_AHB2ENR |= (1UL << 0);
  WL55_GPIOA_MODER   = (WL55_GPIOA_MODER & ~(3UL << 22)) | (1UL << 22);
  WL55_GPIOA_OTYPER &= ~(1UL << 11);
  WL55_GPIOA_BSRR    = (1UL << 11); /* PA11 HIGH */

  usleep(GLOBAL_RESET_PULSE_US);

  /* If external Global Reset IC is not populated (bench test), release PA11
   * and trigger the stm32_boot WDT/up_systemreset() fallback so the MCU
   * always performs a real reboot after 24h. */
  WL55_GPIOA_BSRR = (1UL << (11 + 16)); /* PA11 LOW */
  printf("[OBC_MAIN] [GLOBAL_RESET] PA11 did not reset -> triggering WDT/system reset fallback...\n");
  fflush(stdout);
  (*(volatile uint32_t *)0x20008048UL) = 0x57445452UL; /* OBC_WDT_RST_MAGIC_VAL ("WDTR") */
  while (1)
    {
      usleep(100000);
    }
}

static int mission_push_rb_retry(storage_part_t part, uint8_t flags,
                                 const uint8_t *buf, uint16_t len)
{
  int push_ret = -1;
  for (int pr = 0; pr < 10; pr++)
    {
      push_ret = storage_rb_push(part, flags, buf, len);
      if (push_ret == 0)
        {
          return 0;
        }
      sem_post(&g_telemetry_sem);
      usleep(5000);
    }
  return push_ret;
}

static size_t mission_capture_via_lpuart1(storage_part_t part, bool use_5v_rail,
                                          const char *cmd4, const char *tag,
                                          const char *out_path, uint32_t timeout_ms)
{
  g_camera_capture_active = true;
  storage_reset_last_final_stats(part);
  storage_rb_flush();
  storage_set_hold_mount(true);
  int prep_ret = storage_prepare_partition(part, true, NULL);
  if (prep_ret < 0)
    {
      printf("[OBC] WARNING: Pre-mount %s failed (ret=%d) -> will retry on first data chunk\n",
             tag, prep_ret);
    }

  if (use_5v_rail)
    {
      printf("\n[OBC] %s Power ON: PA0(5V) + PA12(3V3) + PC13(MSN)\n", tag);
      obc_msn_power(true);
    }
  else
    {
      printf("\n[OBC] %s Power ON: PA12(3V3) + PC13(MSN) ONLY (PA0 5V OFF)\n", tag);
      obc_msn_power_3v3_only(true);
    }

  int fd = open(CAM_UART_DEV, O_RDWR | O_NOCTTY | O_NONBLOCK);
  if (fd < 0)
    {
      printf("[OBC] %s Error: UART %s open failed (errno=%d)\n", tag, CAM_UART_DEV, errno);
      storage_set_hold_mount(false);
      storage_rb_flush();
      if (use_5v_rail) obc_msn_power(false); else obc_msn_power_3v3_only(false);
      g_camera_capture_active = false;
      return 0;
    }

  struct termios tio;
  if (tcgetattr(fd, &tio) == 0)
    {
      cfmakeraw(&tio);
      cfsetspeed(&tio, B115200);
      tio.c_cflag |= (CLOCAL | CREAD);
      tio.c_cflag &= ~PARENB;
      tio.c_cflag &= ~CSTOPB;
      tio.c_cflag &= ~CSIZE;
      tio.c_cflag |= CS8;
      tio.c_cc[VMIN]  = 0;
      tio.c_cc[VTIME] = 0;
      tcsetattr(fd, TCSANOW, &tio);
    }

  lpuart1_pc0_pc1_hw_setup();
  usleep(200000);
  lpuart1_pc0_pc1_hw_setup();
  tcflush(fd, TCIOFLUSH);

  /* Handshake "MSN" with MSN BUS */
  bool hs_ok = false;
  for (int attempt = 0; attempt < 16 && !hs_ok; attempt++)
    {
      if (WL55_LPUART1_ISR & 0x0FUL) WL55_LPUART1_ICR = 0x0FUL;
      tcflush(fd, TCIOFLUSH);
      write(fd, "MSN", 3);

      struct timespec hs_t0;
      clock_gettime(CLOCK_MONOTONIC, &hs_t0);
      int midx = 0;
      while (cam_elapsed_ms(&hs_t0) < 500)
        {
          if (WL55_LPUART1_ISR & 0x0FUL) WL55_LPUART1_ICR = 0x0FUL;
          struct pollfd pfd = { .fd = fd, .events = POLLIN };
          if (poll(&pfd, 1, 50) > 0 && (pfd.revents & POLLIN))
            {
              uint8_t ch = 0;
              if (read(fd, &ch, 1) == 1)
                {
                  if ((midx == 0 && ch == 'M') || (midx == 1 && ch == 'S')) midx++;
                  else if (midx == 2 && ch == 'N') { hs_ok = true; break; }
                  else midx = (ch == 'M') ? 1 : 0;
                }
            }
        }
    }

  if (!hs_ok)
    {
      printf("[OBC] %s Handshake 'MSN' FAILED\n", tag);
      close(fd);
      storage_set_hold_mount(false);
      storage_rb_flush();
      if (use_5v_rail) obc_msn_power(false); else obc_msn_power_3v3_only(false);
      g_camera_capture_active = false;
      return 0;
    }

  printf("[OBC] %s Handshake 'MSN' OK -> Sending '%s' command to MSN BUS\n", tag, cmd4);
  usleep(50000);
  tcflush(fd, TCIOFLUSH);
  write(fd, cmd4, 4);

  size_t total_rx = 0;
  size_t total_queued = 0;
  size_t next_log_at = 2048;
  bool logged_first_chunk = false;
  struct timespec t_start, t_last, t_last_eoi;
  clock_gettime(CLOCK_MONOTONIC, &t_start);
  t_last = t_start;
  t_last_eoi = t_start;

  uint8_t rx_buf[STORAGE_CHUNK_SIZE];
  uint8_t stage_buf[STORAGE_CHUNK_SIZE + 16];
  size_t stage_len = 0;
  uint8_t prev_b = 0;
  bool has_prev = false;
  bool seen_eoi = false;
  unsigned int eoi_count = 0;
  size_t eoi_stage_len = 0;
  bool footer_done = false;

  printf("[OBC] %s Capture started (stop on FF D9 footer, ceiling %lus)...\n",
         tag, (unsigned long)(timeout_ms / 1000U));

  while (!footer_done && cam_elapsed_ms(&t_start) < (int32_t)timeout_ms)
    {
      if (WL55_LPUART1_ISR & 0x0FUL) WL55_LPUART1_ICR = 0x0FUL;

      if (seen_eoi && cam_elapsed_ms(&t_last_eoi) >= 500)
        {
          stage_len = eoi_stage_len;
          footer_done = true;
          break;
        }
      if (total_rx > 0 && cam_elapsed_ms(&t_last) >= 10000)
        {
          printf("[OBC] %s Timeout: 10s silence after data -> stopping\n", tag);
          break;
        }
      if (total_rx == 0 && cam_elapsed_ms(&t_start) >= 25000)
        {
          printf("[OBC] %s Timeout: no data received in 25s -> stopping\n", tag);
          break;
        }

      struct pollfd pfd = { .fd = fd, .events = POLLIN };
      if (poll(&pfd, 1, 50) > 0 && (pfd.revents & POLLIN))
        {
          ssize_t n = read(fd, rx_buf, sizeof(rx_buf));
          if (n > 0)
            {
              if (!logged_first_chunk)
                {
                  logged_first_chunk = true;
                  ssize_t show = (n < 16) ? n : 16;
                  printf("[OBC] %s Captured data started (first %zd B):", tag, show);
                  for (ssize_t bi = 0; bi < show; bi++)
                    {
                      printf(" %02X", rx_buf[bi]);
                    }
                  printf("\n");
                }

              total_rx += (size_t)n;
              if (total_rx >= next_log_at)
                {
                  printf("[OBC] %s Capturing data... %u B received\n",
                         tag, (unsigned)total_rx);
                  next_log_at += 2048;
                }
              clock_gettime(CLOCK_MONOTONIC, &t_last);

              for (ssize_t i = 0; i < n; i++)
                {
                  uint8_t b = rx_buf[i];
                  stage_buf[stage_len++] = b;

                  if (!seen_eoi)
                    {
                      if (stage_len >= (STORAGE_CHUNK_SIZE + 2))
                        {
                          if (mission_push_rb_retry(part, STORAGE_FLAG_APPEND,
                                                    stage_buf, STORAGE_CHUNK_SIZE) == 0)
                            {
                              total_queued += STORAGE_CHUNK_SIZE;
                            }
                          else
                            {
                              printf("[OBC] %s WARNING: dropped %u B\n",
                                     tag, (unsigned)STORAGE_CHUNK_SIZE);
                            }
                          stage_len -= STORAGE_CHUNK_SIZE;
                          memmove(stage_buf, &stage_buf[STORAGE_CHUNK_SIZE], stage_len);
                        }

                      if (has_prev && prev_b == 0xFFU && b == 0xD9U)
                        {
                          seen_eoi = true;
                          eoi_count = 1;
                          eoi_stage_len = stage_len;
                          clock_gettime(CLOCK_MONOTONIC, &t_last_eoi);
                        }
                    }
                  else
                    {
                      if (has_prev && prev_b == 0xFFU && b == 0xD9U)
                        {
                          eoi_count++;
                          stage_len = eoi_stage_len; /* keep single trailing FF D9 */
                          clock_gettime(CLOCK_MONOTONIC, &t_last_eoi);
                          if (eoi_count >= 3U)
                            {
                              footer_done = true;
                              break;
                            }
                        }
                      else if (b == 0xFFU && stage_len == (eoi_stage_len + 1U))
                        {
                          /* Leading 0xFF of next FF D9 footer pair; wait for next byte */
                        }
                      else
                        {
                          /* Real payload byte after single FF D9: continue streaming */
                          seen_eoi = false;
                          eoi_count = 0;
                          if (stage_len >= (STORAGE_CHUNK_SIZE + 2))
                            {
                              if (mission_push_rb_retry(part, STORAGE_FLAG_APPEND,
                                                        stage_buf, STORAGE_CHUNK_SIZE) == 0)
                                {
                                  total_queued += STORAGE_CHUNK_SIZE;
                                }
                              else
                                {
                                  printf("[OBC] %s WARNING: dropped %u B\n",
                                         tag, (unsigned)STORAGE_CHUNK_SIZE);
                                }
                              stage_len -= STORAGE_CHUNK_SIZE;
                              memmove(stage_buf, &stage_buf[STORAGE_CHUNK_SIZE], stage_len);
                            }
                        }
                    }

                  prev_b = b;
                  has_prev = true;
                }
            }
        }
    }

  if (total_rx > 0)
    {
      if (!footer_done)
        {
          if ((stage_len + 2U) > sizeof(stage_buf))
            {
              if (mission_push_rb_retry(part, STORAGE_FLAG_APPEND,
                                        stage_buf, STORAGE_CHUNK_SIZE) == 0)
                {
                  total_queued += STORAGE_CHUNK_SIZE;
                }
              stage_len -= STORAGE_CHUNK_SIZE;
              memmove(stage_buf, &stage_buf[STORAGE_CHUNK_SIZE], stage_len);
            }
          stage_buf[stage_len++] = 0xFFU;
          stage_buf[stage_len++] = 0xD9U;
        }

      size_t off = 0;
      if (stage_len == 0)
        {
          mission_push_rb_retry(part, STORAGE_FLAG_FINAL, NULL, 0);
        }
      while (off < stage_len)
        {
          size_t rem = stage_len - off;
          uint16_t clen = (rem > STORAGE_CHUNK_SIZE) ? STORAGE_CHUNK_SIZE : (uint16_t)rem;
          uint8_t flags = STORAGE_FLAG_APPEND |
                          ((off + clen == stage_len) ? STORAGE_FLAG_FINAL : 0U);
          if (mission_push_rb_retry(part, flags, &stage_buf[off], clen) == 0)
            {
              total_queued += clen;
            }
          off += clen;
        }
    }
  else
    {
      mission_push_rb_retry(part, STORAGE_FLAG_FINAL, NULL, 0);
    }

  storage_set_hold_mount(false);
  storage_rb_flush();

  close(fd);
  size_t flash_written = storage_get_last_final_written(part);
  printf("[OBC] %s Captured %u B (%s) -> flash +%u B (total file=%ld B in %s). Power OFF.\n",
         tag, (unsigned)total_rx,
         footer_done ? "FF D9 footer" : "timeout",
         (unsigned)flash_written,
         storage_get_last_final_filesize(part), out_path);
  if (use_5v_rail) obc_msn_power(false); else obc_msn_power_3v3_only(false);
  g_camera_capture_active = false;
  if (total_rx > 0 && flash_written == 0)
    {
      printf("[OBC] %s ERROR: received %u B over UART but 0 B written to flash!\n",
             tag, (unsigned)total_rx);
      return 0;
    }
  (void)total_queued;
  return flash_written;
}

static size_t epdm_capture_via_lpuart1(uint8_t mcu_id)
{
  const char *cmd4 = "EPD1";
  const char *tag  = "EPDM-1min";
  uint32_t timeout_ms = 90000U;
  if (mcu_id == 0x07U)
    {
      cmd4 = "EPD3";
      tag  = "EPDM-3min";
      timeout_ms = 210000U;
    }
  else if (mcu_id == 0x08U)
    {
      cmd4 = "EPD5";
      tag  = "EPDM-5min";
      timeout_ms = 330000U;
    }
  return mission_capture_via_lpuart1(STORAGE_PART_EPDM, false, cmd4,
                                         tag, "/mnt/epdm/epdm.bin", timeout_ms);
}

static size_t adcs_capture_via_lpuart1(bool mtq_mode)
{
  if (mtq_mode)
    {
      /* Mode 2 (detumbling + 2 MTQ) runs 5 min (300 s) + handshake/flush margin */
      return mission_capture_via_lpuart1(STORAGE_PART_ADCS_MTQ, true, "ADC2",
                                             "ADCS-MTQ", "/mnt/adcs_mtq/adcs_mtq.bin", 360000U);
    }
  return mission_capture_via_lpuart1(STORAGE_PART_ADCS, true, "ADC1",
                                         "ADCS", "/mnt/adcs/adcs.bin", 120000U);
}

static const struct flash_part_desc_s *flash_part_find_by_addr(uint32_t addr, uint32_t *rel_offset)
{
  for (size_t i = 0; i < sizeof(g_flash_parts) / sizeof(g_flash_parts[0]); i++)
    {
      uint32_t base = g_flash_parts[i].base_addr;
      uint32_t sz   = g_flash_parts[i].size_bytes;
      if (addr >= base && (addr - base) < sz)
        {
          if (rel_offset != NULL)
            {
              *rel_offset = addr - base;
            }
          return &g_flash_parts[i];
        }
    }
  return NULL;
}

static uint32_t resolve_partition_addr(uint32_t raw_addr,
                                       uint32_t default_base,
                                       uint32_t default_size)
{
  /* If raw_addr already falls inside any non-HK1 partition, keep it as-is so
   * explicit cross-partition or skip addresses (e.g. 0x05800A00) are never
   * corrupted by adding another partition's base address. */
  if (raw_addr >= FLASH_PART_HK2_ADDR)
    {
      uint32_t rel = 0;
      if (flash_part_find_by_addr(raw_addr, &rel) != NULL)
        {
          return raw_addr;
        }
    }

  /* Otherwise, treat raw_addr as a relative offset inside the command's
   * default partition when it fits within that partition. */
  if (default_base != 0U && raw_addr < default_size)
    {
      return default_base + raw_addr;
    }

  return raw_addr;
}

static bool stream_raw_partition_from_flash(const struct flash_part_desc_s *part,
                                            uint32_t rel_offset,
                                            uint16_t num_pkts)
{
  if (part == NULL)
    {
      return false;
    }

  if (rel_offset >= part->size_bytes)
    {
      printf("[OBC_MAIN] [FLASH PART %s] Offset 0x%08lX exceeds partition size %lu B\n",
             part->name, (unsigned long)rel_offset, (unsigned long)part->size_bytes);
      return false;
    }

  /* Flush unified storage queue and unmount any active partition first */
  storage_rb_flush();

  if (part->base_addr == FLASH_PART_FSIZE_ADDR)
    {
      obc_log_partition_sizes(true);
    }

  if (ensure_named_partition_mounted(part->dev_path, part->mnt_path) < 0)
    {
      printf("[OBC_MAIN] [FLASH PART %s] Failed to mount %s (errno=%d)\n",
             part->name, part->dev_path, errno);
      return false;
    }

  int fd = -1;
  int err = 0;
  for (int attempt = 0; attempt < 3; attempt++)
    {
      fd = open(part->file_path, O_RDONLY);
      if (fd >= 0)
        {
          break;
        }
      err = errno;
      if (err != ENOMEM)
        {
          break;
        }
      printf("[OBC_MAIN] [FLASH PART %s] open ENOMEM attempt %d/3\n",
             part->name, attempt + 1);
      if (attempt < 2)
        {
          usleep(20000);
        }
    }
  if (fd < 0)
    {
      printf("[OBC_MAIN] [FLASH PART %s] No data file %s (errno=%d)\n",
             part->name, part->file_path, err);
      obc_umount_checked(part->mnt_path);
      if (err == ENOMEM)
        {
          obc_trigger_wdt_reset("open ENOMEM while reading partition");
        }
      return false;
    }

  off_t fsz = lseek(fd, 0, SEEK_END);
  if (fsz <= (off_t)rel_offset)
    {
      printf("[OBC_MAIN] [FLASH PART %s] Empty or offset out of range (size=%ld B, off=%lu B, max_skip=%lu pkts)\n",
             part->name, (long)fsz, (unsigned long)rel_offset,
             (unsigned long)(fsz > 0 ? ((uint32_t)(fsz - 1) / FLASH_DATA_LEN) : 0U));
      close(fd);
      umount(part->mnt_path);
      return false;
    }

  uint32_t avail_chunks = (uint32_t)(((uint32_t)fsz - rel_offset + FLASH_DATA_LEN - 1U) / FLASH_DATA_LEN);
  uint16_t actual_pkts = num_pkts;
  if (actual_pkts == 0U || (uint32_t)actual_pkts > avail_chunks)
    {
      actual_pkts = (avail_chunks > 65535U) ? 65535U : (uint16_t)avail_chunks;
    }

  uint16_t sent = 0;
  lseek(fd, (off_t)rel_offset, SEEK_SET);

  printf("[OBC_MAIN] [FLASH PART %s] Reading %u pkts (avail=%lu) from addr=0x%08lX (off=%lu B, file=%ld B)\n",
         part->name, (unsigned)actual_pkts, (unsigned long)avail_chunks,
         (unsigned long)(part->base_addr + rel_offset),
         (unsigned long)rel_offset, (long)fsz);

  for (uint16_t p = 0; p < actual_pkts; p++)
    {
      struct flash_chunk_s chunk;
      memset(&chunk, 0, sizeof(chunk));
      chunk.flash_addr = part->base_addr + rel_offset + (uint32_t)p * FLASH_DATA_LEN;
      chunk.pkt_idx    = p;
      chunk.total_pkts = actual_pkts;
      chunk.data_len   = FLASH_DATA_LEN;
      chunk.status     = 0;

      ssize_t n = read(fd, chunk.data, FLASH_DATA_LEN);
      if (n <= 0)
        {
          break;
        }
      if (n < (ssize_t)FLASH_DATA_LEN)
        {
          memset(&chunk.data[n], 0x00, FLASH_DATA_LEN - n);
        }

      int retries = 3000;
      while (!flash_data_write(&chunk) && retries-- > 0)
        {
          usleep(5000);
        }
      if (retries <= 0)
        {
          break;
        }

      sent++;
      ipcc_m4_send(IPCC_CH_FLASH);
      usleep(10000);
    }

  close(fd);
  umount(part->mnt_path);
  printf("[OBC_MAIN] [FLASH PART %s] Streamed %u/%u packets from 0x%08lX\n",
         part->name, (unsigned)sent, (unsigned)actual_pkts,
         (unsigned long)(part->base_addr + rel_offset));
  return (sent > 0);
}

static void seek_ptr_reset_ram(void);

static bool forceformat_partition_with_retry(const char *dev, const char *mnt)
{
  mkdir(mnt, 0777);
  umount(mnt);
  int ret = mount(dev, mnt, "littlefs", 0, "forceformat");
  if (ret < 0)
    {
      for (size_t j = 0; j < sizeof(g_flash_parts) / sizeof(g_flash_parts[0]); j++)
        {
          umount(g_flash_parts[j].mnt_path);
        }
      ret = mount(dev, mnt, "littlefs", 0, "forceformat");
    }
  if (ret == 0)
    {
      umount(mnt);
      return true;
    }
  printf("[OBC_MAIN] [ERASE ALL] ERROR: forceformat %s failed (errno=%d)\n",
         dev, errno);
  return false;
}

static void erase_all_flash_partitions(uint8_t mode)
{
  printf("[OBC_MAIN] [ERASE ALL] Starting FM-1 flash erase (mode=0x%02X)...\n", mode);
  storage_rb_flush();
  mkdir("/mnt", 0777);

  if (mode == 0xCC || mode == 0xAA)
    {
      forceformat_partition_with_retry("/dev/hk1", "/mnt/hk1");
      forceformat_partition_with_retry("/dev/hk2", "/mnt/hk2");
      printf("[OBC_MAIN] [ERASE ALL] Cleared HK_1 & HK_2 partitions\n");
    }

  if (mode == 0xDD || mode == 0xAA)
    {
      forceformat_partition_with_retry("/dev/cam_rgb", "/mnt/cam_rgb");
      forceformat_partition_with_retry("/dev/cam_nir", "/mnt/cam_nir");
      printf("[OBC_MAIN] [ERASE ALL] Cleared CAM RGB & CAM NIR partitions\n");
    }

  if (mode == 0xAA)
    {
      for (size_t i = 0; i < sizeof(g_flash_parts) / sizeof(g_flash_parts[0]); i++)
        {
          if (g_flash_parts[i].base_addr >= FLASH_PART_ADCS_ADDR &&
              g_flash_parts[i].base_addr != FLASH_PART_CAM_RGB_ADDR &&
              g_flash_parts[i].base_addr != FLASH_PART_CAM_NIR_ADDR)
            {
              forceformat_partition_with_retry(g_flash_parts[i].dev_path,
                                               g_flash_parts[i].mnt_path);
              printf("[OBC_MAIN] [ERASE ALL] Formatted %s (%s)\n",
                     g_flash_parts[i].name, g_flash_parts[i].dev_path);
            }
        }
      seek_ptr_reset_ram();
      sat_global_reset_bkp_clear();
      /* Also reset ANT_FLAG & deploy count in BOTH flashes so power OFF->ON
       * after ERASE ALL starts cleanly from Antenna Deployment Attempt 1/3. */
      g_sat_flags.status_flags &= ~(SAT_STATUS_ANT_DEPLOYED | SAT_STATUS_GLOBAL_RST_24H);
      g_sat_flags.ant_deploy_count = 0U;
      g_sat_flags.wdt_reset_cnt = 0U;
      sat_lifetime_flags_save_both();
      obc_ant_push_beacon2_flag();
      printf("[OBC_MAIN] [ERASE ALL] Reset ANT_FLAG=0 & deploy_count=0 (WL55 P99 + Micron)\n");
    }

  printf("[OBC_MAIN] [ERASE ALL] FM-1 flash erase complete!\n");
}

/****************************************************************************
 * FM1 / FM2 Partition Erase (53 01 1E D1/D2/D3/D4 <subcode>)
 ****************************************************************************/

#define RSV_ENTRY_MAGIC     0x52535631UL  /* "RSV1" */
#define SEEK_PTR_MAGIC      0x5345454BUL  /* "SEEK" */
#define RSV_STATE_PENDING   0x01U
#define RSV_STATE_DONE      0x02U

struct rsv_entry_s
{
  uint32_t magic;         /* RSV_ENTRY_MAGIC */
  uint32_t seq_id;        /* 0-based arrival priority index */
  uint32_t delay_sec;     /* Delay in seconds from cmd[9..12] */
  uint32_t target_uptime; /* Target ant_uptime_sec() for execution */
  uint8_t  cmd[13];       /* Original 13-byte telecommand */
  uint8_t  state;         /* RSV_STATE_PENDING / RSV_STATE_DONE */
  uint16_t boot_id;       /* Boot cycle when queued (low 16 bits) */
};

_Static_assert(sizeof(struct rsv_entry_s) == 32, "rsv_entry_s must be 32 bytes");

struct seek_ptr_s
{
  uint32_t magic;         /* SEEK_PTR_MAGIC */
  uint32_t read_index;    /* Next unread entry index in rsv.bin */
  uint32_t read_offset;   /* Byte offset = read_index * sizeof(rsv_entry_s) */
  uint32_t total_entries; /* Total entries written to rsv.bin */
};

_Static_assert(sizeof(struct seek_ptr_s) == 16, "seek_ptr_s must be 16 bytes");

static struct seek_ptr_s g_seek_ptr =
{
  .magic         = SEEK_PTR_MAGIC,
  .read_index    = 0,
  .read_offset   = 0,
  .total_entries = 0
};
static bool g_seek_ptr_loaded = false;

#define RSV_RAM_FALLBACK_CAP 8U
#define RSV_BKP_MAGIC        0x52535642UL  /* "RSVB" */

static void rsv_bkp_save(uint32_t seq_id, uint32_t rem_sec)
{
  wl55_bkp_domain_enable();
  WL55_TAMP_BKP1R = seq_id;
  WL55_TAMP_BKP2R = rem_sec;
  WL55_TAMP_BKP0R = RSV_BKP_MAGIC;
}

static bool rsv_bkp_load(uint32_t seq_id, uint32_t *rem_out)
{
  wl55_bkp_domain_enable();
  if (WL55_TAMP_BKP0R == RSV_BKP_MAGIC && WL55_TAMP_BKP1R == seq_id)
    {
      *rem_out = WL55_TAMP_BKP2R;
      return true;
    }
  return false;
}

static void rsv_bkp_clear(void)
{
  wl55_bkp_domain_enable();
  WL55_TAMP_BKP0R = 0U;
}

static struct rsv_entry_s g_rsv_head_ent;
static bool     g_rsv_head_valid  = false;
static uint32_t g_rsv_head_idx    = 0U;
static uint32_t g_rsv_last_log_up = 0U;
static struct rsv_entry_s g_rsv_ram_q[RSV_RAM_FALLBACK_CAP];
static uint8_t  g_rsv_ram_head    = 0U;
static uint8_t  g_rsv_ram_tail    = 0U;
static uint8_t  g_rsv_ram_count   = 0U;

static const char *rsv_cmd_name(const uint8_t *cmd13)
{
  if (cmd13 == NULL)
    {
      return "MISSION";
    }
  if (cmd13[1] == CMD_TYPE_CAMERA)
    {
      return "CAMERA";
    }
  if (cmd13[1] == 0x09U)
    {
      return "CAM_VGA";
    }
  if (cmd13[1] == 0x0AU)
    {
      return "CAM_QVGA";
    }
  if (cmd13[1] == CMD_TYPE_ADCS || cmd13[1] == 0x06U)
    {
      return "ADCS";
    }
  if (cmd13[1] == CMD_TYPE_EPDM || cmd13[1] == 0x07U || cmd13[1] == 0x08U)
    {
      return "EPDM";
    }
  return "MISSION";
}

static void rsv_format_duration(uint32_t sec, char *buf, size_t len)
{
  uint32_t h = sec / 3600U;
  uint32_t m = (sec % 3600U) / 60U;
  uint32_t s = sec % 60U;

  if (h > 0U)
    {
      snprintf(buf, len, "%luh %lum %lus",
               (unsigned long)h, (unsigned long)m, (unsigned long)s);
    }
  else if (m > 0U)
    {
      snprintf(buf, len, "%lum %lus",
               (unsigned long)m, (unsigned long)s);
    }
  else
    {
      snprintf(buf, len, "%lus", (unsigned long)s);
    }
}

static void seek_ptr_reset_ram(void)
{
  g_seek_ptr.magic         = SEEK_PTR_MAGIC;
  g_seek_ptr.read_index    = 0;
  g_seek_ptr.read_offset   = 0;
  g_seek_ptr.total_entries = 0;
  g_seek_ptr_loaded        = true;
  g_rsv_head_valid         = false;
}

static void seek_ptr_save(void)
{
  storage_rb_flush();
  if (ensure_named_partition_mounted("/dev/seek_ptr", "/mnt/seek_ptr") < 0)
    {
      return;
    }

  int fd = open("/mnt/seek_ptr/seek.bin", O_WRONLY | O_CREAT | O_TRUNC, 0666);
  if (fd >= 0)
    {
      g_seek_ptr.magic       = SEEK_PTR_MAGIC;
      g_seek_ptr.read_offset = g_seek_ptr.read_index * (uint32_t)sizeof(struct rsv_entry_s);
      write(fd, &g_seek_ptr, sizeof(g_seek_ptr));
      fsync(fd);
      close(fd);
    }
  umount("/mnt/seek_ptr");
}

static void seek_ptr_load_once(void)
{
  if (g_seek_ptr_loaded)
    {
      return;
    }
  g_seek_ptr_loaded = true;

  storage_rb_flush();
  bool seek_valid = false;
  if (ensure_named_partition_mounted("/dev/seek_ptr", "/mnt/seek_ptr") >= 0)
    {
      int fd = open("/mnt/seek_ptr/seek.bin", O_RDONLY);
      if (fd >= 0)
        {
          struct seek_ptr_s tmp;
          if (read(fd, &tmp, sizeof(tmp)) == (ssize_t)sizeof(tmp) &&
              tmp.magic == SEEK_PTR_MAGIC)
            {
              g_seek_ptr = tmp;
              g_seek_ptr.read_offset = g_seek_ptr.read_index * (uint32_t)sizeof(struct rsv_entry_s);
              seek_valid = true;
            }
          close(fd);
        }
      umount("/mnt/seek_ptr");
    }

  /* Ensure total_entries matches actual rsv.bin size if rsv.bin exists */
  if (ensure_named_partition_mounted("/dev/rsv_table", "/mnt/rsv_table") >= 0)
    {
      int fd = open("/mnt/rsv_table/rsv.bin", O_RDONLY);
      if (fd >= 0)
        {
          off_t fsz = lseek(fd, 0, SEEK_END);
          if (fsz >= 0)
            {
              uint32_t actual = (uint32_t)(fsz / (off_t)sizeof(struct rsv_entry_s));
              if (actual != g_seek_ptr.total_entries)
                {
                  g_seek_ptr.total_entries = actual;
                }
              if (!seek_valid || g_seek_ptr.read_index > g_seek_ptr.total_entries)
                {
                  /* Never replay old rsv_table entries if seek.bin was missing/erased */
                  g_seek_ptr.read_index  = g_seek_ptr.total_entries;
                  g_seek_ptr.read_offset = g_seek_ptr.read_index * (uint32_t)sizeof(struct rsv_entry_s);
                }
            }
          close(fd);
        }
      umount("/mnt/rsv_table");
    }
}

static bool rsv_enqueue_command(const uint8_t *cmd13, uint32_t delay_sec)
{
  seek_ptr_load_once();
  storage_rb_flush();

  uint32_t now_up = ant_uptime_sec();
  /* Clamp reservation delay to 7 days and guard against uint32_t wrap */
  if (delay_sec > 604800UL)
    {
      delay_sec = 604800UL;
    }
  if (delay_sec > (UINT32_MAX - now_up))
    {
      delay_sec = UINT32_MAX - now_up;
    }
  char dur_buf[32];
  rsv_format_duration(delay_sec, dur_buf, sizeof(dur_buf));

  struct rsv_entry_s ent;
  memset(&ent, 0, sizeof(ent));
  ent.magic         = RSV_ENTRY_MAGIC;
  ent.seq_id        = g_seek_ptr.total_entries;
  ent.delay_sec     = delay_sec;
  ent.target_uptime = now_up + delay_sec;
  memcpy(ent.cmd, cmd13, CMD_PAYLOAD_LEN);
  ent.state         = RSV_STATE_PENDING;
  ent.boot_id       = (uint16_t)(g_sat_flags.boot_count & 0xFFFFU);

  printf("[OBC_MAIN] [RSV] RECEIVED %s reservation: runs after %s (%lu s) | now T+%lu s -> target T+%lu s\n",
         rsv_cmd_name(cmd13), dur_buf, (unsigned long)delay_sec,
         (unsigned long)now_up, (unsigned long)ent.target_uptime);

  bool flash_ok = false;
  if (ensure_named_partition_mounted("/dev/rsv_table", "/mnt/rsv_table") < 0)
    {
      printf("[OBC_MAIN] [RSV] WARNING: Failed to mount /dev/rsv_table -> using RAM fallback\n");
    }
  else
    {
      int fd = open("/mnt/rsv_table/rsv.bin", O_RDWR | O_CREAT | O_APPEND, 0666);
      if (fd < 0)
        {
          printf("[OBC_MAIN] [RSV] WARNING: Failed to open /mnt/rsv_table/rsv.bin (errno=%d) -> using RAM fallback\n", errno);
          umount("/mnt/rsv_table");
        }
      else
        {
          off_t fsz = lseek(fd, 0, SEEK_END);
          uint32_t seq_id = (fsz > 0) ? (uint32_t)(fsz / (off_t)sizeof(struct rsv_entry_s)) : 0U;
          ent.seq_id = seq_id;

          ssize_t wr = write(fd, &ent, sizeof(ent));
          fsync(fd);
          close(fd);
          umount("/mnt/rsv_table");

          if (wr == (ssize_t)sizeof(ent))
            {
              /* Preserve FIFO order: only advance seek_ptr to seq_id if no earlier entries are pending */
              bool queue_was_empty = (g_seek_ptr.read_index >= g_seek_ptr.total_entries);
              if (queue_was_empty)
                {
                  g_seek_ptr.read_index  = seq_id;
                  g_seek_ptr.read_offset = seq_id * (uint32_t)sizeof(struct rsv_entry_s);
                  g_rsv_head_ent         = ent;
                  g_rsv_head_idx         = seq_id;
                  g_rsv_head_valid       = true;
                  g_rsv_last_log_up      = now_up;
                }
              g_seek_ptr.total_entries = seq_id + 1U;
              seek_ptr_save();
              flash_ok = true;
              printf("[OBC_MAIN] [RSV] Queued #%lu (priority=%lu) runs after %s (%lu s) -> target_up=%lu s | seek_read_idx=%lu/%lu\n",
                     (unsigned long)seq_id, (unsigned long)(seq_id + 1U),
                     dur_buf, (unsigned long)delay_sec, (unsigned long)ent.target_uptime,
                     (unsigned long)g_seek_ptr.read_index, (unsigned long)g_seek_ptr.total_entries);
            }
          else
            {
              printf("[OBC_MAIN] [RSV] Write failed (wr=%zd) -> using RAM fallback\n", wr);
            }
        }
    }

  if (!flash_ok)
    {
      if (g_rsv_ram_count < RSV_RAM_FALLBACK_CAP)
        {
          g_rsv_ram_q[g_rsv_ram_tail] = ent;
          g_rsv_ram_tail = (uint8_t)((g_rsv_ram_tail + 1U) % RSV_RAM_FALLBACK_CAP);
          g_rsv_ram_count++;
          g_rsv_last_log_up = now_up;
          printf("[OBC_MAIN] [RSV] Queued in RAM (%u/%u) | runs after %s (%lu s)\n",
                 (unsigned)g_rsv_ram_count, (unsigned)RSV_RAM_FALLBACK_CAP,
                 dur_buf, (unsigned long)delay_sec);
          return true;
        }
      printf("[OBC_MAIN] [RSV] ERROR: RAM fallback queue full\n");
      return false;
    }

  return true;
}

static bool rsv_execute_mission_cmd(const uint8_t *cmd13, bool send_ipcc_ack)
{
  bool ok = false;
  if (sat_get_power_mode() != SAT_POWER_MODE_NORMAL)
    {
      printf("[OBC_MAIN] [RSV] Skipping mission (power mode=%lu != NORMAL)\n",
             (unsigned long)sat_get_power_mode());
      if (send_ipcc_ack)
        {
          SHARED_FLASH_REQ->seq = 0;
          ipcc_m4_send(IPCC_CH_COMMAND);
        }
      return false;
    }
  bool is_real_cam_cap = is_camera_mission_cmd(cmd13);

  if (is_real_cam_cap)
    {
      printf("[OBC] Command: CAMERA MISSION\n");
      size_t cap_len = camera_capture_for_cmd(cmd13);
      ok = (cap_len > 0);
      if (send_ipcc_ack)
        {
          SHARED_FLASH_REQ->seq = ok ? 1 : 0;
          printf("[OBC] Submitted capture status to M0+: %s (%u B)\n",
                 ok ? "OK" : "FAIL", (unsigned)cap_len);
          fflush(stdout);
          usleep(25000);
          ipcc_m4_send(IPCC_CH_COMMAND);
        }
    }
  else if (cmd13[1] == CMD_TYPE_EPDM || cmd13[1] == 0x07U || cmd13[1] == 0x08U)
    {
      int mins = (cmd13[1] == 0x08U) ? 5 : (cmd13[1] == 0x07U) ? 3 : 1;
      printf("[OBC_MAIN] Command: EPDM RUN MISSION (3.3V only, %d min)\n", mins);
      size_t epdm_len = epdm_capture_via_lpuart1(cmd13[1]);
      ok = (epdm_len > 0);
      if (send_ipcc_ack)
        {
          SHARED_FLASH_REQ->seq = ok ? 1 : 0;
          ipcc_m4_send(IPCC_CH_COMMAND);
        }
    }
  else if (cmd13[1] == CMD_TYPE_ADCS || cmd13[1] == 0x06U)
    {
      bool mtq_mode = (cmd13[1] == 0x06U);
      printf("[OBC_MAIN] Command: ADCS RUN %s (5V+3.3V+PC13, %d min @ 1 Hz)\n",
             mtq_mode ? "MODE 2 (EKF B-dot + 2 MTQ)" : "MODE 1 (Gyro+Mag only)",
             mtq_mode ? 5 : 1);
      size_t adcs_len = adcs_capture_via_lpuart1(mtq_mode);
      ok = (adcs_len > 0);
      if (send_ipcc_ack)
        {
          SHARED_FLASH_REQ->seq = ok ? 1 : 0;
          ipcc_m4_send(IPCC_CH_COMMAND);
        }
    }
  return ok;
}

static void rsv_process_pending(void)
{
  /* 1. Service RAM fallback queue if flash mount failed on enqueue */
  if (g_rsv_ram_count > 0U)
    {
      struct rsv_entry_s *rent = &g_rsv_ram_q[g_rsv_ram_head];
      uint32_t now_up = ant_uptime_sec();
      if (now_up >= rent->target_uptime)
        {
          if (sat_get_power_mode() != SAT_POWER_MODE_NORMAL)
            {
              if ((now_up - rent->target_uptime) < 7200UL)
                {
                  if (now_up != g_rsv_last_log_up && (now_up - g_rsv_last_log_up) >= 60U)
                    {
                      g_rsv_last_log_up = now_up;
                      printf("[OBC_MAIN] [RSV] Deferred RAM #%lu (%s): waiting for NORMAL power mode\n",
                             (unsigned long)rent->seq_id, rsv_cmd_name(rent->cmd));
                    }
                  return;
                }
              printf("[OBC_MAIN] [RSV] Expired RAM #%lu (%s): >2h in low power -> dropping\n",
                     (unsigned long)rent->seq_id, rsv_cmd_name(rent->cmd));
              g_rsv_ram_head = (uint8_t)((g_rsv_ram_head + 1U) % RSV_RAM_FALLBACK_CAP);
              g_rsv_ram_count--;
              return;
            }
          struct rsv_entry_s exec_ent = *rent;
          g_rsv_ram_head = (uint8_t)((g_rsv_ram_head + 1U) % RSV_RAM_FALLBACK_CAP);
          g_rsv_ram_count--;
          printf("\n[OBC_MAIN] [RSV] TIME REACHED! Executing RAM #%lu (%s, MCU=0x%02X OP=%02X %02X %02X)\n",
                 (unsigned long)exec_ent.seq_id, rsv_cmd_name(exec_ent.cmd),
                 exec_ent.cmd[1], exec_ent.cmd[2], exec_ent.cmd[3], exec_ent.cmd[4]);
          rsv_execute_mission_cmd(exec_ent.cmd, false);
          return;
        }
      else
        {
          uint32_t rem = rent->target_uptime - now_up;
          if (now_up != g_rsv_last_log_up && (rem <= 5U || (now_up - g_rsv_last_log_up) >= 10U))
            {
              char rem_buf[32];
              g_rsv_last_log_up = now_up;
              rsv_format_duration(rem, rem_buf, sizeof(rem_buf));
              printf("[OBC_MAIN] [RSV] Pending RAM #%lu (%s): runs after %s (%lu s left)\n",
                     (unsigned long)rent->seq_id, rsv_cmd_name(rent->cmd),
                     rem_buf, (unsigned long)rem);
            }
        }
    }

  /* 2. Service flash-backed RSV_Table via RAM cache (no 50 Hz LittleFS remount) */
  seek_ptr_load_once();
  if (g_seek_ptr.read_index >= g_seek_ptr.total_entries)
    {
      g_rsv_head_valid = false;
      return;
    }

  if (!g_rsv_head_valid || g_rsv_head_idx != g_seek_ptr.read_index)
    {
      storage_rb_flush();
      if (ensure_named_partition_mounted("/dev/rsv_table", "/mnt/rsv_table") < 0)
        {
          return;
        }

      int fd = open("/mnt/rsv_table/rsv.bin", O_RDONLY);
      if (fd < 0)
        {
          umount("/mnt/rsv_table");
          return;
        }

      struct rsv_entry_s ent;
      memset(&ent, 0, sizeof(ent));
      lseek(fd, (off_t)g_seek_ptr.read_offset, SEEK_SET);
      ssize_t rd = read(fd, &ent, sizeof(ent));
      close(fd);
      umount("/mnt/rsv_table");

      if (rd != (ssize_t)sizeof(ent) || ent.magic != RSV_ENTRY_MAGIC)
        {
          /* Skip corrupted/invalid slot so seek pointer never gets stuck */
          g_seek_ptr.read_index++;
          seek_ptr_save();
          g_rsv_head_valid = false;
          return;
        }

      g_rsv_head_ent   = ent;
      g_rsv_head_idx   = g_seek_ptr.read_index;
      g_rsv_head_valid = true;

      uint32_t load_up = ant_uptime_sec();
      if (g_rsv_head_ent.boot_id != (uint16_t)(g_sat_flags.boot_count & 0xFFFFU))
        {
          uint32_t saved_rem = 0U;
          if (rsv_bkp_load(g_rsv_head_ent.seq_id, &saved_rem))
            {
              uint32_t adj_rem = (saved_rem > RSV_WDT_DOWNTIME_SEC)
                                 ? (saved_rem - RSV_WDT_DOWNTIME_SEC)
                                 : 0U;
              g_rsv_head_ent.target_uptime = load_up + adj_rem;
              printf("[OBC_MAIN] [RSV] Resumed #%lu (%s) after WDT reset: %lu s left (saved %lu s)\n",
                     (unsigned long)g_seek_ptr.read_index,
                     rsv_cmd_name(g_rsv_head_ent.cmd),
                     (unsigned long)adj_rem, (unsigned long)saved_rem);
            }
          else
            {
              g_rsv_head_ent.target_uptime = load_up + g_rsv_head_ent.delay_sec;
            }
          g_rsv_head_ent.boot_id = (uint16_t)(g_sat_flags.boot_count & 0xFFFFU);
        }
      if (g_rsv_head_ent.target_uptime > load_up)
        {
          rsv_bkp_save(g_rsv_head_ent.seq_id, g_rsv_head_ent.target_uptime - load_up);
        }
    }

  uint32_t now_up = ant_uptime_sec();
  uint32_t target = g_rsv_head_ent.target_uptime;

  if (now_up < target)
    {
      uint32_t rem = target - now_up;
      if (now_up != g_rsv_last_log_up && (rem <= 5U || (now_up - g_rsv_last_log_up) >= 10U))
        {
          char rem_buf[32];
          g_rsv_last_log_up = now_up;
          rsv_bkp_save(g_rsv_head_ent.seq_id, rem);
          rsv_format_duration(rem, rem_buf, sizeof(rem_buf));
          printf("[OBC_MAIN] [RSV] Pending #%lu (%s): runs after %s (%lu s left, target T+%lu s)\n",
                 (unsigned long)g_seek_ptr.read_index,
                 rsv_cmd_name(g_rsv_head_ent.cmd),
                 rem_buf, (unsigned long)rem, (unsigned long)target);
        }
      return;
    }

  /* Defer execution if battery is not in NORMAL mode (expire after 2h so queue never stalls) */
  if (sat_get_power_mode() != SAT_POWER_MODE_NORMAL)
    {
      if ((now_up - target) < 7200UL)
        {
          if (now_up != g_rsv_last_log_up && (now_up - g_rsv_last_log_up) >= 60U)
            {
              g_rsv_last_log_up = now_up;
              printf("[OBC_MAIN] [RSV] Deferred #%lu (%s): waiting for NORMAL power mode\n",
                     (unsigned long)g_seek_ptr.read_index,
                     rsv_cmd_name(g_rsv_head_ent.cmd));
            }
          return;
        }
      printf("[OBC_MAIN] [RSV] Expired #%lu (%s): >2h in low power -> dropping\n",
             (unsigned long)g_seek_ptr.read_index,
             rsv_cmd_name(g_rsv_head_ent.cmd));
      g_rsv_head_valid = false;
      rsv_bkp_clear();
      g_seek_ptr.read_index++;
      g_seek_ptr.read_offset = g_seek_ptr.read_index * (uint32_t)sizeof(struct rsv_entry_s);
      seek_ptr_save();
      return;
    }

  /* Shift Seek Pointer BEFORE executing so OBC never re-runs an old command */
  struct rsv_entry_s exec_ent = g_rsv_head_ent;
  uint32_t exec_idx = g_seek_ptr.read_index;
  g_rsv_head_valid = false;
  rsv_bkp_clear();
  g_seek_ptr.read_index++;
  g_seek_ptr.read_offset = g_seek_ptr.read_index * (uint32_t)sizeof(struct rsv_entry_s);
  seek_ptr_save();

  printf("\n[OBC_MAIN] [RSV] TIME REACHED! Executing #%lu (%s, MCU=0x%02X OP=%02X %02X %02X) | Seek_Ptr -> %lu/%lu\n",
         (unsigned long)exec_idx, rsv_cmd_name(exec_ent.cmd),
         exec_ent.cmd[1], exec_ent.cmd[2], exec_ent.cmd[3], exec_ent.cmd[4],
         (unsigned long)g_seek_ptr.read_index, (unsigned long)g_seek_ptr.total_entries);
  rsv_execute_mission_cmd(exec_ent.cmd, false);
}

static const struct flash_part_desc_s *find_fm1_erase_partition(uint8_t d_byte, uint8_t f_byte)
{
  const char *dev = NULL;
  if (d_byte == 0xD1U)
    {
      switch (f_byte)
        {
          case 0xF3U: dev = "/dev/hk1";       break; /* HK-1 */
          case 0xFAU: dev = "/dev/hk2";       break; /* HK-2 */
          case 0xF1U: dev = "/dev/imp_flags"; break; /* FLAG */
          case 0xF4U: dev = "/dev/rsv_table"; break; /* RSV-TABLE */
          case 0xF0U: dev = "/dev/seek_ptr";  break; /* SEEK-POINTER */
          default: break;
        }
    }
  else if (d_byte == 0xD2U)
    {
      switch (f_byte)
        {
          case 0xF1U: dev = "/dev/cam_log";  break; /* CAM-LOG */
          case 0xF5U: dev = "/dev/cam_rgb";  break; /* CAM-RGB (matches 1D D2 F5) */
          case 0xF6U: dev = "/dev/cam_nir";  break; /* CAM-NIR (matches 1D D2 F6) */
          case 0xF7U: dev = "/dev/epdm";     break; /* EPDM */
          case 0xF8U: dev = "/dev/adcs";     break; /* ADCS */
          case 0xF9U: dev = "/dev/adcs_mtq"; break; /* ADCS-MTQ */
          case 0xFBU: dev = "/dev/dpm";      break; /* DP-M */
          default: break;
        }
    }
  if (dev == NULL)
    {
      return NULL;
    }
  for (size_t i = 0; i < sizeof(g_flash_parts) / sizeof(g_flash_parts[0]); i++)
    {
      if (strcmp(g_flash_parts[i].dev_path, dev) == 0)
        {
          return &g_flash_parts[i];
        }
    }
  return NULL;
}

static bool erase_single_flash_partition(const struct flash_part_desc_s *part)
{
  if (part == NULL)
    {
      return false;
    }
  storage_rb_flush();
  mkdir("/mnt", 0777);
  mkdir(part->mnt_path, 0777);
  umount(part->mnt_path);
  int ret = mount(part->dev_path, part->mnt_path, "littlefs", 0, "forceformat");
  if (ret == 0)
    {
      umount(part->mnt_path);
      if (strcmp(part->dev_path, "/dev/seek_ptr") == 0)
        {
          seek_ptr_reset_ram();
        }
      else if (strcmp(part->dev_path, "/dev/rsv_table") == 0)
        {
          seek_ptr_reset_ram();
          seek_ptr_save();
        }
      printf("[OBC_MAIN] [FM1 ERASE] Formatted %s (%s)\n", part->name, part->dev_path);
      return true;
    }
  printf("[OBC_MAIN] [FM1 ERASE] ERROR: forceformat %s failed (errno=%d)\n",
         part->dev_path, errno);
  return false;
}

static bool msn_lpuart1_handshake_open(int *out_fd);

static bool forward_fm2_erase_to_msn_bus(const uint8_t *cmd13)
{
  printf("[OBC_MAIN] [FM2 ERASE] Forwarding %02X %02X %02X to MSN_BUS (ADCS/EPDM/CAM)...\n",
         cmd13[2], cmd13[3], cmd13[4]);

  int fd = -1;
  bool hs_ok = msn_lpuart1_handshake_open(&fd);
  bool erase_ok = false;
  if (hs_ok)
    {
      usleep(50000);
      tcflush(fd, TCIFLUSH);
      if (WL55_LPUART1_ISR & 0x0FUL) WL55_LPUART1_ICR = 0x0FUL;
      write(fd, cmd13, CMD_PAYLOAD_LEN);
      printf("[OBC_MAIN] [FM2 ERASE] Sent 13B command to MSN_BUS, waiting up to 38s for erase ACK...\n");

      struct timespec er_t0;
      clock_gettime(CLOCK_MONOTONIC, &er_t0);
      while (cam_elapsed_ms(&er_t0) < 38000)
        {
          if (WL55_LPUART1_ISR & 0x0FUL) WL55_LPUART1_ICR = 0x0FUL;
          struct pollfd pfd = { .fd = fd, .events = POLLIN };
          if (poll(&pfd, 1, 100) > 0 && (pfd.revents & POLLIN))
            {
              uint8_t resp = 0;
              if (read(fd, &resp, 1) == 1)
                {
                  if (resp == 0xAC)
                    {
                      erase_ok = true;
                      printf("[OBC_MAIN] [FM2 ERASE] MSN_BUS erase ACK (0xAC) received\n");
                      break;
                    }
                  else if (resp == 0xEE)
                    {
                      printf("[OBC_MAIN] [FM2 ERASE] MSN_BUS erase NACK (0xEE)\n");
                      break;
                    }
                }
            }
        }
      if (!erase_ok)
        {
          printf("[OBC_MAIN] [FM2 ERASE] MSN_BUS erase ACK timeout/fail\n");
        }
      close(fd);
      obc_msn_power(false);
    }
  else
    {
      printf("[OBC_MAIN] [FM2 ERASE] MSN handshake failed\n");
    }

  return hs_ok && erase_ok;
}

static bool msn_lpuart1_handshake_open(int *out_fd)
{
  obc_msn_power(true);
  int fd = open(CAM_UART_DEV, O_RDWR | O_NOCTTY | O_NONBLOCK);
  if (fd < 0)
    {
      obc_msn_power(false);
      return false;
    }

  struct termios tio;
  if (tcgetattr(fd, &tio) == 0)
    {
      cfmakeraw(&tio);
      cfsetspeed(&tio, B115200);
      tio.c_cflag |= (CLOCAL | CREAD);
      tio.c_cflag &= ~PARENB;
      tio.c_cflag &= ~CSTOPB;
      tio.c_cflag &= ~CSIZE;
      tio.c_cflag |= CS8;
      tio.c_cc[VMIN]  = 0;
      tio.c_cc[VTIME] = 0;
      tcsetattr(fd, TCSANOW, &tio);
    }

  lpuart1_pc0_pc1_hw_setup();
  usleep(200000);
  lpuart1_pc0_pc1_hw_setup();
  tcflush(fd, TCIOFLUSH);

  for (int attempt = 0; attempt < 16; attempt++)
    {
      if (WL55_LPUART1_ISR & 0x0FUL) WL55_LPUART1_ICR = 0x0FUL;
      tcflush(fd, TCIOFLUSH);
      write(fd, "MSN", 3);

      struct timespec hs_t0;
      clock_gettime(CLOCK_MONOTONIC, &hs_t0);
      int midx = 0;
      while (cam_elapsed_ms(&hs_t0) < 500)
        {
          if (WL55_LPUART1_ISR & 0x0FUL) WL55_LPUART1_ICR = 0x0FUL;
          struct pollfd pfd = { .fd = fd, .events = POLLIN };
          if (poll(&pfd, 1, 50) > 0 && (pfd.revents & POLLIN))
            {
              uint8_t ch = 0;
              if (read(fd, &ch, 1) == 1)
                {
                  if ((midx == 0 && ch == 'M') || (midx == 1 && ch == 'S')) midx++;
                  else if (midx == 2 && ch == 'N')
                    {
                      *out_fd = fd;
                      return true;
                    }
                  else midx = (ch == 'M') ? 1 : 0;
                }
            }
        }
    }

  close(fd);
  obc_msn_power(false);
  return false;
}

static bool lpuart1_read_exact(int fd, uint8_t *buf, size_t len, int timeout_ms)
{
  size_t got = 0;
  struct timespec t0;
  clock_gettime(CLOCK_MONOTONIC, &t0);
  while (got < len && cam_elapsed_ms(&t0) < timeout_ms)
    {
      if (WL55_LPUART1_ISR & 0x0FUL) WL55_LPUART1_ICR = 0x0FUL;
      struct pollfd pfd = { .fd = fd, .events = POLLIN };
      if (poll(&pfd, 1, 50) > 0 && (pfd.revents & POLLIN))
        {
          ssize_t n = read(fd, buf + got, len - got);
          if (n > 0)
            {
              got += (size_t)n;
              clock_gettime(CLOCK_MONOTONIC, &t0);
            }
        }
    }
  return (got == len);
}

static uint16_t fm2_crc16(const uint8_t *buf, size_t len);

static bool copy_fm1_to_fm2_msn_bus(const uint8_t *cmd13)
{
  const struct flash_part_desc_s *part = find_fm1_erase_partition(0xD1U, cmd13[4]);
  if (part == NULL)
    {
      printf("[OBC_MAIN] [FM2 COPY] Unknown partition subcode 0x%02X\n", cmd13[4]);
      return false;
    }

  storage_rb_flush();
  if (ensure_named_partition_mounted(part->dev_path, part->mnt_path) < 0)
    {
      return false;
    }
  int pfd = open(part->file_path, O_RDONLY);
  if (pfd < 0)
    {
      umount(part->mnt_path);
      return false;
    }

  off_t fsz = lseek(pfd, 0, SEEK_END);
  uint32_t total_len = (fsz > 0) ? (uint32_t)fsz : 0U;
  lseek(pfd, 0, SEEK_SET);

  int ufd = -1;
  if (!msn_lpuart1_handshake_open(&ufd))
    {
      close(pfd);
      umount(part->mnt_path);
      return false;
    }

  usleep(50000);
  if (WL55_LPUART1_ISR & 0x0FUL) WL55_LPUART1_ICR = 0x0FUL;
  tcflush(ufd, TCIOFLUSH);
  write(ufd, cmd13, CMD_PAYLOAD_LEN);
  uint8_t hdr[4] =
  {
    (uint8_t)(total_len >> 24),
    (uint8_t)(total_len >> 16),
    (uint8_t)(total_len >> 8),
    (uint8_t)(total_len & 0xFFU)
  };
  write(ufd, hdr, 4);

  /* Wait for MSN_BUS to mount/open SPI3 backup partition ('R') */
  uint8_t rdy = 0;
  bool ok = lpuart1_read_exact(ufd, &rdy, 1, 5000) && (rdy == 'R');

  uint8_t frame[5U + 128U + 2U];
  uint32_t rem = total_len;
  uint32_t copied = 0U;
  uint16_t idx = 0U;
  while (ok && rem > 0U)
    {
      size_t want = (rem > 128U) ? 128U : (size_t)rem;
      ssize_t rd = read(pfd, &frame[5], want);
      if (rd <= 0)
        {
          ok = false;
          break;
        }
      frame[0] = 0xA5U;
      frame[1] = 0x5AU;
      frame[2] = (uint8_t)(idx >> 8);
      frame[3] = (uint8_t)(idx & 0xFFU);
      frame[4] = (uint8_t)rd;
      uint16_t crc = fm2_crc16(&frame[2], 3U + (size_t)rd);
      frame[5U + (size_t)rd] = (uint8_t)(crc >> 8);
      frame[6U + (size_t)rd] = (uint8_t)(crc & 0xFFU);

      bool chunk_ok = false;
      for (int tries = 0; tries < 5; tries++)
        {
          if (WL55_LPUART1_ISR & 0x0FUL) WL55_LPUART1_ICR = 0x0FUL;
          tcflush(ufd, TCIFLUSH);
          write(ufd, frame, 7U + (size_t)rd);

          uint8_t rsp = 0;
          if (lpuart1_read_exact(ufd, &rsp, 1, 3000) && rsp == 'K')
            {
              chunk_ok = true;
              break;
            }
        }
      if (!chunk_ok)
        {
          ok = false;
          break;
        }
      rem -= (uint32_t)rd;
      copied += (uint32_t)rd;
      idx++;
    }

  if (ok)
    {
      uint8_t ack = 0;
      ok = lpuart1_read_exact(ufd, &ack, 1, 5000) && (ack == 0xAAU);
    }
  printf("[OBC_MAIN] [FM2 COPY] %s (%lu/%lu B) -> ADCS/MSN (%s)\n",
         part->name, (unsigned long)copied, (unsigned long)total_len, ok ? "OK" : "FAIL");

  close(ufd);
  obc_msn_power(false);
  close(pfd);
  umount(part->mnt_path);
  return ok;
}

static uint16_t fm2_crc16(const uint8_t *buf, size_t len)
{
  uint16_t crc = 0xFFFFU;
  for (size_t i = 0; i < len; i++)
    {
      crc ^= (uint16_t)((uint16_t)buf[i] << 8);
      for (int b = 0; b < 8; b++)
        {
          crc = (crc & 0x8000U) ? (uint16_t)((crc << 1) ^ 0x1021U) : (uint16_t)(crc << 1);
        }
    }
  return crc;
}

static bool flash_data_has_space(void)
{
  volatile struct shared_flash_data_s *r = SHARED_FLASH_DATA;
  if (r->magic != FLASH_DATA_MAGIC)
    {
      return false;
    }
  uint32_t next = (r->write_index + 1U) % FLASH_DATA_DEPTH;
  return (next != (r->read_index % FLASH_DATA_DEPTH));
}

static uint32_t resolve_fm2_partition_base(uint8_t dcode, uint8_t subcode)
{
  if (dcode == 0xD3U)
    {
      switch (subcode)
        {
          case 0xF0U: return FLASH_PART_SEEK_ADDR;
          case 0xF1U: return FLASH_PART_FLAGS_ADDR;
          case 0xF3U: return FLASH_PART_HK1_ADDR;
          case 0xF4U: return FLASH_PART_RSV_ADDR;
          case 0xFAU: return FLASH_PART_HK2_ADDR;
          default:    return 0U;
        }
    }
  if (dcode == 0xD4U)
    {
      switch (subcode)
        {
          case 0xF1U: return FLASH_PART_CAM_LOG_ADDR;
          case 0xF5U: return FLASH_PART_CAM_RGB_ADDR;
          case 0xF6U: return FLASH_PART_CAM_NIR_ADDR;
          case 0xF7U: return FLASH_PART_EPDM_ADDR;
          case 0xF8U: return FLASH_PART_ADCS_ADDR;
          case 0xFCU: return FLASH_PART_ADCS_MTQ_ADDR;
          default:    return 0U;
        }
    }
  return 0U;
}

static bool download_fm2_from_msn_bus(const uint8_t *cmd13, uint32_t cmd_addr)
{
  if (cmd_addr == 0U && cmd13 != NULL)
    {
      cmd_addr = resolve_fm2_partition_base(cmd13[3], cmd13[4]);
    }
  int ufd = -1;
  if (!msn_lpuart1_handshake_open(&ufd))
    {
      printf("[OBC_MAIN] [FM2 DL] MSN_BUS handshake failed\n");
      return false;
    }

  usleep(50000);
  tcflush(ufd, TCIFLUSH);
  if (WL55_LPUART1_ISR & 0x0FUL) WL55_LPUART1_ICR = 0x0FUL;
  write(ufd, cmd13, CMD_PAYLOAD_LEN);

  uint8_t cnt_hdr[2] = { 0, 0 };
  if (!lpuart1_read_exact(ufd, cnt_hdr, 2, 8000))
    {
      close(ufd);
      obc_msn_power(false);
      return false;
    }

  uint16_t actual_pkts = ((uint16_t)cnt_hdr[0] << 8) | (uint16_t)cnt_hdr[1];
  printf("[OBC_MAIN] [FM2 DL] Receiving %u pkts from ADCS/MSN SPI3 flash...\n",
         (unsigned)actual_pkts);
  if (actual_pkts == 0U)
    {
      close(ufd);
      obc_msn_power(false);
      return false;
    }

  uint16_t sent_pkts = 0U;
  for (uint16_t p = 0; p < actual_pkts; p++)
    {
      /* Wait for SRAM2 ring buffer free space BEFORE requesting next chunk from ADCS */
      int space_wait = 3000; /* up to 15 s */
      while (!flash_data_has_space() && space_wait-- > 0)
        {
          usleep(5000);
        }
      if (!flash_data_has_space())
        {
          printf("[OBC_MAIN] [FM2 DL] Ring buffer full timeout at pkt %u/%u\n",
                 (unsigned)(p + 1), (unsigned)actual_pkts);
          break;
        }

      uint8_t frame[134];
      bool frame_ok = false;
      for (int attempt = 0; attempt < 4; attempt++)
        {
          uint8_t req = (attempt == 0) ? (uint8_t)'N' : (uint8_t)'R';
          tcflush(ufd, TCIFLUSH);
          if (WL55_LPUART1_ISR & 0x0FUL)
            {
              WL55_LPUART1_ICR = 0x0FUL;
            }
          write(ufd, &req, 1);

          if (lpuart1_read_exact(ufd, frame, sizeof(frame), 2000) &&
              frame[0] == 0xA5U && frame[1] == 0x5AU)
            {
              uint16_t rx_idx = ((uint16_t)frame[2] << 8) | (uint16_t)frame[3];
              uint16_t rx_crc = ((uint16_t)frame[132] << 8) | (uint16_t)frame[133];
              uint16_t calc_crc = fm2_crc16(&frame[2], 130);
              if (rx_idx == p && rx_crc == calc_crc)
                {
                  frame_ok = true;
                  break;
                }
            }
          usleep(20000);
        }

      if (!frame_ok)
        {
          printf("[OBC_MAIN] [FM2 DL] Failed/corrupt pkt %u/%u after retries\n",
                 (unsigned)(p + 1), (unsigned)actual_pkts);
          break;
        }

      struct flash_chunk_s chunk;
      memset(&chunk, 0, sizeof(chunk));
      chunk.flash_addr = cmd_addr + (uint32_t)p * FLASH_DATA_LEN;
      chunk.pkt_idx    = p;
      chunk.total_pkts = actual_pkts;
      chunk.data_len   = FLASH_DATA_LEN;
      chunk.status     = 0;
      memcpy(chunk.data, &frame[4], FLASH_DATA_LEN);

      int retries = 3000;
      while (!flash_data_write(&chunk) && retries-- > 0)
        {
          usleep(5000);
        }
      if (retries < 0)
        {
          break;
        }

      ipcc_m4_send(IPCC_CH_FLASH);
      sent_pkts++;
      printf("[OBC_MAIN] [FM2 IPC TX] Chunk %u/%u (128B, addr 0x%08lX) -> IPCC_CH_FLASH signaled\n",
             (unsigned)(p + 1), (unsigned)actual_pkts, (unsigned long)chunk.flash_addr);
    }

  uint8_t done_byte = (uint8_t)'D';
  write(ufd, &done_byte, 1);
  usleep(10000);
  close(ufd);

  if (sent_pkts > 0U)
    {
      /* Turn OFF PC13 (MSN) and PA12 (3.3V) ONLY; keep PA0 (5V PA) ON so M0+
       * finishes transmitting remaining queued chunks cleanly. */
      WL55_GPIOC_BSRR = (1UL << (13 + 16));
      WL55_GPIOA_BSRR = (1UL << (12 + 16));
    }
  else
    {
      obc_msn_power(false);
    }

  return (sent_pkts > 0U);
}

/****************************************************************************
 * Name: find_nth_jpeg_range_in_file
 *
 * Description:
 *   Scans a raw camera partition file (/mnt/cam_rgb/capture_01.raw or
 *   /mnt/cam_nir/capture_02.raw) for the N-th stored JPEG image (1-based)
 *   delimited by 0xFF 0xD8 (SOI) .. 0xFF 0xD9 (EOI), and outputs its byte
 *   range [out_soi, out_eoi) and total number of stored images found.
 ****************************************************************************/

static bool find_nth_jpeg_range_in_file(int fd, off_t file_size,
                                        uint8_t target_img,
                                        uint32_t *out_soi,
                                        uint32_t *out_eoi,
                                        uint8_t *out_total_imgs)
{
  if (fd < 0 || file_size < 4 || target_img == 0)
    {
      return false;
    }

  lseek(fd, 0, SEEK_SET);

  uint8_t buf[256];
  uint8_t prev = 0;
  bool have_prev = false;
  bool in_img = false;
  bool seen_eoi = false;
  uint32_t cur_soi = 0;
  uint32_t cur_eoi = 0;
  uint8_t img_count = 0;
  uint32_t pos = 0;
  bool found = false;

  while (pos < (uint32_t)file_size)
    {
      ssize_t n = read(fd, buf, sizeof(buf));
      if (n <= 0)
        {
          break;
        }

      for (ssize_t i = 0; i < n; i++, pos++)
        {
          uint8_t b = buf[i];
          if (have_prev && prev == 0xFF && b == 0xD8)
            {
              if (!in_img)
                {
                  in_img   = true;
                  seen_eoi = false;
                  cur_soi  = pos - 1U;
                  cur_eoi  = (uint32_t)file_size;
                }
              else if (seen_eoi)
                {
                  img_count++;
                  if (img_count == target_img)
                    {
                      *out_soi = cur_soi;
                      *out_eoi = cur_eoi;
                      found    = true;
                    }
                  cur_soi  = pos - 1U;
                  seen_eoi = false;
                  cur_eoi  = (uint32_t)file_size;
                }
            }
          else if (in_img && have_prev && prev == 0xFF && b == 0xD9)
            {
              seen_eoi = true;
              cur_eoi  = pos + 1U;
            }

          prev      = b;
          have_prev = true;
        }
    }

  if (in_img)
    {
      img_count++;
      if (!found && img_count == target_img)
        {
          *out_soi = cur_soi;
          *out_eoi = cur_eoi;
          found    = true;
        }
    }

  if (out_total_imgs != NULL)
    {
      *out_total_imgs = img_count;
    }

  return found;
}

/****************************************************************************
 * Name: stream_real_camera_image_from_flash
 *
 * Description:
 *   Reads the stored JPEG photo (Real or Dummy) from the Flash CAM RGB or
 *   CAM NIR partition chunk-by-chunk (128 bytes per chunk) starting from
 *   start_addr (or from the N-th stored JPEG image when target_img >= 1),
 *   and sends each chunk to Cortex-M0+ via shared SRAM2.
 ****************************************************************************/

static bool stream_real_camera_image_from_flash(uint32_t start_addr,
                                                uint16_t num_pkts,
                                                uint8_t target_img)
{
  storage_rb_flush();

  bool is_nir = false;
  uint32_t part_base = FLASH_PART_CAM_RGB_ADDR;
  uint32_t rel_addr  = 0;

  /* Partition-based addressing: CAM NIR (0x05800000) or CAM RGB (0x04800000) */
  if (start_addr >= FLASH_PART_CAM_NIR_ADDR &&
      start_addr < (FLASH_PART_CAM_NIR_ADDR + FLASH_PART_CAM_NIR_SIZE))
    {
      is_nir    = true;
      part_base = FLASH_PART_CAM_NIR_ADDR;
      rel_addr  = start_addr - FLASH_PART_CAM_NIR_ADDR;
    }
  else if (start_addr >= FLASH_PART_CAM_RGB_ADDR &&
           start_addr < (FLASH_PART_CAM_RGB_ADDR + FLASH_PART_CAM_RGB_SIZE))
    {
      is_nir    = false;
      part_base = FLASH_PART_CAM_RGB_ADDR;
      rel_addr  = start_addr - FLASH_PART_CAM_RGB_ADDR;
    }
  /* Legacy offset >= 0x80000 selects Photo 2 (NIR) directly */
  else if (start_addr >= 0x80000U && start_addr < FLASH_PART_HK2_ADDR)
    {
      is_nir    = true;
      part_base = FLASH_PART_CAM_NIR_ADDR;
      rel_addr  = start_addr - 0x80000U;
    }
  else if (start_addr < FLASH_PART_CAM_RGB_SIZE)
    {
      is_nir    = false;
      part_base = FLASH_PART_CAM_RGB_ADDR;
      rel_addr  = start_addr;
    }
  else
    {
      printf("[OBC_MAIN] >>> [CAMERA FLASH IPC] REJECTED: address 0x%08lX outside CAM RGB/NIR range <<<\n",
             (unsigned long)start_addr);
      return false;
    }

  const char *cam_dev       = is_nir ? "/dev/cam_nir" : "/dev/cam_rgb";
  const char *cam_mnt       = is_nir ? "/mnt/cam_nir" : "/mnt/cam_rgb";
  const char *selected_path = is_nir ? CAM_FLASH_STORAGE_PATH2 : CAM_FLASH_STORAGE_PATH;

  if (ensure_named_partition_mounted(cam_dev, cam_mnt) < 0)
    {
      printf("[OBC_MAIN] >>> [CAMERA FLASH IPC] Failed to mount %s (errno=%d) <<<\n",
             cam_dev, errno);
      return false;
    }

  int cam_fd = open(selected_path, O_RDONLY);
  off_t file_size = 0;
  bool valid_data = false;
  uint32_t stream_end = 0;

  if (cam_fd >= 0)
    {
      file_size = lseek(cam_fd, 0, SEEK_END);
      if (target_img > 0U && file_size >= 4)
        {
          uint32_t img_soi = 0;
          uint32_t img_eoi = 0;
          uint8_t total_imgs = 0;
          if (find_nth_jpeg_range_in_file(cam_fd, file_size, target_img,
                                          &img_soi, &img_eoi, &total_imgs))
            {
              uint32_t aligned_soi = (img_soi / CAM_CHUNK_SIZE) * CAM_CHUNK_SIZE;
              uint32_t eff_rel     = aligned_soi + rel_addr;
              if (eff_rel < img_eoi)
                {
                  rel_addr   = eff_rel;
                  stream_end = img_eoi;
                  valid_data = true;
                  printf("[OBC_MAIN] [CAM IMG #%u/%u] Found JPEG @ off=%lu..%lu (skip=%lu pkts, img_pkts=%lu)\n",
                         (unsigned)target_img, (unsigned)total_imgs,
                         (unsigned long)aligned_soi, (unsigned long)img_eoi,
                         (unsigned long)(aligned_soi / CAM_CHUNK_SIZE),
                         (unsigned long)((img_eoi - aligned_soi + CAM_CHUNK_SIZE - 1U) / CAM_CHUNK_SIZE));
                }
            }
          else
            {
              printf("[OBC_MAIN] [CAM IMG #%u] Not found in %s (only %u image(s) stored, size=%ld B)\n",
                     (unsigned)target_img, selected_path, (unsigned)total_imgs, (long)file_size);
            }
        }
      else if (file_size >= 4 && (uint32_t)file_size > rel_addr)
        {
          /* Any non-empty file with rel_addr inside [0, file_size) is valid for
           * continuous multi-image storage and mid-image skip-address resumes. */
          valid_data = true;
          stream_end = (uint32_t)file_size;
        }
      lseek(cam_fd, (off_t)rel_addr, SEEK_SET);
    }

  /* Check if photo data in Flash is null / empty / offset out of range */
  if (cam_fd < 0 || file_size < 4 || !valid_data || stream_end <= rel_addr)
    {
      printf("\n[OBC_MAIN] ============================================================\n");
      printf("[OBC_MAIN] >>> [CAMERA FLASH IPC] REJECTED: EMPTY OR OFFSET OUT OF RANGE! <<<\n");
      printf("[OBC_MAIN]     file=%s, cam_fd=%d, size=%ld B, valid_soi=%d, target_img=%u\n",
             selected_path, cam_fd, (long)file_size, (int)valid_data, (unsigned)target_img);
      printf("[OBC_MAIN]     req_addr=0x%08lX, rel_off=%lu B (skip=%lu pkts, max_skip=%lu pkts)\n",
             (unsigned long)(part_base + rel_addr),
             (unsigned long)rel_addr,
             (unsigned long)(rel_addr / CAM_CHUNK_SIZE),
             (unsigned long)(file_size > 0 ? ((uint32_t)(file_size - 1) / CAM_CHUNK_SIZE) : 0U));
      printf("[OBC_MAIN]     Leaving ring buffer empty for M0+ NACK\n");
      printf("[OBC_MAIN] ============================================================\n\n");
      if (cam_fd >= 0)
        {
          close(cam_fd);
        }
      obc_umount_checked(cam_mnt);
      return false;
    }

  uint32_t avail_chunks = (uint32_t)((stream_end - rel_addr + CAM_CHUNK_SIZE - 1U) / CAM_CHUNK_SIZE);
  uint16_t num_chunks = num_pkts;
  if (num_chunks == 0U || (uint32_t)num_chunks > avail_chunks)
    {
      num_chunks = (avail_chunks > 65535U) ? 65535U : (uint16_t)avail_chunks;
    }

  printf("\n[OBC_MAIN] ============================================================\n");
  printf("[OBC_MAIN] >>> [CAMERA FLASH IPC] STREAMING PHOTO FROM %s <<<\n",
         selected_path);
  printf("[OBC_MAIN]     fd=%d (size=%ld B), addr=0x%08lX (off=%lu B, skip=%lu), %u chunks of 128 B -> M0+\n",
         cam_fd, (long)file_size,
         (unsigned long)(part_base + rel_addr),
         (unsigned long)rel_addr,
         (unsigned long)(rel_addr / CAM_CHUNK_SIZE),
         (unsigned)num_chunks);
  printf("[OBC_MAIN] Transport: Shared SRAM2 Ring Buffer + IPCC_CH_FLASH\n");
  printf("[OBC_MAIN] ============================================================\n");

  for (uint16_t p = 0; p < num_chunks; p++)
    {
      struct flash_chunk_s chunk;
      memset(&chunk, 0, sizeof(chunk));
      uint32_t cur_rel = rel_addr + (uint32_t)p * CAM_CHUNK_SIZE;
      if (cur_rel >= stream_end)
        {
          break;
        }

      size_t to_read = CAM_CHUNK_SIZE;
      if (cur_rel + to_read > stream_end)
        {
          to_read = (size_t)(stream_end - cur_rel);
        }

      chunk.flash_addr = part_base + cur_rel;
      chunk.pkt_idx    = p;
      chunk.total_pkts = num_chunks;
      chunk.data_len   = CAM_CHUNK_SIZE;
      chunk.status     = 0;

      ssize_t n = read(cam_fd, chunk.data, to_read);
      if (n <= 0)
        {
          printf("[OBC_MAIN] [CAMERA FLASH IPC] Read returned %zd B (EOF) on chunk %u -> Stopping!\n",
                 n, p + 1);
          break;
        }
      if (n < (ssize_t)CAM_CHUNK_SIZE)
        {
          memset(&chunk.data[n], 0x00, CAM_CHUNK_SIZE - n);
        }

      /* Wait up to 15 seconds for M0+ to read each chunk from ring buffer */
      int retries = 3000;
      while (!flash_data_write(&chunk) && retries-- > 0)
        {
          usleep(5000);
        }

      if (retries <= 0)
        {
          printf("[OBC_MAIN] WARNING: Ring buffer full, M0+ timeout on cam chunk %u/%u\n",
                 p + 1, (unsigned)num_chunks);
          break;
        }

      ipcc_m4_send(IPCC_CH_FLASH);
      printf("[OBC_MAIN] [CAM IPC TX] Chunk %u/%u (128B, addr 0x%08lX, read %zd B) -> IPCC_CH_FLASH signaled\n",
             p + 1, (unsigned)num_chunks, (unsigned long)chunk.flash_addr, n);

      usleep(10000);
    }

  if (cam_fd >= 0)
    {
      close(cam_fd);
    }
  obc_umount_checked(cam_mnt);

  printf("[OBC_MAIN] >>> [CAMERA FLASH IPC] ALL %u CHUNKS STREAMED TO M0+ <<<\n\n",
         (unsigned)num_chunks);
  return true;
}

static bool stream_real_camera_from_flash(uint32_t start_addr, uint16_t num_pkts)
{
  return stream_real_camera_image_from_flash(start_addr, num_pkts, 0U);
}

/****************************************************************************
 * Name: stream_hk_from_flash
 *
 * Description:
 *   Reads stored HK records from Flash (/mnt/hk/telemetry.bin or /dev/hk)
 *   chunk-by-chunk (128 bytes per chunk) starting from start_addr, and sends
 *   each chunk to Cortex-M0+ via shared SRAM2 ring buffer.
 *   If flash is null / empty / uninitialized, rejects the read and returns false.
 ****************************************************************************/

static bool stream_hk_from_flash(uint32_t start_addr, uint16_t num_pkts)
{
  storage_rb_flush();

  const char *hk_dev   = "/dev/hk1";
  const char *hk_mnt   = "/mnt/hk1";
  const char *hk_file  = "/mnt/hk1/telemetry.bin";
  uint32_t    part_base = FLASH_PART_HK1_ADDR;
  uint32_t    rel_addr  = start_addr;

  if (start_addr >= FLASH_PART_HK2_ADDR &&
      start_addr < (FLASH_PART_HK2_ADDR + FLASH_PART_HK2_SIZE))
    {
      hk_dev    = "/dev/hk2";
      hk_mnt    = "/mnt/hk2";
      hk_file   = "/mnt/hk2/imu.bin";
      part_base = FLASH_PART_HK2_ADDR;
      rel_addr  = start_addr - FLASH_PART_HK2_ADDR;
    }

  ensure_named_partition_mounted(hk_dev, hk_mnt);

  int fd = open(hk_file, O_RDONLY);
  off_t file_size = 0;
  if (fd >= 0)
    {
      file_size = lseek(fd, 0, SEEK_END);
    }

  if (fd < 0 || file_size <= 0 || (uint32_t)file_size <= rel_addr)
    {
      printf("\n[OBC_MAIN] ============================================================\n");
      printf("[OBC_MAIN] >>> [HK FLASH IPC] REJECTED: EMPTY OR OFFSET OUT OF RANGE! <<<\n");
      printf("[OBC_MAIN]     file=%s, fd=%d, size=%ld B, req_addr=0x%08lX (off=%lu B, max_skip=%lu)\n",
             hk_file, fd, (long)file_size,
             (unsigned long)(part_base + rel_addr),
             (unsigned long)rel_addr,
             (unsigned long)(file_size > 0 ? ((uint32_t)(file_size - 1) / FLASH_DATA_LEN) : 0U));
      printf("[OBC_MAIN]     Leaving ring buffer empty for M0+ NACK\n");
      printf("[OBC_MAIN] ============================================================\n\n");
      if (fd >= 0)
        {
          close(fd);
        }
      obc_umount_checked(hk_mnt);
      return false;
    }

  uint32_t avail_chunks = (uint32_t)(((uint32_t)file_size - rel_addr + FLASH_DATA_LEN - 1U) / FLASH_DATA_LEN);
  uint16_t actual_pkts = num_pkts;
  if (actual_pkts == 0U || (uint32_t)actual_pkts > avail_chunks)
    {
      actual_pkts = (avail_chunks > 65535U) ? 65535U : (uint16_t)avail_chunks;
    }

  printf("\n[OBC_MAIN] ============================================================\n");
  printf("[OBC_MAIN] >>> [HK FLASH IPC] STREAMING HK TELEMETRY FROM %s <<<\n", hk_file);
  printf("[OBC_MAIN]     fd=%d (size=%ld B, avail=%lu pkts), addr=0x%08lX (off=%lu B, skip=%lu), %u chunks -> M0+\n",
         fd, (long)file_size, (unsigned long)avail_chunks,
         (unsigned long)(part_base + rel_addr),
         (unsigned long)rel_addr,
         (unsigned long)(rel_addr / FLASH_DATA_LEN),
         (unsigned)actual_pkts);
  printf("[OBC_MAIN] Transport: Shared SRAM2 Ring Buffer + IPCC_CH_FLASH\n");
  printf("[OBC_MAIN] ============================================================\n");

  uint16_t chunks_sent = 0;

  for (uint16_t p = 0; p < actual_pkts; p++)
    {
      uint32_t read_offset = rel_addr + (uint32_t)p * FLASH_DATA_LEN;
      if (read_offset >= (uint32_t)file_size)
        {
          break;
        }

      struct flash_chunk_s chunk;
      memset(&chunk, 0, sizeof(chunk));
      chunk.flash_addr = part_base + read_offset;
      chunk.pkt_idx    = p;
      chunk.total_pkts = actual_pkts;
      chunk.data_len   = FLASH_DATA_LEN;
      chunk.status     = 0;

      lseek(fd, (off_t)read_offset, SEEK_SET);
      ssize_t n = read(fd, chunk.data, FLASH_DATA_LEN);
      if (n <= 0)
        {
          break;
        }
      if (n < (ssize_t)FLASH_DATA_LEN)
        {
          memset(&chunk.data[n], 0x00, FLASH_DATA_LEN - n);
        }

      /* Wait up to 15 seconds per chunk for M0+ to drain SRAM2 ring buffer */
      int retries = 3000;
      while (!flash_data_write(&chunk) && retries-- > 0)
        {
          usleep(5000);
        }

      if (retries <= 0)
        {
          printf("[OBC_MAIN] WARNING: Ring buffer full on HK chunk %u/%u\n",
                 p + 1, (unsigned)actual_pkts);
          break;
        }

      chunks_sent++;
      ipcc_m4_send(IPCC_CH_FLASH);
      printf("[OBC_MAIN] [HK IPC TX] Chunk %u/%u (128B, off=%lu, addr=0x%08lX) -> IPCC_CH_FLASH signaled\n",
             p + 1, (unsigned)actual_pkts, (unsigned long)read_offset, (unsigned long)chunk.flash_addr);
      usleep(10000);
    }

  if (fd >= 0)
    {
      close(fd);
    }
  obc_umount_checked(hk_mnt);

  if (chunks_sent == 0)
    {
      printf("[OBC_MAIN] >>> [HK FLASH IPC] REJECTED: 0 VALID CHUNKS READ FROM FLASH <<<\n\n");
      return false;
    }

  printf("[OBC_MAIN] >>> [HK FLASH IPC] %u/%u CHUNKS STREAMED TO M0+ <<<\n\n",
         (unsigned)chunks_sent, (unsigned)actual_pkts);
  return true;
}

/****************************************************************************
 * Name: process_ground_commands
 ****************************************************************************/

static void process_ground_commands(void)
{
  if (ipcc_m4_received(IPCC_CH_FLASH))
    {
      ipcc_m4_clear(IPCC_CH_FLASH);
      if (SHARED_FLASH_REQ->magic == FLASH_REQ_MAGIC)
        {
          uint32_t addr = SHARED_FLASH_REQ->start_addr;
          uint16_t num_pkts = SHARED_FLASH_REQ->num_chunks;
          uint32_t rel = 0;
          const struct flash_part_desc_s *part = flash_part_find_by_addr(addr, &rel);

          printf("[OBC_MAIN] IPCC_CH_FLASH Request: part=%s addr=0x%08lX (rel=0x%08lX) pkts=%u\n",
                 part ? part->name : "UNKNOWN",
                 (unsigned long)addr, (unsigned long)rel, (unsigned)num_pkts);

          if (part != NULL && (part->base_addr == FLASH_PART_CAM_RGB_ADDR ||
                               part->base_addr == FLASH_PART_CAM_NIR_ADDR))
            {
              stream_real_camera_from_flash(addr, num_pkts);
              return;
            }
          else if (part != NULL && (part->base_addr == FLASH_PART_HK1_ADDR ||
                                    part->base_addr == FLASH_PART_HK2_ADDR))
            {
              if (addr == 0x00080000U)
                {
                  stream_real_camera_from_flash(addr, num_pkts);
                }
              else
                {
                  stream_hk_from_flash(addr, num_pkts);
                }
              return;
            }
          else if (part != NULL)
            {
              stream_raw_partition_from_flash(part, rel, num_pkts);
              ipcc_m4_send(IPCC_CH_COMMAND);
              return;
            }
        }
    }

  if (!ipcc_m4_received(IPCC_CH_COMMAND) &&
      rb_rx_empty())
    {
      return;
    }

  {
    struct rx_command_s rx_cmd;

    if (rb_rx_read(&rx_cmd))
      {
        ipcc_m4_clear(IPCC_CH_COMMAND);

        printf("\n[OBC_MAIN] [GROUND COMMAND RECEIVED]: ");

        bool cmd_all_null = true;
        for (int i = 0; i < CMD_PAYLOAD_LEN; i++)
          {
            printf("%02X ", rx_cmd.cmd[i]);
            if (rx_cmd.cmd[i] != 0x00)
              {
                cmd_all_null = false;
              }
          }

        printf("\n");

        if (cmd_all_null || rx_cmd.cmd[0] != 0x53)
          {
            printf("[OBC_MAIN] REJECTED: Null or invalid telecommand (signature 0x%02X != 0x53)\n",
                   rx_cmd.cmd[0]);
            SHARED_FLASH_REQ->seq = 0;
            ipcc_m4_send(IPCC_CH_COMMAND);
            return;
          }

        /* Any valid ground command proves antenna is deployed and uplink works:
         * auto-set ANT_FLAG=1 (skip for RESET ANTENNA FLAG and ERASE ALL). */
        bool is_ant_reset_cmd = (rx_cmd.cmd[1] == CMD_TYPE_HK &&
                                 rx_cmd.cmd[2] == 0xDEU &&
                                 rx_cmd.cmd[3] == 0xEFU &&
                                 (rx_cmd.cmd[4] == 0xAAU || rx_cmd.cmd[4] == 0xABU));
        bool is_erase_all_cmd = (rx_cmd.cmd[1] == CMD_TYPE_HK &&
                                 ((rx_cmd.cmd[2] == 0x1EU && rx_cmd.cmd[3] == 0xD2U && rx_cmd.cmd[4] == 0xFCU) ||
                                  (rx_cmd.cmd[2] == 0xFFU && rx_cmd.cmd[3] == 0xBEU && rx_cmd.cmd[4] == 0xAAU)));
        if (!is_ant_reset_cmd && !is_erase_all_cmd &&
            ((g_sat_flags.status_flags & SAT_STATUS_ANT_DEPLOYED) == 0UL))
          {
            printf("[OBC_MAIN] [DEPLOY] Valid ground command received -> auto-setting ANT_FLAG=1 (stop 24h retries)\n");
            obc_ant_set_flag_both(true);
          }

        uint32_t cmd_addr = ((uint32_t)rx_cmd.cmd[7]  << 24) |
                            ((uint32_t)rx_cmd.cmd[8]  << 16) |
                            ((uint32_t)rx_cmd.cmd[9]  <<  8) |
                             (uint32_t)rx_cmd.cmd[10];
        uint16_t cmd_pkts = ((uint16_t)rx_cmd.cmd[11] <<  8) |
                             (uint16_t)rx_cmd.cmd[12];
        uint32_t rsv_delay_sec = ((uint32_t)rx_cmd.cmd[9]  << 24) |
                                 ((uint32_t)rx_cmd.cmd[10] << 16) |
                                 ((uint32_t)rx_cmd.cmd[11] <<  8) |
                                  (uint32_t)rx_cmd.cmd[12];

        bool is_ping_cmd = (rx_cmd.cmd[1] == CMD_TYPE_HK &&
                            rx_cmd.cmd[2] == 0x1D &&
                            rx_cmd.cmd[3] == 0xD1 &&
                            rx_cmd.cmd[4] == 0xF5);
        uint32_t cur_pwr_mode = sat_get_power_mode();

        if (cur_pwr_mode == SAT_POWER_MODE_CRITICAL)
          {
            printf("[OBC_MAIN] [CRITICAL MODE <3.48V] Rejecting command (NACK)\n");
            SHARED_FLASH_REQ->seq = 0;
            ipcc_m4_send(IPCC_CH_COMMAND);
            return;
          }
        if (cur_pwr_mode == SAT_POWER_MODE_SAFE && !is_ping_cmd)
          {
            printf("[OBC_MAIN] [SAFE MODE 3.48-3.74V] Only CW/Ping allowed -> NACK\n");
            SHARED_FLASH_REQ->seq = 0;
            ipcc_m4_send(IPCC_CH_COMMAND);
            return;
          }

        if ((g_sat_flags.status_flags & SAT_STATUS_ANT_DEPLOYED) == 0UL &&
            !(rx_cmd.cmd[1] == CMD_TYPE_HK && rx_cmd.cmd[2] == 0xDE &&
              rx_cmd.cmd[3] == 0xEF &&
              (rx_cmd.cmd[4] == 0xAA || rx_cmd.cmd[4] == 0xAB)) &&
            !(rx_cmd.cmd[1] == CMD_TYPE_HK && rx_cmd.cmd[2] == 0x1E))
          {
            printf("[OBC_MAIN] [ANT] Valid ground command received -> marking ANT_FLAG=1\n");
            obc_ant_set_flag_both(true);
          }

        bool is_cam_nir_down = (rx_cmd.cmd[1] == CMD_TYPE_HK &&
                                rx_cmd.cmd[2] == 0x1D &&
                                rx_cmd.cmd[3] == 0xD2 &&
                                rx_cmd.cmd[4] == 0xF6);

        bool is_cam_down = ((rx_cmd.cmd[1] == CMD_TYPE_HK && rx_cmd.cmd[2] == 0x1D &&
                             rx_cmd.cmd[3] == 0xD2 && rx_cmd.cmd[4] == 0xF5) ||
                            is_cam_nir_down);

        /********************************************************************
         * Real Camera Capture Command (store to flash, NO downlink):
         *   53 04 CC 5E BD ... (or BC / CA)
         ********************************************************************/

        bool is_real_cam_cap = is_camera_mission_cmd(rx_cmd.cmd);

        if (is_real_cam_cap)
          {
            bool is_cam_payload_op = (rx_cmd.cmd[1] == CMD_TYPE_CAMERA &&
                                      (rx_cmd.cmd[2] == 0x1DU || rx_cmd.cmd[2] == 0x1EU));
            if (!is_cam_payload_op && rsv_delay_sec > 0U)
              {
                printf("[OBC] Camera command reserved for +%lu s\n", (unsigned long)rsv_delay_sec);
                bool qok = rsv_enqueue_command(rx_cmd.cmd, rsv_delay_sec);
                SHARED_FLASH_REQ->seq = qok ? 1 : 0;
                ipcc_m4_send(IPCC_CH_COMMAND);
              }
            else
              {
                rsv_execute_mission_cmd(rx_cmd.cmd, true);
              }
          }
        else if (is_cam_down)
          {
            uint32_t cam_addr = is_cam_nir_down
              ? resolve_partition_addr(cmd_addr, FLASH_PART_CAM_NIR_ADDR, FLASH_PART_CAM_NIR_SIZE)
              : resolve_partition_addr(cmd_addr, FLASH_PART_CAM_RGB_ADDR, FLASH_PART_CAM_RGB_SIZE);
            uint32_t rel = 0;
            const struct flash_part_desc_s *part = flash_part_find_by_addr(cam_addr, &rel);
            bool has_data = false;

            uint8_t target_img = (rx_cmd.cmd[5] == 0xCA && rx_cmd.cmd[6] >= 1) ? rx_cmd.cmd[6] : 0U;

            printf("[OBC] Command: CAMERA %s DOWNLINK (part=%s addr=0x%08lX rel=0x%08lX pkts=%u img=%u)\n",
                   is_cam_nir_down ? "NIR" : "RGB",
                   part ? part->name : "UNKNOWN",
                   (unsigned long)cam_addr, (unsigned long)rel, (unsigned)cmd_pkts,
                   (unsigned)target_img);

            if (part != NULL && (part->base_addr == FLASH_PART_CAM_RGB_ADDR ||
                                 part->base_addr == FLASH_PART_CAM_NIR_ADDR))
              {
                has_data = stream_real_camera_image_from_flash(cam_addr, cmd_pkts, target_img);
              }
            else if (part != NULL && (part->base_addr == FLASH_PART_HK1_ADDR ||
                                      part->base_addr == FLASH_PART_HK2_ADDR))
              {
                has_data = stream_hk_from_flash(cam_addr, cmd_pkts);
              }
            else if (part != NULL)
              {
                has_data = stream_raw_partition_from_flash(part, rel, cmd_pkts);
              }

            printf("[OBC] Submitted camera downlink to M0+: %s\n",
                   has_data ? "OK" : "EMPTY");
            ipcc_m4_send(IPCC_CH_COMMAND); /* Notify M0+ command processing complete */
          }

        /********************************************************************
         * Housekeeping / Partition / Flash Download commands:
         *   HK_1 / HK_2   = 53 01 1D D1 F2 / F3 [RSV:2B] [ADDR:4B] [PKTS:2B]
         *   RSV Table     = 53 01 1D D1 F4      [RSV:2B] [ADDR:4B] [PKTS:2B]
         *   Ping / Beacon = 53 01 1D D1 F5      [RSV:2B] [ADDR:4B] [PKTS:2B]
         *   EPDM Download = 53 01 1D D2 F7      [RSV:2B] [ADDR:4B] [PKTS:2B]
         *   ADCS Download = 53 01 1D D2 F8      [RSV:2B] [ADDR:4B] [PKTS:2B]
         *   Flash Read    = 53 01 1D D1 F8      [RSV:2B] [ADDR:4B] [PKTS:2B]
         ********************************************************************/

        else if (rx_cmd.cmd[1] == CMD_TYPE_HK && rx_cmd.cmd[2] == 0x1D &&
                 (rx_cmd.cmd[3] == 0xD1 || rx_cmd.cmd[3] == 0xD2) &&
                 (rx_cmd.cmd[4] == 0xF2 || rx_cmd.cmd[4] == 0xF3))
          {
            uint16_t num_pkts = (cmd_pkts == 0) ? 1 : cmd_pkts;
            bool is_hk2_cmd = (rx_cmd.cmd[4] == 0xF3 || rx_cmd.cmd[3] == 0xD2);

            /* Live HK (count 0/1 at addr 0 for D1 F2): refresh beacon only */
            if (!is_hk2_cmd && num_pkts <= 1 && cmd_addr == 0)
              {
                printf("[OBC_MAIN] Detected LIVE HK (1D D1 F2, pkts=%u) -> beacon telem only\n",
                       (unsigned)num_pkts);
                pthread_mutex_lock(&g_beacon_mutex);
                ipcc_m4_send(IPCC_CH_BEACON);
                pthread_mutex_unlock(&g_beacon_mutex);
                ipcc_m4_send(IPCC_CH_COMMAND);
              }
            else
              {
                uint32_t addr = is_hk2_cmd
                  ? resolve_partition_addr(cmd_addr, FLASH_PART_HK2_ADDR, FLASH_PART_HK2_SIZE)
                  : resolve_partition_addr(cmd_addr, FLASH_PART_HK1_ADDR, FLASH_PART_HK1_SIZE);
                uint32_t rel = 0;
                const struct flash_part_desc_s *part = flash_part_find_by_addr(addr, &rel);

                printf("[OBC_MAIN] Detected HK DOWNLOAD (1D %02X %02X): part=%s addr=0x%08lX pkts=%u\n",
                       rx_cmd.cmd[3], rx_cmd.cmd[4], part ? part->name : "UNKNOWN",
                       (unsigned long)addr, (unsigned)num_pkts);
                if (!is_hk2_cmd)
                  {
                    pthread_mutex_lock(&g_beacon_mutex);
                    ipcc_m4_send(IPCC_CH_BEACON);
                    pthread_mutex_unlock(&g_beacon_mutex);
                  }
                if (part != NULL && (part->base_addr == FLASH_PART_HK1_ADDR ||
                                     part->base_addr == FLASH_PART_HK2_ADDR))
                  {
                    stream_hk_from_flash(addr, num_pkts);
                  }
                else if (part != NULL && (part->base_addr == FLASH_PART_CAM_RGB_ADDR ||
                                          part->base_addr == FLASH_PART_CAM_NIR_ADDR))
                  {
                    stream_real_camera_from_flash(addr, num_pkts);
                  }
                else if (part != NULL)
                  {
                    stream_raw_partition_from_flash(part, rel, num_pkts);
                  }
                ipcc_m4_send(IPCC_CH_COMMAND);
              }
          }
        else if (rx_cmd.cmd[1] == CMD_TYPE_HK && rx_cmd.cmd[2] == 0x1D &&
                 ((rx_cmd.cmd[3] == 0xD1 && (rx_cmd.cmd[4] == 0xF4 || rx_cmd.cmd[4] == 0xF8)) ||
                  (rx_cmd.cmd[3] == 0xD2 && (rx_cmd.cmd[4] == 0xF1 || rx_cmd.cmd[4] == 0xF7 ||
                                             rx_cmd.cmd[4] == 0xF8 || rx_cmd.cmd[4] == 0xFC))))
          {
            uint32_t addr = cmd_addr;
            if (rx_cmd.cmd[3] == 0xD1 && rx_cmd.cmd[4] == 0xF4)
              {
                addr = resolve_partition_addr(cmd_addr, FLASH_PART_RSV_ADDR, FLASH_PART_RSV_SIZE);
              }
            else if (rx_cmd.cmd[3] == 0xD2 && rx_cmd.cmd[4] == 0xF1)
              {
                addr = resolve_partition_addr(cmd_addr, FLASH_PART_CAM_LOG_ADDR, FLASH_PART_CAM_LOG_SIZE);
              }
            else if (rx_cmd.cmd[3] == 0xD2 && rx_cmd.cmd[4] == 0xF7)
              {
                addr = resolve_partition_addr(cmd_addr, FLASH_PART_EPDM_ADDR, FLASH_PART_EPDM_SIZE);
              }
            else if (rx_cmd.cmd[3] == 0xD2 && rx_cmd.cmd[4] == 0xF8)
              {
                addr = resolve_partition_addr(cmd_addr, FLASH_PART_ADCS_ADDR, FLASH_PART_ADCS_SIZE);
              }
            else if (rx_cmd.cmd[3] == 0xD2 && rx_cmd.cmd[4] == 0xFC)
              {
                addr = resolve_partition_addr(cmd_addr, FLASH_PART_ADCS_MTQ_ADDR, FLASH_PART_ADCS_MTQ_SIZE);
              }

            uint32_t rel = 0;
            const struct flash_part_desc_s *part = flash_part_find_by_addr(addr, &rel);
            uint16_t num_pkts = cmd_pkts; /* 0 = download ALL stored packets (Data 1 + Data 2 + ... + Data N) */
            printf("[OBC_MAIN] Partition Read (%02X %02X): part=%s addr=0x%08lX rel=0x%08lX pkts=%u%s\n",
                   rx_cmd.cmd[3], rx_cmd.cmd[4],
                   part ? part->name : "UNKNOWN",
                   (unsigned long)addr, (unsigned long)rel, (unsigned)num_pkts,
                   (num_pkts == 0) ? " (ALL)" : "");

            if (part != NULL && (part->base_addr == FLASH_PART_HK1_ADDR ||
                                 part->base_addr == FLASH_PART_HK2_ADDR))
              {
                stream_hk_from_flash(addr, num_pkts);
              }
            else if (part != NULL && (part->base_addr == FLASH_PART_CAM_RGB_ADDR ||
                                      part->base_addr == FLASH_PART_CAM_NIR_ADDR))
              {
                uint8_t target_img = (rx_cmd.cmd[5] == 0xCA && rx_cmd.cmd[6] >= 1) ? rx_cmd.cmd[6] : 0U;
                stream_real_camera_image_from_flash(addr, num_pkts, target_img);
              }
            else if (part != NULL)
              {
                stream_raw_partition_from_flash(part, rel, num_pkts);
              }
            ipcc_m4_send(IPCC_CH_COMMAND);
          }
        else if (rx_cmd.cmd[1] == CMD_TYPE_HK &&
                 rx_cmd.cmd[2] == 0xDE &&
                 rx_cmd.cmd[3] == 0xEF &&
                 (rx_cmd.cmd[4] == 0xAA || rx_cmd.cmd[4] == 0xAB || rx_cmd.cmd[4] == 0xAC))
          {
            uint32_t up = ant_uptime_sec();
            if (rx_cmd.cmd[4] == 0xAA)
              {
                printf("\n[T+%02lu:%02lu] [CMD] ANTENNA DEPLOYMENT + FACTORY RESET (53 01 DE EF AA)\n",
                       (unsigned long)(up / 60UL), (unsigned long)(up % 60UL));
                printf("  Action : Erase ALL FM-1 External Flash + WL55 P99 Internal Flash + Reset all flags -> ACK -> Reboot -> Fresh 30:00 hold + 3x8s burn\n");
                fflush(stdout);
                /* 1. Format all 13 External Flash (FM-1) partitions */
                erase_all_flash_partitions(0xAA);
                /* 2. Re-format Imp_Flags so Micron flags partition is completely empty */
                forceformat_partition_with_retry(IMP_FLAGS_DEV, IMP_FLAGS_MNT);
                /* 3. Clear all flags/counters in RAM (boot, resets, lifetime_days, deploy_count, ANT_FLAG) */
                memset(&g_sat_flags, 0, sizeof(g_sat_flags));
                obc_ant_push_beacon2_flag();
                /* 4. Send ACK to M0+ and wait ~1.8 s for M0+ to finish transmitting ACK */
                SHARED_FLASH_REQ->seq = 1;
                ipcc_m4_send(IPCC_CH_COMMAND);
                fflush(stdout);
                for (int w = 0; w < 18; w++)
                  {
                    usleep(100000);
                  }
                /* 5. Erase Internal Flash Page 99 (WL55 P99) so boot starts 100% brand-new */
                bool p99_ok = sat_flags_erase_internal_page();
                up = ant_uptime_sec();
                printf("[T+%02lu:%02lu] [CMD] Internal Flash WL55 P99 erase=%s | Rebooting M4 & M0+ now into fresh Attempt 1/3 (30:00 hold)...\n",
                       (unsigned long)(up / 60UL), (unsigned long)(up % 60UL),
                       p99_ok ? "OK" : "FAIL");
                fflush(stdout);
                up_systemreset();
              }
            else if (rx_cmd.cmd[4] == 0xAB)
              {
                printf("\n[T+%02lu:%02lu] [CMD] RESET ANTENNA FLAG (53 01 DE EF AB) -> Both Flashes = 0\n",
                       (unsigned long)(up / 60UL), (unsigned long)(up % 60UL));
                obc_ant_set_flag_both(false);
              }
            else
              {
                printf("\n[T+%02lu:%02lu] [CMD] SET ANTENNA FLAG (53 01 DE EF AC) -> Both Flashes = 1\n",
                       (unsigned long)(up / 60UL), (unsigned long)(up % 60UL));
                obc_ant_set_flag_both(true);
              }
            SHARED_FLASH_REQ->seq = 1;
            ipcc_m4_send(IPCC_CH_COMMAND);
          }
        else if (rx_cmd.cmd[1] == CMD_TYPE_HK &&
                 rx_cmd.cmd[2] == 0xDF &&
                 rx_cmd.cmd[3] == 0xFE &&
                 rx_cmd.cmd[4] == 0x52)
          {
            uint32_t up = ant_uptime_sec();
            printf("\n[T+%02lu:%02lu] [CMD] SATELLITE RESET (53 01 DF FE 52)\n",
                   (unsigned long)(up / 60UL), (unsigned long)(up % 60UL));
            storage_rb_flush();
            SHARED_FLASH_REQ->seq = 1;
            ipcc_m4_send(IPCC_CH_COMMAND);
            fflush(stdout);
            for (int w = 0; w < 18; w++)
              {
                usleep(100000);
              }
            up = ant_uptime_sec();
            printf("[T+%02lu:%02lu] [CMD] Rebooting M4 & M0+ now...\n",
                   (unsigned long)(up / 60UL), (unsigned long)(up % 60UL));
            fflush(stdout);
            wl55_bkp_domain_enable();
            WL55_TAMP_BKP5R = 0x434D4452UL; /* "CMDR": do not count as WDT reset */
            up_systemreset();
          }
        else if (rx_cmd.cmd[1] == CMD_TYPE_HK &&
                 (rx_cmd.cmd[2] == 0x1C || rx_cmd.cmd[2] == 0xC9) &&
                 rx_cmd.cmd[3] == 0xD3)
          {
            bool cp_ok = copy_fm1_to_fm2_msn_bus(rx_cmd.cmd);
            SHARED_FLASH_REQ->seq = cp_ok ? 1 : 0;
            ipcc_m4_send(IPCC_CH_COMMAND);
          }
        else if (rx_cmd.cmd[1] == CMD_TYPE_HK &&
                 rx_cmd.cmd[2] == 0x1D &&
                 (rx_cmd.cmd[3] == 0xD3 || rx_cmd.cmd[3] == 0xD4))
          {
            bool fm2_ok = download_fm2_from_msn_bus(rx_cmd.cmd, cmd_addr);
            SHARED_FLASH_REQ->seq = fm2_ok ? 1 : 0;
            ipcc_m4_send(IPCC_CH_COMMAND);
          }
        else if (rx_cmd.cmd[1] == CMD_TYPE_HK &&
                 rx_cmd.cmd[2] == 0x1E)
          {
            bool erase_ok = false;
            storage_set_hold_mount(false);
            storage_rb_flush();
            if (rx_cmd.cmd[3] == 0xD2 && rx_cmd.cmd[4] == 0xFC)
              {
                erase_all_flash_partitions(0xAA);
                erase_ok = true;
              }
            else if (rx_cmd.cmd[3] == 0xD1 || rx_cmd.cmd[3] == 0xD2)
              {
                const struct flash_part_desc_s *epart =
                  find_fm1_erase_partition(rx_cmd.cmd[3], rx_cmd.cmd[4]);
                erase_ok = erase_single_flash_partition(epart);
              }
            else if (rx_cmd.cmd[3] == 0xD3 || rx_cmd.cmd[3] == 0xD4)
              {
                erase_ok = forward_fm2_erase_to_msn_bus(rx_cmd.cmd);
              }
            storage_rb_flush();
            SHARED_FLASH_REQ->seq = erase_ok ? 1 : 0;
            ipcc_m4_send(IPCC_CH_COMMAND);
          }
        else if (rx_cmd.cmd[1] == CMD_TYPE_HK &&
                 rx_cmd.cmd[2] == 0xFF &&
                 (rx_cmd.cmd[3] == 0xDE || rx_cmd.cmd[3] == 0xED) &&
                 rx_cmd.cmd[4] == 0xCF)
          {
            bool ks_en = (rx_cmd.cmd[3] == 0xDE);
            bool ks_ok = obc_kill_switch_control(ks_en);
            SHARED_FLASH_REQ->seq = ks_ok ? 1 : 0;
            ipcc_m4_send(IPCC_CH_COMMAND);
          }
        else if (rx_cmd.cmd[1] == CMD_TYPE_HK &&
                 rx_cmd.cmd[2] == 0xFF &&
                 rx_cmd.cmd[3] == 0xBE &&
                 (rx_cmd.cmd[4] == 0xCC || rx_cmd.cmd[4] == 0xDD ||
                  rx_cmd.cmd[4] == 0xAA || rx_cmd.cmd[4] == 0xBB))
          {
            if (rx_cmd.cmd[4] == 0xBB)
              {
                bool fm2_erase_ok = forward_fm2_erase_to_msn_bus(rx_cmd.cmd);
                SHARED_FLASH_REQ->seq = fm2_erase_ok ? 1 : 0;
              }
            else
              {
                erase_all_flash_partitions(rx_cmd.cmd[4]);
                SHARED_FLASH_REQ->seq = 1;
              }
            ipcc_m4_send(IPCC_CH_COMMAND);
          }
        else if (rx_cmd.cmd[1] == CMD_TYPE_HK &&
                 rx_cmd.cmd[2] == 0x1D &&
                 (rx_cmd.cmd[4] == 0xF5))
          {
            printf("[OBC_MAIN] Detected Verified HK Ping Command (1D D1/D2 F5)\n");
            pthread_mutex_lock(&g_beacon_mutex);
            ipcc_m4_send(IPCC_CH_BEACON);
            pthread_mutex_unlock(&g_beacon_mutex);
            ipcc_m4_send(IPCC_CH_COMMAND); /* Signal M0+ task complete */
          }
        else if (rx_cmd.cmd[1] == 0x02U &&
                 rx_cmd.cmd[2] == 0xD1U &&
                 rx_cmd.cmd[3] == 0x61U)
          {
            bool dpm_ok = false;
            if (SHARED_DPM_MSG->magic == DPM_MSG_MAGIC &&
                SHARED_DPM_MSG->len > 0U &&
                SHARED_DPM_MSG->len <= DPM_MSG_MAX_LEN)
              {
                uint8_t dpm_buf[DPM_MSG_MAX_LEN + 1U];
                char dpm_txt[DPM_MSG_MAX_LEN + 1U];
                uint16_t dlen = SHARED_DPM_MSG->len;
                for (uint16_t di = 0; di < dlen; di++)
                  {
                    uint8_t ch = SHARED_DPM_MSG->data[di];
                    dpm_buf[di] = ch;
                    dpm_txt[di] = (ch >= 0x20U && ch <= 0x7EU) ? (char)ch : '.';
                  }
                dpm_txt[dlen] = '\0';
                if (storage_rb_push(STORAGE_PART_DPM,
                                    STORAGE_FLAG_APPEND | STORAGE_FLAG_FINAL,
                                    dpm_buf, dlen) == 0)
                  {
                    storage_rb_flush();
                    dpm_ok = true;
                  }
                printf("[OBC_MAIN] [DIGIPEATER] RX (%u B): \"%s\" -> Stored in /dev/dpm (%s)\n",
                       (unsigned)dlen, dpm_txt, dpm_ok ? "OK" : "FAIL");
              }
            SHARED_FLASH_REQ->seq = dpm_ok ? 1 : 0;
            ipcc_m4_send(IPCC_CH_COMMAND);
          }
        else if ((rx_cmd.cmd[1] == CMD_TYPE_EPDM || rx_cmd.cmd[1] == 0x07U || rx_cmd.cmd[1] == 0x08U) &&
                 ((rx_cmd.cmd[2] == 0xCC && rx_cmd.cmd[3] == 0x5E && rx_cmd.cmd[4] == 0xBD) ||
                  (rx_cmd.cmd[2] == 0xEC && rx_cmd.cmd[3] == 0xCF && rx_cmd.cmd[4] == 0xCF)))
          {
            if (rsv_delay_sec > 0U)
              {
                printf("[OBC_MAIN] EPDM command reserved for +%lu s\n", (unsigned long)rsv_delay_sec);
                bool qok = rsv_enqueue_command(rx_cmd.cmd, rsv_delay_sec);
                SHARED_FLASH_REQ->seq = qok ? 1 : 0;
                ipcc_m4_send(IPCC_CH_COMMAND);
              }
            else
              {
                rsv_execute_mission_cmd(rx_cmd.cmd, true);
              }
          }
        else if ((rx_cmd.cmd[1] == CMD_TYPE_ADCS || rx_cmd.cmd[1] == 0x06U) &&
                 ((rx_cmd.cmd[2] == 0xCC && rx_cmd.cmd[3] == 0x5E && rx_cmd.cmd[4] == 0xBD) ||
                  (rx_cmd.cmd[2] == 0xA0 && rx_cmd.cmd[3] == 0x53 && rx_cmd.cmd[4] == 0xCF)))
          {
            if (rsv_delay_sec > 0U)
              {
                printf("[OBC_MAIN] ADCS command reserved for +%lu s\n", (unsigned long)rsv_delay_sec);
                bool qok = rsv_enqueue_command(rx_cmd.cmd, rsv_delay_sec);
                SHARED_FLASH_REQ->seq = qok ? 1 : 0;
                ipcc_m4_send(IPCC_CH_COMMAND);
              }
            else
              {
                rsv_execute_mission_cmd(rx_cmd.cmd, true);
              }
          }

        /********************************************************************
         * Unknown / non-matching command -> REJECT
         ********************************************************************/

        else
          {
            printf("[OBC_MAIN] REJECTED: Unrecognized telecommand (Opcode bytes: %02X %02X %02X %02X)\n",
                   rx_cmd.cmd[1], rx_cmd.cmd[2], rx_cmd.cmd[3], rx_cmd.cmd[4]);
            SHARED_FLASH_REQ->seq = 0;
            ipcc_m4_send(IPCC_CH_COMMAND); /* Signal M0+ task complete */
          }
      }
  }
}

/****************************************************************************
 * Name: display_adc1_telemetry
 ****************************************************************************/

static void display_adc1_telemetry(
                         uint16_t raw_data[ADS7953_CHANNELS])
{
  int ch;

  printf("\n");
  printf("================================ ADC 1: VOLTAGE & TEMPERATURE "
         "===============================\n");

  printf("  CH  | Signal Name       | Type        | Raw   | Pin Volt | "
         "Physical Value   | Status        \n");

  printf("------+-------------------+-------------+-------+----------+"
         "------------------+---------------\n");

  for (ch = 0;
       ch < ADS7953_CHANNELS;
       ch++)
    {
      const struct adc_channel_cfg_s *cfg =
        &g_adc1_cfg[ch];

      float v_pin;
      float phys_val;

      enum sensor_status_e status;

      const char *type_str;
      const char *status_str;

      if (cfg->is_nc)
        {
          printf("  %02d  | %-17s | NC (Unused) |  ---  |   ----   | "
                 "       ---       | [ NC (Unused) ]\n",
                 ch,
                 cfg->name);

          continue;
        }

      phys_val =
        convert_channel(raw_data[ch],
                        cfg,
                        &v_pin,
                        &status);

      type_str =
        (cfg->type == CHANNEL_TYPE_TEMP ||
         cfg->type == CHANNEL_TYPE_TEMP_LMT84) ?
        "Temperature" :
        "Voltage";

      switch (status)
        {
          case STATUS_ACTIVE_OK:
            status_str = "ACTIVE (OK)";
            break;

          case STATUS_DISCONNECTED:
            status_str = "[ DISCONNECTED ]";
            break;

          case STATUS_NO_DATA_DARK:
            status_str = "[ NO DATA/DARK ]";
            break;

          default:
            status_str = "---";
            break;
        }

      if (status == STATUS_DISCONNECTED)
        {
          printf("  %02d  | %-17s | %-11s | %5u | %6.3f V | "
                 "      ---        | %-15s\n",
                 ch,
                 cfg->name,
                 type_str,
                 raw_data[ch],
                 v_pin,
                 status_str);
        }
      else if (status == STATUS_NO_DATA_DARK)
        {
          printf("  %02d  | %-17s | %-11s | %5u | %6.3f V | "
                 "  0.000 %-4s     | %-15s\n",
                 ch,
                 cfg->name,
                 type_str,
                 raw_data[ch],
                 v_pin,
                 cfg->unit,
                 status_str);
        }
      else
        {
          printf("  %02d  | %-17s | %-11s | %5u | %6.3f V | "
                 "%9.3f %-4s   | %-15s\n",
                 ch,
                 cfg->name,
                 type_str,
                 raw_data[ch],
                 v_pin,
                 phys_val,
                 cfg->unit,
                 status_str);
        }
    }

  printf("==============================================================================================\n");
}

/****************************************************************************
 * Name: display_adc2_telemetry
 ****************************************************************************/

static void display_adc2_telemetry(
                         uint16_t raw_data[ADS7953_CHANNELS],
                         const struct iam20380_data_s *gyro,
                         const struct mmc5983ma_data_s *mag,
                         bool gyro_ok,
                         bool mag_ok)
{
  int ch;

  printf("\n");
  printf("=================================== ADC 2: CURRENT SENSORS + IMU "
         "=============================\n");

  printf("  CH  | Signal Name       | Type        | Raw   | Pin Volt | "
         "Current Value    | Status        \n");

  printf("------+-------------------+-------------+-------+----------+"
         "------------------+---------------\n");

  /**************************************************************************
   * Current channels
   **************************************************************************/

  for (ch = 0;
       ch < ADS7953_CHANNELS;
       ch++)
    {
      const struct adc_channel_cfg_s *cfg =
        &g_adc2_cfg[ch];

      float v_pin;
      float phys_val;

      enum sensor_status_e status;

      const char *status_str;

      if (cfg->is_nc)
        {
          continue;
        }

      phys_val =
        convert_channel(raw_data[ch],
                        cfg,
                        &v_pin,
                        &status);

      switch (status)
        {
          case STATUS_ACTIVE_OK:
            status_str = "ACTIVE (OK)";
            break;

          case STATUS_NO_DATA_DARK:
            status_str = "[ DISCONNECTED ]";
            break;

          case STATUS_IDLE_NO_LOAD:
            status_str = "[ IDLE/NO LOAD ]";
            break;

          default:
            status_str = "---";
            break;
        }

      if (status == STATUS_NO_DATA_DARK ||
          status == STATUS_IDLE_NO_LOAD)
        {
          printf("  %02d  | %-17s | Current     | %5u | %6.3f V | "
                 "  0.000 %-4s     | %-15s\n",
                 ch,
                 cfg->name,
                 raw_data[ch],
                 v_pin,
                 cfg->unit,
                 status_str);
        }
      else
        {
          printf("  %02d  | %-17s | Current     | %5u | %6.3f V | "
                 "%9.3f %-4s   | %-15s\n",
                 ch,
                 cfg->name,
                 raw_data[ch],
                 v_pin,
                 phys_val,
                 cfg->unit,
                 status_str);
        }
    }

  printf("------+-------------------+-------------+-------+----------+"
         "------------------+---------------\n");

  /**************************************************************************
   * Gyroscope
   **************************************************************************/

  if (gyro_ok && gyro != NULL)
    {
      float dps_x =
        iam20380_counts_to_dps(gyro->x);

      float dps_y =
        iam20380_counts_to_dps(gyro->y);

      float dps_z =
        iam20380_counts_to_dps(gyro->z);

      float temp_c =
        iam20380_counts_to_degc(gyro->temp);

      printf("  GX  | %-17s | Gyro        | %5d |   ----   | "
             "%9.3f %-4s   | %-15s\n",
             "IAM20380_GYRO",
             gyro->x,
             dps_x,
             "d/s",
             "ACTIVE (OK)");

      printf("  GY  | %-17s | Gyro        | %5d |   ----   | "
             "%9.3f %-4s   | %-15s\n",
             "IAM20380_GYRO",
             gyro->y,
             dps_y,
             "d/s",
             "ACTIVE (OK)");

      printf("  GZ  | %-17s | Gyro        | %5d |   ----   | "
             "%9.3f %-4s   | %-15s\n",
             "IAM20380_GYRO",
             gyro->z,
             dps_z,
             "d/s",
             "ACTIVE (OK)");

      printf("  GT  | %-17s | Gyro Temp   | %5d |   ----   | "
             "%9.3f %-4s   | %-15s\n",
             "IAM20380_GYRO",
             gyro->temp,
             temp_c,
             "C",
             "ACTIVE (OK)");
    }
  else
    {
      printf("  GYR | %-17s | Gyro        |  ---  |   ----   | "
             "      ---       | %-15s\n",
             "IAM20380_GYRO",
             "[ DISCONNECTED ]");
    }

  printf("------+-------------------+-------------+-------+----------+"
         "------------------+---------------\n");

  /**************************************************************************
   * Magnetometer
   **************************************************************************/

  if (mag_ok && mag != NULL)
    {
      float ut_x =
        mmc5983ma_counts_to_ut(mag->x);

      float ut_y =
        mmc5983ma_counts_to_ut(mag->y);

      float ut_z =
        mmc5983ma_counts_to_ut(mag->z);

      float ut_mag =
        sqrtf((ut_x * ut_x) +
              (ut_y * ut_y) +
              (ut_z * ut_z));

      const char *mag_status =
        (ut_mag > 20.0f &&
         ut_mag < 70.0f) ?
        "ACTIVE (OK)" :
        "[ CHECK HIRON ]";

      printf("  MX  | %-17s | Mag         | %5ld |   ----   | "
             "%9.3f %-4s   | %-15s\n",
             "MMC5983MA_MAG",
             (long)mag->x,
             ut_x,
             "uT",
             mag_status);

      printf("  MY  | %-17s | Mag         | %5ld |   ----   | "
             "%9.3f %-4s   | %-15s\n",
             "MMC5983MA_MAG",
             (long)mag->y,
             ut_y,
             "uT",
             mag_status);

      printf("  MZ  | %-17s | Mag         | %5ld |   ----   | "
             "%9.3f %-4s   | %-15s\n",
             "MMC5983MA_MAG",
             (long)mag->z,
             ut_z,
             "uT",
             mag_status);

      printf("  M|B|| %-17s | Mag |B|     |  ---  |   ----   | "
             "%9.3f %-4s   | %-15s\n",
             "MMC5983MA_MAG",
             ut_mag,
             "uT",
             mag_status);
    }
  else
    {
      printf("  MAG | %-17s | Mag         |  ---  |   ----   | "
             "      ---       | %-15s\n",
             "MMC5983MA_MAG",
             "[ DISCONNECTED ]");
    }

  printf("==============================================================================================\n");
}

/****************************************************************************
 * Name: init_gyro
 ****************************************************************************/

static bool init_gyro(FAR struct spi_dev_s *spi,
                      FAR const struct iam20380_config_s *cfg)
{
  uint8_t id = 0;
  int ret;

  ret =
    iam20380_initialize(spi, cfg);

  if (ret == OK)
    {
      iam20380_read_whoami(spi, &id);

      printf("[OBC_MAIN] %s Gyroscope initialized successfully! "
             "(WHO_AM_I=0x%02X)\n",
             iam20380_id_name(id),
             id);

      return true;
    }

  iam20380_read_whoami(spi, &id);

  printf("[OBC_MAIN] WARNING: gyro init failed (ret=%d), "
         "WHO_AM_I=0x%02X "
         "(expected 0xFD IAM-20380HT or 0xB5 IAM-20380)\n",
         ret,
         id);

  if (id == 0x00 ||
      id == 0xff)
    {
      printf("[OBC_MAIN]   -> No response: check CS mapping in board file, "
             "sensor power, MISO/MOSI/SCK wiring\n");
    }
  else
    {
      printf("[OBC_MAIN]   -> Unexpected/unstable ID: NSS is probably not "
             "being driven (case missing in stm32wl5_spi2select()) so MISO "
             "floats, or SPI mode/clock is wrong\n");
    }

  return false;
}

/****************************************************************************
 * Name: init_mag
 ****************************************************************************/

static bool init_mag(FAR struct spi_dev_s *spi,
                     FAR const struct mmc5983ma_config_s *cfg)
{
  uint8_t id = 0;
  int ret;

  ret =
    mmc5983ma_initialize(spi, cfg);

  if (ret == OK)
    {
      printf("[OBC_MAIN] MMC5983MA Magnetometer initialized successfully!\n");

      return true;
    }

  mmc5983ma_read_id(spi, &id);

  printf("[OBC_MAIN] WARNING: MMC5983MA init failed (ret=%d), "
         "PRODUCT_ID=0x%02X (expected 0x30)\n",
         ret,
         id);

  if (id == 0x00 ||
      id == 0xff)
    {
      printf("[OBC_MAIN]   -> No response: check CS mapping in board file, "
             "sensor power, MISO/MOSI/SCK wiring\n");
    }
  else
    {
      printf("[OBC_MAIN]   -> Got a different chip's ID: CS ID probably "
             "selects the wrong device\n");
    }

  return false;
}

/****************************************************************************
 * Name: gyro_probe_cs
 ****************************************************************************/

static bool gyro_probe_cs(FAR struct spi_dev_s *spi,
                          FAR struct iam20380_config_s *cfg)
{
  static const uint32_t cs_list[] =
  {
    SPIDEV_USER(3)
  };

  static const int cs_num[] =
  {
    3
  };

  static const enum spi_mode_e mode_list[] =
  {
    SPIDEV_MODE0,
    SPIDEV_MODE3
  };

  static const uint32_t freq_list[] =
  {
    1000000,
    250000
  };

  struct iam20380_config_s trial;

  int ncs =
    (int)(sizeof(cs_list) /
          sizeof(cs_list[0]));

  int nmode =
    (int)(sizeof(mode_list) /
          sizeof(mode_list[0]));

  int nfreq =
    (int)(sizeof(freq_list) /
          sizeof(freq_list[0]));

  int i;
  int m;
  int f;

  printf("\n");
  printf("[OBC_MAIN] [PROBE] Checking SPI2 NSS4 (PB9) "
         "for InvenSense/IAM Gyroscope...\n");

  for (i = 0; i < ncs; i++)
    {
      bool found = false;
      uint8_t found_id = 0;
      enum spi_mode_e found_mode = SPIDEV_MODE0;
      uint32_t found_freq = 0;

      printf("[OBC_MAIN] [PROBE]   cs=SPIDEV_USER(%d):",
             cs_num[i]);

      for (m = 0; m < nmode; m++)
        {
          for (f = 0; f < nfreq; f++)
            {
              uint8_t id = 0;

              trial = *cfg;

              trial.cs =
                cs_list[i];

              trial.mode =
                mode_list[m];

              trial.frequency =
                1000000;

              trial.reg_frequency =
                freq_list[f];

              if (iam20380_probe(spi,
                                 &trial,
                                 &id) != OK)
                {
                  continue;
                }

              printf(" m%d@%luk=0x%02X",
                     (mode_list[m] == SPIDEV_MODE0) ? 0 : 3,
                     (unsigned long)(freq_list[f] / 1000),
                     id);

              if (!found &&
                  iam20380_id_valid(id))
                {
                  found = true;
                  found_id = id;
                  found_mode = mode_list[m];
                  found_freq = freq_list[f];
                }
            }
        }

      if (found)
        {
          printf("   <-- %s FOUND\n",
                 iam20380_id_name(found_id));

          cfg->cs =
            cs_list[i];

          cfg->mode =
            found_mode;

          cfg->reg_frequency =
            found_freq;

          return true;
        }

      printf("\n");
    }

  printf("[OBC_MAIN] [PROBE] No chip select returned "
         "0xFD (IAM-20380HT) or 0xB5 (IAM-20380).\n");

  printf("[OBC_MAIN]   -> Add a case for the gyro CS devid to "
         "stm32wl5_spi2select() in the board file.\n");

  printf("[OBC_MAIN]   -> Confirm the NSS4 pin is configured as a GPIO "
         "output and idles high.\n");

  printf("[OBC_MAIN]   -> Check gyro VDD/VDDIO, then scope NSS4 and MISO: "
         "NSS4 must pulse low during each transfer.\n\n");

  return false;
}

/****************************************************************************
 * Public Functions
 ****************************************************************************/

/****************************************************************************
 * Name: obc_main_main
 *
 * Description:
 *
 *   Startup:
 *
 *       initialize local telemetry RB
 *              |
 *       initialize IPC
 *              |
 *       initialize SPI2
 *              |
 *       initialize gyro
 *              |
 *       initialize magnetometer
 *              |
 *       create telemetry pthread
 *              |
 *       enter main OBC loop
 *
 *   Main thread:
 *
 *       radio logs
 *       ground commands
 *       other OBC tasks
 *
 *   Telemetry thread:
 *
 *       sleep 90 sec
 *       acquire telemetry
 *       store/send telemetry
 *       sleep 90 sec
 ****************************************************************************/

int obc_main_main(int argc, char *argv[])
{
  (void)argc;
  (void)argv;

  printf("\n");
  printf("=============================================================\n");
  printf("  OBC Main: Dual ADS7953 & IMU Telemetry Producer\n");
  printf("  ADC 1 (/dev/adc0): CH00-CH07 Voltage | CH08-CH15 Temp\n");
  printf("  ADC 2 (/dev/adc1): Current Sensors\n");
  printf("  ADC2 NC: CH00, CH04, CH07\n");
  printf("  IMU SPI2: IAM-20380/HT Gyro NSS4\n");
  printf("  IMU SPI2: MMC5983MA Mag NSS3\n");
  printf("  Magnetometer units: microtesla (uT), packed x10\n");
  printf("  Acquisition cadence: Every %d seconds\n",
         TELEMETRY_INTERVAL_SEC);
  printf("=============================================================\n");

  /* Initialize PA0 (5V DC/DC), PA12 (3.3V DC/DC), and PC13 (MSN Board) as OFF to save power.
   * Also configures Watchdog WDI PB8 (1.6s toggle) and Global Reset PA11 = LOW. */
  obc_power_rails_init_off();
  printf("[OBC_MAIN] [POWER] Rails OFF (PA0/PA12/PC13=LOW) | WDT PB8=TOGGLE(1.6s) | GlobalRst PA11=LOW\n");

  /**************************************************************************
   * 1. Initialize local telemetry ring buffer & satellite lifetime flags
   **************************************************************************/

  printf("[OBC_MAIN] Initializing telemetry & camera ring buffers...\n");

  telemetry_rb_init();
  rb_init();
  ensure_hk_partition_mounted();
  /* Load/reconcile satellite lifetime days & status flags from BOTH
   * Internal WL55 Flash (Page 99) and External Micron Flash (/mnt/imp_flags) */
  sat_lifetime_flags_init();
  obc_log_partition_sizes(true);
  /* Camera & mission partitions are mounted on demand to preserve CPU1 SRAM heap */

  printf("[OBC_MAIN] Telemetry & camera ring buffers + HK flash partitions (/mnt/hk1, /mnt/hk2) initialized\n");

  /**************************************************************************
   * 2. Initialize shared SRAM2 IPC/ring buffers
   **************************************************************************/

  printf("[OBC_MAIN] Initializing M4 <-> M0+ IPC...\n");
  sat_set_downlink_active(false);

  rb_ipc_init();

  printf("[OBC_MAIN] M4 <-> M0+ IPC initialized\n");

  /* Handshake with Cortex-M0+ (CPU2) via IPCC Channel 1 */
  printf("[OBC_MAIN] [IPC] Performing initial handshake with Cortex-M0+ (IPCC CH1)...\n");
  ipcc_m4_clear(IPCC_CH_HANDSHAKE);
  int hs_retries = 100;
  bool hs_ok = false;
  while (hs_retries-- > 0)
    {
      ipcc_m4_send(IPCC_CH_HANDSHAKE);
      usleep(20000); /* 20 ms */
      if (ipcc_m4_received(IPCC_CH_HANDSHAKE))
        {
          ipcc_m4_clear(IPCC_CH_HANDSHAKE);
          hs_ok = true;
          break;
        }
    }
  if (hs_ok)
    {
      printf("[OBC_MAIN] [IPC] Handshake SUCCESSFUL! Cortex-M0+ is ALIVE and SYNCED.\n");
    }
  else
    {
      printf("[OBC_MAIN] [IPC] Cortex-M0+ handshake check completed.\n");
    }

  /**************************************************************************
   * 3. Initialize SPI2
   **************************************************************************/

  printf("[OBC_MAIN] Initializing SPI2...\n");

  g_spi2 =
    stm32wl5_spibus_initialize(2);

  if (g_spi2 == NULL)
    {
      printf("[OBC_MAIN] WARNING: Failed to initialize SPI2 bus for IMU -> continuing without IMU!\n");
      g_gyro_initialized = false;
      g_mag_initialized  = false;
    }
  else
    {
      printf("[OBC_MAIN] SPI2 initialized successfully\n");

      /**********************************************************************
       * 4. Configure gyro
       **********************************************************************/

      g_gyro_cfg =
        (struct iam20380_config_s)
        {
          .frequency     = GYRO_SPI_FREQ,
          .mode          = SPIDEV_MODE0,
          .bits          = 8,
          .cs            = GYRO_CS_DEVID,
          .reg_frequency = 1000000,
        };

      /**********************************************************************
       * 5. Configure magnetometer
       **********************************************************************/

      g_mag_cfg =
        (struct mmc5983ma_config_s)
        {
          .frequency = MAG_SPI_FREQ,
          .mode      = SPIDEV_MODE0,
          .bits      = 8,
          .cs        = MAG_CS_DEVID,
        };

      /**********************************************************************
       * 6. Probe gyro CS
       **********************************************************************/

      printf("[OBC_MAIN] Probing gyro chip select...\n");

      gyro_probe_cs(g_spi2,
                    &g_gyro_cfg);

      /**********************************************************************
       * 7. Initialize gyro ONCE at startup
       **********************************************************************/

      printf("[OBC_MAIN] Initializing gyroscope...\n");

      g_gyro_initialized =
        init_gyro(g_spi2,
                  &g_gyro_cfg);

      if (g_gyro_initialized)
        {
          printf("[OBC_MAIN] Gyroscope initialization successful\n");
        }
      else
        {
          printf("[OBC_MAIN] WARNING: Gyroscope initialization failed\n");
          printf("[OBC_MAIN] Telemetry thread will retry later\n");
        }

      /**********************************************************************
       * 8. Initialize magnetometer ONCE at startup
       **********************************************************************/

      printf("[OBC_MAIN] Initializing magnetometer...\n");

      g_mag_initialized =
        init_mag(g_spi2,
                 &g_mag_cfg);

      if (g_mag_initialized)
        {
          printf("[OBC_MAIN] Magnetometer initialization successful\n");
        }
      else
        {
          printf("[OBC_MAIN] WARNING: Magnetometer initialization failed\n");
          printf("[OBC_MAIN] Telemetry thread will retry later\n");
        }
    }

  /**************************************************************************
   * 9. Create telemetry pthread
   **************************************************************************/

  /*
   * NOTE: A separate telemetry pthread needs an extra 2 KB stack + TCB from
   * the 32 KB SRAM1 heap and failed with ENOMEM (12), which made obc_main
   * exit -> M4 stopped servicing M0+ (dummy camera chunks came out empty).
   * Telemetry is now scheduled from this main loop instead (no extra stack).
   */

  {
    struct mallinfo mem = mallinfo();
    printf("[OBC_MAIN] Heap status: free=%d B, largest_block=%d B\n",
           mem.fordblks, mem.mxordblk);
  }

  printf("[OBC_MAIN] Telemetry scheduled in main loop (every %d s, no extra thread)\n",
         TELEMETRY_INTERVAL_SEC);

  struct timespec last_telem_ts;
  struct timespec global_reset_ts;
  bool first_telem = true;
  memset(&last_telem_ts, 0, sizeof(last_telem_ts));
  clock_gettime(CLOCK_MONOTONIC, &global_reset_ts);
  sat_global_reset_bkp_init();

  /**************************************************************************
   * 10. Main OBC loop
   *
   * IMPORTANT:
   *
   * There is NO 90-second sleep here.
   *
   * The telemetry pthread handles the 90-second acquisition interval.
   *
   * The main thread continuously handles:
   *
   *   - M0+ radio logs
   *   - ground commands
   *   - other OBC activities
   **************************************************************************/

  printf("[OBC_MAIN] Entering continuous main OBC loop...\n");

  while (1)
    {
      struct radio_log_msg_s rlog;

      /**********************************************************************
       * Drain all available radio logs
       **********************************************************************/

      while (radio_log_read(&rlog))
        {
          printf("%s\n",
                 rlog.text);
        }

      /**********************************************************************
       * Process ground commands
       **********************************************************************/

      process_ground_commands();

      /**********************************************************************
       * Periodic telemetry (paused while M0+ downlinks or camera captures)
       **********************************************************************/

      if (!sat_is_downlink_active() && !g_camera_capture_active)
        {
          rsv_process_pending();

          struct timespec now_ts;
          clock_gettime(CLOCK_MONOTONIC, &now_ts);

          if (first_telem ||
              (now_ts.tv_sec - last_telem_ts.tv_sec) >= TELEMETRY_INTERVAL_SEC)
            {
              first_telem = false;
              perform_telemetry_cycle();
              clock_gettime(CLOCK_MONOTONIC, &last_telem_ts);
              printf("[TELEMETRY] Acquisition cycle completed, next in %d s\n",
                     TELEMETRY_INTERVAL_SEC);
            }
        }

      /**********************************************************************
       * 24-Hour Global Reset (PA11) & Watchdog (PB8 HIGH) maintenance
       **********************************************************************/

      sat_check_24h_global_reset(&global_reset_ts);

      /**********************************************************************
       * Main loop period: 20 ms so ground commands are serviced quickly
       **********************************************************************/

      usleep(20000);
    }

  return 0;
}

/****************************************************************************
 * Name: obc_boot_main
 *
 * Description:
 *   Init-task entry point (CONFIG_INIT_ENTRYPOINT="obc_boot_main").
 *
 *   Without this, obc_main was only started when typed manually at the
 *   NSH prompt, so the M0+ never received live ADC1/ADC2/IMU telemetry
 *   and CW1/CW2 always keyed the M0+ default values
 *   ("4.00V 4.00V 25.0C 25.0C 25.0C").
 *
 *   This wrapper launches obc_main as its own task immediately at boot
 *   and then runs the normal NuttShell so the console stays usable.
 ****************************************************************************/

extern int nsh_main(int argc, FAR char *argv[]);

int obc_boot_main(int argc, FAR char *argv[])
{
  pid_t pid = task_create("obc_main",
                          CONFIG_EXAMPLES_OBC_MAIN_PRIORITY,
                          CONFIG_EXAMPLES_OBC_MAIN_STACKSIZE,
                          obc_main_main, NULL);
  if (pid < 0)
    {
      printf("[BOOT] ERROR: failed to auto-start obc_main: %d\n", errno);
    }
  else
    {
      printf("[BOOT] obc_main auto-started (pid %d): ADC1+ADC2+IMU every %d s\n",
             (int)pid, TELEMETRY_INTERVAL_SEC);
    }

  return nsh_main(argc, argv);
}