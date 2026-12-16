/****************************************************************************
 * apps/examples/MSN_BUS/MSN_BUS_main.c
 *
 * ADCS / Camera / EPDM Mission Bus Controller for NuttX (stm32f427-custom)
 * Exact conversion from bare-metal Msn_Bus_Cam_CMD_ADCS.
 *
 * MCU: STM32F427VIT6
 *
 * Hardware Mapping:
 *   UART7  (PE7 RX, PE8 TX) : OBC communication
 *   UART8  (PE0 RX, PE1 TX) : Camera controller communication
 *   UART4  (PA0 TX, PA1 RX) : EPDM board communication
 *   USART2 (PA2 TX, PA3 RX) : FTDI debug console
 *   SPI1   (PA5/6/7, CS=PA4): ADCS Magnetometer (MMC5983MA)
 *   SPI4   (PE2/5/6, CS=PE4): ADCS Gyroscope (IAM20380 / MPU)
 *   PB12   (EN_CAM)         : Camera power enable (active HIGH)
 *   PB13   (EN_EPDM)        : EPDM power enable (active HIGH)
 *   PB14   (OCP_EPDM)       : EPDM OCP enable (active HIGH)
 ****************************************************************************/

#include <nuttx/config.h>

#include <stdio.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <termios.h>
#include <poll.h>
#include <time.h>
#include <math.h>
#include <sys/mount.h>
#include <sys/stat.h>

#include <nuttx/spi/spi.h>

/* Kernel-exported STM32 flat-build GPIO & SPI APIs */

extern int  stm32_configgpio(uint32_t cfgset);
extern void stm32_gpiowrite(uint32_t pinset, bool value);
extern struct spi_dev_s *stm32_spibus_initialize(int bus);

/* STM32F4 20-bit GPIO pinset encoding (mirrors arch/arm/src/stm32/stm32_gpio.h) */

#define MSN_GPIO_OUTPUT        (1u << 18)
#define MSN_GPIO_SPEED_2MHz    (0u << 10)
#define MSN_GPIO_SPEED_50MHz   (2u << 10)
#define MSN_GPIO_PUSHPULL      (0u)
#define MSN_GPIO_OUTPUT_SET    (1u << 8)
#define MSN_GPIO_OUTPUT_CLEAR  (0u)

#define MSN_GPIO_PORTA         (0u << 4)
#define MSN_GPIO_PORTB         (1u << 4)
#define MSN_GPIO_PORTC         (2u << 4)
#define MSN_GPIO_PORTD         (3u << 4)
#define MSN_GPIO_PORTE         (4u << 4)
#define MSN_GPIO_ALT           (2u << 18)
#define MSN_GPIO_AF2           (2u << 12)

/* MTQ 5V Enable (PB3), MTQ1 (PD11=PWM1_IN1, PD10=PWM1_IN2), MTQ2 PWM (PC8=PWM2_IN1/TIM3_CH3, PC9=PWM2_IN2/TIM3_CH4) */
#define GPIO_MTQ_EN_5V         (MSN_GPIO_OUTPUT | MSN_GPIO_PUSHPULL | \
                                MSN_GPIO_SPEED_2MHz | MSN_GPIO_OUTPUT_CLEAR | \
                                MSN_GPIO_PORTB | 3u)
#define GPIO_MTQ1_PD11         (MSN_GPIO_OUTPUT | MSN_GPIO_PUSHPULL | \
                                MSN_GPIO_SPEED_50MHz | MSN_GPIO_OUTPUT_CLEAR | \
                                MSN_GPIO_PORTD | 11u)
#define GPIO_MTQ1_PD10         (MSN_GPIO_OUTPUT | MSN_GPIO_PUSHPULL | \
                                MSN_GPIO_SPEED_50MHz | MSN_GPIO_OUTPUT_CLEAR | \
                                MSN_GPIO_PORTD | 10u)
#define GPIO_MTQ2_PC8_PWM      (MSN_GPIO_ALT | MSN_GPIO_AF2 | MSN_GPIO_PUSHPULL | \
                                MSN_GPIO_SPEED_50MHz | MSN_GPIO_PORTC | 8u)
#define GPIO_MTQ2_PC9_PWM      (MSN_GPIO_ALT | MSN_GPIO_AF2 | MSN_GPIO_PUSHPULL | \
                                MSN_GPIO_SPEED_50MHz | MSN_GPIO_PORTC | 9u)

#define GPIO_EN_CAM            (MSN_GPIO_OUTPUT | MSN_GPIO_PUSHPULL | \
                                MSN_GPIO_SPEED_2MHz | MSN_GPIO_OUTPUT_CLEAR | \
                                MSN_GPIO_PORTB | 12u)
#define GPIO_EN_EPDM           (MSN_GPIO_OUTPUT | MSN_GPIO_PUSHPULL | \
                                MSN_GPIO_SPEED_2MHz | MSN_GPIO_OUTPUT_CLEAR | \
                                MSN_GPIO_PORTB | 13u)
#define GPIO_OCP_EPDM          (MSN_GPIO_OUTPUT | MSN_GPIO_PUSHPULL | \
                                MSN_GPIO_SPEED_2MHz | MSN_GPIO_OUTPUT_CLEAR | \
                                MSN_GPIO_PORTB | 14u)

#define GPIO_ADCS_MAG_CS       (MSN_GPIO_OUTPUT | MSN_GPIO_PUSHPULL | \
                                MSN_GPIO_SPEED_50MHz | MSN_GPIO_OUTPUT_SET | \
                                MSN_GPIO_PORTA | 4u)
#define GPIO_ADCS_GYRO_CS      (MSN_GPIO_OUTPUT | MSN_GPIO_PUSHPULL | \
                                MSN_GPIO_SPEED_50MHz | MSN_GPIO_OUTPUT_SET | \
                                MSN_GPIO_PORTE | 4u)

/* ================================================================== */
/*  Protocol & Timing Constants (exact match to bare-metal)           */
/* ================================================================== */

typedef enum
{
  ADCS_STATE_WAIT_HANDSHAKE = 0,
  ADCS_STATE_WAIT_COMMAND,
  ADCS_STATE_CAPTURING,
  ADCS_STATE_DRAINING
} AdcsState_t;

#define CAM_COMMAND                 0xCAu
#define CMD_SAT_ID                  0x53u
#define CMD_FRAME_LEN               13u
#define CMD_FRAME_TIMEOUT_MS        250u
#define MCU_ID_ADCS                 0x03u
#define MCU_ID_CAM                  0x04u
#define MCU_ID_EPDM                 0x05u
#define EPDM_COMMAND                0xEAu
#define EPDM_DURATION_MS            60000u
#define EPDM_BOOT_DELAY_MS          200u
#define EPDM_HS_RETRY_MS            500u
#define EPDM_START_RETRY_MS         1000u
#define EPDM_RX_BUFFER_SIZE         4096u
#define EPDM_RX_BUFFER_MASK         (EPDM_RX_BUFFER_SIZE - 1u)
#define EPDM_TX_CHUNK_PACE_MS       20u     /* 128 B / 20 ms = 6.4 KB/s */

#define ADCS_DURATION_SAMPLES       60u     /* 1 min @ 1 sample / sec */
#define ADCS_SAMPLE_INTERVAL_MS     1000u   /* 1 second interval      */
#define ADCS_MTQ_ON_MS              800u    /* 80% cycle: MTQ actuation ON  */
#define ADCS_MTQ_OFF_MS             200u    /* 20% cycle: MTQ OFF + sensor read */
#define ADCS_MTQ_SETTLE_MS          120u    /* Coil magnetic decay before mag read */
#define ADCS_SPI_FREQ               650000u /* Mode 0, 8-bit, <= 1 MHz */

#define CAM_CAPTURE_TIME_MS         240000u /* 4-min safety ceiling for large RGB + NIR images */
#define CAM_BOOT_DELAY_MS           200u
#define CAM_TRIGGER_RETRY_MS        1500u
#define CAM_POST_IMAGES_IDLE_MS     500u
#define CAM_EXPECTED_IMAGES         2u

#define OBC_RX_BUFFER_SIZE          256u
#define OBC_RX_BUFFER_MASK          (OBC_RX_BUFFER_SIZE - 1u)

#define CAM_RX_BUFFER_SIZE          65536u  /* 64 KB SRAM buffer (fits 112 KB STM32F427 SRAM1) */
#define CAM_RX_BUFFER_MASK          (CAM_RX_BUFFER_SIZE - 1u)

#define CAM_TX_CHUNK_SIZE           128u
#define CAM_UART_TIMEOUT            500u
#define CAM_TX_CHUNK_PACE_MS        20u     /* 128 B / 20 ms = 6.4 KB/s (prevents 64 KB RX overflow) */
#define CAM_INTER_IMAGE_PAUSE_MS    1200u   /* 1.2 s quiet window after Frame 1 FF D9 for OBC NIR mount */

#define CAM_PACKETS_PER_SENSOR      1u
#define CAM_EXPECTED_PACKETS        2u

/* ================================================================== */
/*  Device Handles & Static State                                     */
/* ================================================================== */

static int g_fd_uart7  = -1;  /* OBC interface */
static int g_fd_uart8  = -1;  /* Camera interface */
static int g_fd_uart4  = -1;  /* EPDM interface */
static int g_fd_usart2 = -1;  /* Debug interface (or -1 if stdout) */

/* ================================================================== */
/*  SPI3 Backup Flash (MT25Q @ PC10/PC11/PC12, CS=PA15)               */
/*  Same 11-partition layout as OBC for redundant mission/HK storage  */
/* ================================================================== */

struct msn_flash_part_s
{
  const char *name;
  const char *dev_path;
  const char *mnt_path;
  const char *file_path;
  uint32_t    base_addr;
  uint32_t    size_bytes;
};

static const struct msn_flash_part_s g_msn_flash_parts[] =
{
  { "HK_1",      "/dev/hk1",       "/mnt/hk1",       "/mnt/hk1/telemetry.bin",      0x00000000u, 32u * 1024u * 1024u },
  { "HK_2",      "/dev/hk2",       "/mnt/hk2",       "/mnt/hk2/imu.bin",            0x02000000u, 32u * 1024u * 1024u },
  { "ADCS_MSN",  "/dev/adcs",      "/mnt/adcs",      "/mnt/adcs/adcs.bin",          0x04000000u,  2u * 1024u * 1024u },
  { "ADCS_MTQ",  "/dev/adcs_mtq",  "/mnt/adcs_mtq",  "/mnt/adcs_mtq/adcs_mtq.bin",  0x04200000u,  6u * 1024u * 1024u },
  { "CAM_RGB",   "/dev/cam_rgb",   "/mnt/cam_rgb",   "/mnt/cam_rgb/capture_01.raw", 0x04800000u, 14u * 1024u * 1024u },
  { "CAM_NIR",   "/dev/cam_nir",   "/mnt/cam_nir",   "/mnt/cam_nir/capture_02.raw", 0x05600000u, 14u * 1024u * 1024u },
  { "CAM_LOG",   "/dev/cam_log",   "/mnt/cam_log",   "/mnt/cam_log/cam_log.bin",    0x06400000u,  4u * 1024u * 1024u },
  { "Seek_Ptr",  "/dev/seek_ptr",  "/mnt/seek_ptr",  "/mnt/seek_ptr/seek.bin",      0x06800000u,  2u * 1024u * 1024u },
  { "EPDM_MSN",  "/dev/epdm",      "/mnt/epdm",      "/mnt/epdm/epdm.bin",          0x06A00000u,  8u * 1024u * 1024u },
  { "DP_M_MSN",  "/dev/dpm",       "/mnt/dpm",       "/mnt/dpm/dpm.bin",            0x07200000u,  8u * 1024u * 1024u },
  { "RSV_Table", "/dev/rsv_table", "/mnt/rsv_table", "/mnt/rsv_table/rsv.bin",      0x07A00000u,  2u * 1024u * 1024u },
  { "Imp_Flags", "/dev/imp_flags", "/mnt/imp_flags", "/mnt/imp_flags/flags.bin",    0x07C00000u,  2u * 1024u * 1024u },
  { "Part_Size", "/dev/part_size", "/mnt/part_size", "/mnt/part_size/size.bin",     0x07E00000u,  2u * 1024u * 1024u },
};

static int         g_backup_fd      = -1;
static const char *g_backup_mnt     = NULL;
static const char *g_backup_name    = NULL;
static const char *g_backup_file    = NULL;
static uint32_t    g_backup_written = 0u;
static uint8_t     g_cam_bkp_img    = 0u;

static uint32_t get_tick_ms(void);
static int      uart_write_all(int fd, const uint8_t *buf, uint16_t len, uint32_t timeout_ms);
static void     Debug_Printf(const char *format, ...);

static void msn_backup_close(void)
{
  if (g_backup_fd >= 0)
    {
      off_t total_sz = lseek(g_backup_fd, 0, SEEK_END);
      fsync(g_backup_fd);
      close(g_backup_fd);
      g_backup_fd = -1;
      if (g_backup_written > 0u && g_backup_name != NULL && g_backup_file != NULL)
        {
          Debug_Printf("[ADCS BACKUP] SUCCESSFULLY STORED %s -> %s (this=%lu B, total=%ld B)\r\n",
                       g_backup_name, g_backup_file,
                       (unsigned long)g_backup_written, (long)total_sz);
        }
    }
  g_backup_name    = NULL;
  g_backup_file    = NULL;
  g_backup_written = 0u;
  if (g_backup_mnt != NULL)
    {
      umount(g_backup_mnt);
      g_backup_mnt = NULL;
    }
}

static bool msn_backup_open(const struct msn_flash_part_s *part, bool append)
{
  if (part == NULL)
    {
      return false;
    }
  msn_backup_close();
  mkdir("/mnt", 0777);
  mkdir(part->mnt_path, 0777);
  if (mount(part->dev_path, part->mnt_path, "littlefs", 0, "autoformat") < 0)
    {
      if (errno != EBUSY && errno != EEXIST)
        {
          return false;
        }
    }
  int flags = O_WRONLY | O_CREAT | (append ? O_APPEND : O_TRUNC);
  g_backup_fd = open(part->file_path, flags, 0666);
  if (g_backup_fd < 0)
    {
      umount(part->mnt_path);
      return false;
    }
  if (append)
    {
      off_t cur_sz = lseek(g_backup_fd, 0, SEEK_END);
      if (cur_sz > 0 && (cur_sz % 128) != 0)
        {
          uint8_t pad[128];
          uint32_t pad_len = 128u - (uint32_t)(cur_sz % 128);
          memset(pad, 0x00, pad_len);
          (void)write(g_backup_fd, pad, pad_len);
        }
    }
  g_backup_mnt     = part->mnt_path;
  g_backup_name    = part->name;
  g_backup_file    = part->file_path;
  g_backup_written = 0u;
  return true;
}

static void msn_backup_write(const uint8_t *data, size_t len)
{
  if (g_backup_fd >= 0 && data != NULL && len > 0u)
    {
      ssize_t w = write(g_backup_fd, data, len);
      if (w > 0)
        {
          g_backup_written += (uint32_t)w;
        }
    }
}

static const struct msn_flash_part_s *msn_find_fm2_part(uint8_t d_byte, uint8_t f_byte)
{
  const char *dev = NULL;
  if (d_byte == 0xD3u)
    {
      switch (f_byte)
        {
          case 0xF3u: dev = "/dev/hk1";       break;
          case 0xFAu: dev = "/dev/hk2";       break;
          case 0xF1u: dev = "/dev/imp_flags"; break;
          case 0xF4u: dev = "/dev/rsv_table"; break;
          case 0xF0u: dev = "/dev/seek_ptr";  break;
          default: break;
        }
    }
  else if (d_byte == 0xD4u)
    {
      switch (f_byte)
        {
          case 0xF1u: dev = "/dev/cam_log";  break;
          case 0xF5u: dev = "/dev/cam_rgb";  break;
          case 0xF6u: dev = "/dev/cam_nir";  break;
          case 0xF7u: dev = "/dev/epdm";     break;
          case 0xF8u: dev = "/dev/adcs";     break;
          case 0xFBu: dev = "/dev/dpm";      break;
          case 0xFCu: dev = "/dev/adcs_mtq"; break;
          default: break;
        }
    }
  if (dev == NULL)
    {
      return NULL;
    }
  for (size_t i = 0; i < sizeof(g_msn_flash_parts) / sizeof(g_msn_flash_parts[0]); i++)
    {
      if (strcmp(g_msn_flash_parts[i].dev_path, dev) == 0)
        {
          return &g_msn_flash_parts[i];
        }
    }
  return NULL;
}

static uint8_t OBC_BufferPop(uint8_t *data);

static bool msn_uart7_read_exact(uint8_t *buf, size_t len, uint32_t timeout_ms)
{
  size_t got = 0u;
  /* First consume any bytes already drained into OBC_Buffer by drain_uart7_obc() */
  while (got < len && OBC_BufferPop(&buf[got]))
    {
      got++;
    }
  uint32_t t0 = get_tick_ms();
  while (got < len && (uint32_t)(get_tick_ms() - t0) < timeout_ms)
    {
      struct pollfd pfd = { .fd = g_fd_uart7, .events = POLLIN };
      if (poll(&pfd, 1, 50) > 0 && (pfd.revents & POLLIN))
        {
          ssize_t n = read(g_fd_uart7, buf + got, len - got);
          if (n > 0)
            {
              got += (size_t)n;
              t0 = get_tick_ms();
            }
        }
    }
  return (got == len);
}

static void msn_unmount_all_parts(void)
{
  for (size_t i = 0; i < sizeof(g_msn_flash_parts) / sizeof(g_msn_flash_parts[0]); i++)
    {
      umount(g_msn_flash_parts[i].mnt_path);
    }
}

static void msn_log_partition_sizes(bool write_file)
{
  const size_t count = sizeof(g_msn_flash_parts) / sizeof(g_msn_flash_parts[0]);
  uint32_t used_arr[16];
  uint32_t total_flash = 0u;
  uint32_t total_used  = 0u;

  msn_backup_close();
  mkdir("/mnt", 0777);

  Debug_Printf("\r\n[MSN_BUS] ================= FM-2 EXTERNAL FLASH PARTITIONS =================\r\n");
  Debug_Printf("  Idx | Name        | Base Addr  | Total Size         | Used Data   | Free        | Used%%\r\n");
  Debug_Printf("  ----+-------------+------------+--------------------+-------------+-------------+------\r\n");

  for (size_t i = 0u; i < count && i < 16u; i++)
    {
      const struct msn_flash_part_s *p = &g_msn_flash_parts[i];
      uint32_t used = 0u;

      mkdir(p->mnt_path, 0777);
      int mret = mount(p->dev_path, p->mnt_path, "littlefs", 0, "autoformat");
      if (mret == 0 || errno == EBUSY || errno == EEXIST || errno == ENOTDIR)
        {
          struct stat st;
          if (stat(p->file_path, &st) == 0 && st.st_size > 0)
            {
              used = (uint32_t)st.st_size;
            }
          if (mret == 0)
            {
              umount(p->mnt_path);
            }
        }

      used_arr[i] = used;
      total_flash += p->size_bytes;
      total_used  += used;

      uint32_t free_b = (used <= p->size_bytes) ? (p->size_bytes - used) : 0u;
      uint32_t mb     = p->size_bytes / (1024u * 1024u);
      uint32_t pct10  = (p->size_bytes > 0u)
                        ? (uint32_t)(((uint64_t)used * 1000ULL) / p->size_bytes)
                        : 0u;

      Debug_Printf("   %02u | %-11s | 0x%08lX | %2lu MB (%8lu B) | %9lu B | %9lu B | %3lu.%lu%%\r\n",
                   (unsigned)i, p->name, (unsigned long)p->base_addr,
                   (unsigned long)mb, (unsigned long)p->size_bytes,
                   (unsigned long)used, (unsigned long)free_b,
                   (unsigned long)(pct10 / 10u), (unsigned long)(pct10 % 10u));
    }

  uint32_t total_free = (total_used <= total_flash) ? (total_flash - total_used) : 0u;
  Debug_Printf("  ----+-------------+------------+--------------------+-------------+-------------+------\r\n");
  Debug_Printf("  TOTAL FM-2: %lu MB (%lu B) | Used: %lu B | Free: %lu B\r\n",
               (unsigned long)(total_flash / (1024u * 1024u)),
               (unsigned long)total_flash, (unsigned long)total_used, (unsigned long)total_free);
  Debug_Printf("===========================================================================\r\n\r\n");

  if (write_file)
    {
      const struct msn_flash_part_s *fpart = &g_msn_flash_parts[count - 1u];
      mkdir(fpart->mnt_path, 0777);
      int mret = mount(fpart->dev_path, fpart->mnt_path, "littlefs", 0, "autoformat");
      if (mret == 0 || errno == EBUSY || errno == EEXIST || errno == ENOTDIR)
        {
          int fd = open(fpart->file_path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
          if (fd >= 0)
            {
              uint8_t buf[16u + 16u * 24u];
              size_t pos = 0u;
              memset(buf, 0, sizeof(buf));
              buf[0] = 'P'; buf[1] = 'S'; buf[2] = 'I'; buf[3] = 'Z';
              buf[4] = 1u;
              buf[5] = 2u; /* FM-2 */
              buf[6] = (uint8_t)count;
              buf[7] = 0u;
              memcpy(&buf[8],  &total_flash, 4u);
              memcpy(&buf[12], &total_used,  4u);
              pos = 16u;
              for (size_t i = 0u; i < count && i < 16u; i++)
                {
                  snprintf((char *)&buf[pos], 12u, "%s", g_msn_flash_parts[i].name);
                  memcpy(&buf[pos + 12u], &g_msn_flash_parts[i].base_addr,  4u);
                  memcpy(&buf[pos + 16u], &g_msn_flash_parts[i].size_bytes, 4u);
                  memcpy(&buf[pos + 20u], &used_arr[i],                     4u);
                  pos += 24u;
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
}

static const uint8_t k_msn_eoi5[10] =
{
  0xFFu, 0xD9u, 0xFFu, 0xD9u, 0xFFu, 0xD9u, 0xFFu, 0xD9u, 0xFFu, 0xD9u
};

static void msn_handle_fm2_erase_all(void)
{
  size_t total_parts = sizeof(g_msn_flash_parts) / sizeof(g_msn_flash_parts[0]);
  size_t ok_cnt = 0u;
  uint8_t ack;

  msn_backup_close();
  msn_unmount_all_parts();
  mkdir("/mnt", 0777);

  for (size_t i = 0u; i < total_parts; i++)
    {
      const struct msn_flash_part_s *part = &g_msn_flash_parts[i];
      mkdir(part->mnt_path, 0777);
      umount(part->mnt_path);
      int ret = mount(part->dev_path, part->mnt_path, "littlefs", 0, "forceformat");
      if (ret < 0)
        {
          msn_unmount_all_parts();
          ret = mount(part->dev_path, part->mnt_path, "littlefs", 0, "forceformat");
        }
      if (ret == 0)
        {
          umount(part->mnt_path);
          ok_cnt++;
          Debug_Printf("[MSN FM-2 ERASE ALL] Formatted %s (%s)\r\n",
                       part->name, part->dev_path);
        }
      else
        {
          Debug_Printf("[MSN FM-2 ERASE ALL] Format FAILED %s (%s, errno=%d)\r\n",
                       part->name, part->dev_path, errno);
        }
    }

  ack = (ok_cnt == total_parts) ? 0xACu : 0xEEu;
  Debug_Printf("[MSN FM-2 ERASE ALL] Done (%u/%u partitions formatted)\r\n",
               (unsigned)ok_cnt, (unsigned)total_parts);
  if (g_fd_uart7 >= 0)
    {
      uint8_t ack3[3] = { ack, ack, ack };
      uart_write_all(g_fd_uart7, ack3, 3u, 200u);
    }
}

static void msn_handle_fm2_erase(uint8_t d_byte, uint8_t f_byte, const uint8_t *cmd13)
{
  if (d_byte == 0xD4u && f_byte == 0xFCu)
    {
      msn_handle_fm2_erase_all();
      return;
    }

  uint8_t ack = 0xEEu;
  uint8_t lookup_f = f_byte;
  if (d_byte == 0xD4u && f_byte == 0xF5u)
    {
      lookup_f = 0xF6u; /* 1E D4 F5 = ERASE CAM-NIR */
    }
  else if (d_byte == 0xD4u && f_byte == 0xF6u)
    {
      lookup_f = 0xF5u; /* 1E D4 F6 = ERASE CAM-RGB */
    }

  const struct msn_flash_part_s *part = msn_find_fm2_part(d_byte, lookup_f);
  if (part != NULL)
    {
      msn_backup_close();
      mkdir("/mnt", 0777);
      mkdir(part->mnt_path, 0777);
      umount(part->mnt_path);
      int ret = mount(part->dev_path, part->mnt_path, "littlefs", 0, "forceformat");
      if (ret < 0)
        {
          msn_unmount_all_parts();
          ret = mount(part->dev_path, part->mnt_path, "littlefs", 0, "forceformat");
        }
      if (ret == 0)
        {
          umount(part->mnt_path);
          ack = 0xACu;
          Debug_Printf("[MSN FM-2 ERASE] Formatted %s (%s)\r\n", part->name, part->dev_path);
        }
      else
        {
          Debug_Printf("[MSN FM-2 ERASE] Format FAILED %s (%s, errno=%d)\r\n",
                       part->name, part->dev_path, errno);
        }
    }
  if (g_fd_uart4 >= 0 && d_byte == 0xD4u && f_byte == 0xF7u)
    {
      write(g_fd_uart4, cmd13, CMD_FRAME_LEN);
    }
  if (g_fd_uart7 >= 0)
    {
      uint8_t ack3[3] = { ack, ack, ack };
      uart_write_all(g_fd_uart7, ack3, 3u, 200u);
    }
}

static uint16_t msn_fm2_crc16(const uint8_t *buf, size_t len);
static void uart_flush_rx(int fd);

static bool msn_uart7_wait_copy_sync(uint32_t timeout_ms)
{
  uint8_t prev = 0u;
  uint8_t cur  = 0u;
  uint32_t t0  = get_tick_ms();
  while ((uint32_t)(get_tick_ms() - t0) < timeout_ms)
    {
      if (!msn_uart7_read_exact(&cur, 1u, 100u))
        {
          continue;
        }
      if (prev == 0xA5u && cur == 0x5Au)
        {
          return true;
        }
      prev = cur;
    }
  return false;
}

static void msn_handle_fm2_copy(uint8_t d_byte, uint8_t f_byte)
{
  const struct msn_flash_part_s *part = msn_find_fm2_part(d_byte, f_byte);
  uint8_t hdr[4];
  if (!msn_uart7_read_exact(hdr, 4u, 3000u))
    {
      uint8_t nack = 0xEEu;
      uart_write_all(g_fd_uart7, &nack, 1u, 100u);
      Debug_Printf("[MSN FM-2 COPY] %s header timeout\r\n",
                   part ? part->name : "UNKNOWN");
      return;
    }
  uint32_t total_len = ((uint32_t)hdr[0] << 24) | ((uint32_t)hdr[1] << 16) |
                       ((uint32_t)hdr[2] << 8)  | (uint32_t)hdr[3];
  bool ok = msn_backup_open(part, false);
  if (!ok)
    {
      uint8_t nack = 0xEEu;
      uart_write_all(g_fd_uart7, &nack, 1u, 100u);
      Debug_Printf("[MSN FM-2 COPY] %s mount/open failed\r\n",
                   part ? part->name : "UNKNOWN");
      return;
    }

  uart_flush_rx(g_fd_uart7);
  uint8_t rdy = 'R';
  uart_write_all(g_fd_uart7, &rdy, 1u, 100u);

  uint8_t pkt[3u + 128u + 2u];
  uint32_t rem = total_len;
  uint32_t written = 0u;
  uint16_t expected_idx = 0u;

  while (rem > 0u)
    {
      bool chunk_ok = false;
      for (int tries = 0; tries < 5; tries++)
        {
          if (!msn_uart7_wait_copy_sync(3000u))
            {
              break;
            }
          if (!msn_uart7_read_exact(pkt, 3u, 1000u))
            {
              uart_flush_rx(g_fd_uart7);
              uint8_t errb = 'E';
              uart_write_all(g_fd_uart7, &errb, 1u, 100u);
              continue;
            }
          uint16_t rx_idx = ((uint16_t)pkt[0] << 8) | (uint16_t)pkt[1];
          uint8_t clen = pkt[2];
          if (clen == 0u || clen > 128u || (uint32_t)clen > rem)
            {
              uart_flush_rx(g_fd_uart7);
              uint8_t errb = 'E';
              uart_write_all(g_fd_uart7, &errb, 1u, 100u);
              continue;
            }
          if (!msn_uart7_read_exact(&pkt[3], (size_t)clen + 2u, 1500u))
            {
              uart_flush_rx(g_fd_uart7);
              uint8_t errb = 'E';
              uart_write_all(g_fd_uart7, &errb, 1u, 100u);
              continue;
            }
          uint16_t calc_crc = msn_fm2_crc16(pkt, (size_t)clen + 3u);
          uint16_t rx_crc = ((uint16_t)pkt[3u + clen] << 8) | (uint16_t)pkt[4u + clen];
          if (rx_idx == expected_idx && rx_crc == calc_crc)
            {
              msn_backup_write(&pkt[3], clen);
              rem -= clen;
              written += clen;
              expected_idx++;
              chunk_ok = true;
              uint8_t okb = 'K';
              uart_write_all(g_fd_uart7, &okb, 1u, 100u);
              break;
            }
          else if (rx_crc == calc_crc && expected_idx > 0u && rx_idx == (uint16_t)(expected_idx - 1u))
            {
              uint8_t okb = 'K';
              uart_write_all(g_fd_uart7, &okb, 1u, 100u);
              if (tries > 0) tries--;
              continue;
            }
          uart_flush_rx(g_fd_uart7);
          uint8_t errb = 'E';
          uart_write_all(g_fd_uart7, &errb, 1u, 100u);
        }
      if (!chunk_ok)
        {
          ok = false;
          break;
        }
    }

  msn_backup_close();
  uint8_t ack = ok ? 0xAAu : 0xEEu;
  uint8_t ack3[3] = { ack, ack, ack };
  uart_write_all(g_fd_uart7, ack3, 3u, 200u);
  Debug_Printf("[MSN FM-2 COPY] %s <- %lu/%lu B (%s)\r\n",
               part ? part->name : "UNKNOWN",
               (unsigned long)written, (unsigned long)total_len,
               ok ? "OK" : "FAIL");
}

static uint16_t msn_fm2_crc16(const uint8_t *buf, size_t len)
{
  uint16_t crc = 0xFFFFu;
  for (size_t i = 0; i < len; i++)
    {
      crc ^= (uint16_t)((uint16_t)buf[i] << 8);
      for (int b = 0; b < 8; b++)
        {
          crc = (crc & 0x8000u) ? (uint16_t)((crc << 1) ^ 0x1021u) : (uint16_t)(crc << 1);
        }
    }
  return crc;
}

static void msn_handle_fm2_download(const uint8_t *cmd13)
{
  const struct msn_flash_part_s *part = msn_find_fm2_part(cmd13[3], cmd13[4]);
  uint32_t cmd_addr = ((uint32_t)cmd13[7] << 24) | ((uint32_t)cmd13[8] << 16) |
                      ((uint32_t)cmd13[9] << 8)  | (uint32_t)cmd13[10];
  uint16_t req_pkts = ((uint16_t)cmd13[11] << 8) | (uint16_t)cmd13[12];
  uint8_t cnt_hdr[2] = { 0u, 0u };

  if (part == NULL)
    {
      uart_write_all(g_fd_uart7, cnt_hdr, 2u, 100u);
      return;
    }

  msn_backup_close();
  if (part->base_addr == 0x07E00000u)
    {
      msn_log_partition_sizes(true);
    }
  mkdir("/mnt", 0777);
  mkdir(part->mnt_path, 0777);
  int mret = mount(part->dev_path, part->mnt_path, "littlefs", 0, "autoformat");
  if (mret < 0 && errno != EBUSY && errno != EEXIST)
    {
      msn_unmount_all_parts();
      mret = mount(part->dev_path, part->mnt_path, "littlefs", 0, "autoformat");
    }
  if (mret < 0 && errno != EBUSY && errno != EEXIST)
    {
      uart_write_all(g_fd_uart7, cnt_hdr, 2u, 100u);
      return;
    }

  int fd = open(part->file_path, O_RDONLY);
  if (fd < 0)
    {
      umount(part->mnt_path);
      uart_write_all(g_fd_uart7, cnt_hdr, 2u, 100u);
      return;
    }

  off_t fsz = lseek(fd, 0, SEEK_END);
  uint32_t rel = (cmd_addr >= part->base_addr) ? (cmd_addr - part->base_addr) : cmd_addr;
  if (fsz <= (off_t)rel)
    {
      close(fd);
      umount(part->mnt_path);
      uart_write_all(g_fd_uart7, cnt_hdr, 2u, 100u);
      return;
    }

  uint32_t avail = (uint32_t)(((uint32_t)fsz - rel + 127u) / 128u);
  uint16_t actual = (req_pkts == 0u || (uint32_t)req_pkts > avail)
                    ? (avail > 65535u ? 65535u : (uint16_t)avail)
                    : req_pkts;
  cnt_hdr[0] = (uint8_t)(actual >> 8);
  cnt_hdr[1] = (uint8_t)(actual & 0xFFu);
  uart_write_all(g_fd_uart7, cnt_hdr, 2u, 200u);

  lseek(fd, (off_t)rel, SEEK_SET);
  uint8_t frame[134];
  bool has_last = false;
  uint16_t p = 0u;
  while (p < actual)
    {
      uint8_t req = 0u;
      if (!msn_uart7_read_exact(&req, 1u, 15000u))
        {
          break;
        }
      if (req == 'D')
        {
          break;
        }
      if (req == 'R')
        {
          if (has_last)
            {
              uart_write_all(g_fd_uart7, frame, sizeof(frame), 500u);
            }
          continue;
        }
      if (req != 'N')
        {
          continue;
        }

      memset(frame, 0, sizeof(frame));
      frame[0] = 0xA5u;
      frame[1] = 0x5Au;
      frame[2] = (uint8_t)(p >> 8);
      frame[3] = (uint8_t)(p & 0xFFu);
      (void)read(fd, &frame[4], 128u);
      uint16_t crc = msn_fm2_crc16(&frame[2], 130u);
      frame[132] = (uint8_t)(crc >> 8);
      frame[133] = (uint8_t)(crc & 0xFFu);
      uart_write_all(g_fd_uart7, frame, sizeof(frame), 500u);
      has_last = true;
      p++;
    }

  /* Handle optional retry on the final chunk before OBC sends 'D' */
  if (has_last && p == actual)
    {
      uint8_t tail_req = 0u;
      while (msn_uart7_read_exact(&tail_req, 1u, 1000u))
        {
          if (tail_req == 'R')
            {
              uart_write_all(g_fd_uart7, frame, sizeof(frame), 500u);
            }
          else if (tail_req == 'D')
            {
              break;
            }
        }
    }

  close(fd);
  umount(part->mnt_path);
  Debug_Printf("[MSN FM-2 DL] %s: sent %u/%u pkts from rel=0x%08lX\r\n",
               part->name, (unsigned)p, (unsigned)actual, (unsigned long)rel);
}

static struct spi_dev_s *g_spi1 = NULL; /* ADCS Mag (PA4 CS) */
static struct spi_dev_s *g_spi4 = NULL; /* ADCS Gyro (PE4 CS) */

/* OBC command reception (UART7 ring buffer) */
static uint8_t  obc_rx_buffer[OBC_RX_BUFFER_SIZE];
static uint16_t obc_head = 0;
static uint16_t obc_tail = 0;
static uint32_t obc_dropped_bytes = 0;

/* ADCS / Mission Bus state machine */
static AdcsState_t adcs_state = ADCS_STATE_WAIT_HANDSHAKE;
static uint8_t  handshake_match_idx  = 0;
static uint8_t  cam_ascii_match_idx  = 0;
static uint8_t  epdm_ascii_match_idx = 0;

/* EPDM state */
static uint8_t  epdm_rx_buffer[EPDM_RX_BUFFER_SIZE];
static uint16_t epdm_head              = 0;
static uint16_t epdm_tail              = 0;
static uint8_t  epdm_active            = 0;
static uint8_t  epdm_hs_done           = 0;
static uint8_t  epdm_start_cmd_pending = 0;
static uint8_t  epdm_hs_rx_idx         = 0;
static uint32_t epdm_start_tick          = 0;
static uint32_t epdm_last_hs_tick        = 0;
static uint32_t epdm_last_start_tick     = 0;
static uint32_t epdm_start_retry_count   = 0;
static uint32_t epdm_rx_bytes            = 0;
static uint32_t epdm_data_rx_bytes       = 0;
static uint32_t epdm_forwarded_bytes     = 0;
static uint32_t epdm_next_tx_tick        = 0;
static uint8_t  epdm_rx_activity_pending = 0;
static uint8_t  epdm_first_byte          = 0;

/* ADCS 1-min mission state (Gyro SPI4 PE4 + Mag SPI1 PA4) */
static volatile uint8_t adcs_msn_active   = 0;
static volatile uint8_t adcs_debug_only   = 0;
static uint16_t adcs_sample_count    = 0;
static uint8_t  adcs_mtq_off_phase   = 1u;  /* 1 = 20% OFF/measure, 0 = 80% ON */
static uint32_t adcs_phase_start_ms  = 0u;
static uint32_t adcs_sent_bytes      = 0;
static uint8_t  adcs_ascii_match_idx = 0;
static uint8_t  adcs_spi_inited      = 0;
static int16_t  g_gyro_bias_x100     = 0;
static int16_t  g_gyro_bias_y100     = 0;
static int16_t  g_gyro_bias_z100     = 0;

static uint8_t  cmd_frame[CMD_FRAME_LEN];
static uint8_t  cmd_frame_idx        = 0;
static uint32_t cmd_frame_last_tick  = 0;
static uint32_t last_cmd_start_addr  = 0;
static uint16_t last_cmd_num_packets = 0;
static uint32_t cam_trigger_count    = 0;
static uint32_t last_cam_trigger_tick = 0;
static uint32_t last_cam_rx_tick     = 0;

/* Camera circular buffer & state */
static uint8_t  cam_rx_buffer[CAM_RX_BUFFER_SIZE];
static uint16_t cam_head             = 0;
static uint16_t cam_tail             = 0;
static uint8_t  cam_active           = 0;
static uint8_t  cam_draining         = 0;
static uint32_t cam_start_tick       = 0;
static uint32_t cam_next_tx_tick     = 0;

/* Statistics */
static uint32_t cam_received_bytes   = 0;
static uint32_t cam_dropped_bytes    = 0;
static uint32_t cam_uart_errors      = 0;
static uint32_t cam_forwarded_bytes  = 0;

/* Debug event flags */
static uint8_t  cam_start_log_pending   = 0;
static uint8_t  cam_start_fail_pending  = 0;
static uint8_t  cam_busy_pending        = 0;
static uint8_t  cam_stop_log_pending    = 0;
static uint8_t  unknown_command_pending = 0;
static uint8_t  unknown_command_value   = 0;
static uint8_t  uart7_tx_error_pending  = 0;
static uint32_t uart7_tx_error_code     = 0;
static uint8_t  cam_finish_pending      = 0;

/* JPEG marker statistics */
static uint32_t jpeg_soi_count         = 0;
static uint32_t jpeg_eoi_count         = 0;
static uint32_t jpeg_completed_count   = 0;
static uint32_t logged_soi_count       = 0;
static uint32_t logged_eoi_count       = 0;
static uint32_t logged_completed_count = 0;
static uint8_t  jpeg_previous_byte     = 0;
static uint8_t  jpeg_previous_valid    = 0;
static uint8_t  jpeg_in_frame          = 0;

/* JPEG-only forwarding filter */
static uint8_t  jpeg_stream_active     = 0;
static uint8_t  jpeg_wait_ff           = 0;
static uint8_t  cam_log_stream_active  = 0;
static uint8_t  cam_log_wait_ca        = 0;
static uint8_t  cam_log_completed      = 0;
static uint8_t  cam_post_log_requested = 0;
static uint32_t cam_post_log_tick      = 0;
static uint8_t  s_cam_log_bkp_active   = 0;
static uint8_t  s_cam_log_bkp_cad9     = 0;
static uint32_t cam_nonimage_bytes     = 0;

/* Debug monitoring */
static uint8_t  cam_rx_activity_pending = 0;
static uint8_t  cam_first_byte          = 0;

/* ================================================================== */
/*  Timing, UART & Dynamic /dev/ttySx Helpers                         */
/* ================================================================== */

static uint32_t get_tick_ms(void)
{
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint32_t)((uint64_t)ts.tv_sec * 1000ULL +
                    (uint64_t)ts.tv_nsec / 1000000ULL);
}

static int get_stm32_uart_devpath(int uart_num, char *out, size_t out_len)
{
  static const uint8_t enabled[9] =
  {
    0,
#ifdef CONFIG_STM32_USART1_SERIALDRIVER
    1,
#else
    0,
#endif
#ifdef CONFIG_STM32_USART2_SERIALDRIVER
    1,
#else
    0,
#endif
#ifdef CONFIG_STM32_USART3_SERIALDRIVER
    1,
#else
    0,
#endif
#ifdef CONFIG_STM32_UART4_SERIALDRIVER
    1,
#else
    0,
#endif
#ifdef CONFIG_STM32_UART5_SERIALDRIVER
    1,
#else
    0,
#endif
#ifdef CONFIG_STM32_USART6_SERIALDRIVER
    1,
#else
    0,
#endif
#ifdef CONFIG_STM32_UART7_SERIALDRIVER
    1,
#else
    0,
#endif
#ifdef CONFIG_STM32_UART8_SERIALDRIVER
    1,
#else
    0,
#endif
  };

  int console_uart = 0;
#if defined(CONFIG_USART1_SERIAL_CONSOLE)
  console_uart = 1;
#elif defined(CONFIG_USART2_SERIAL_CONSOLE)
  console_uart = 2;
#elif defined(CONFIG_USART3_SERIAL_CONSOLE)
  console_uart = 3;
#elif defined(CONFIG_UART4_SERIAL_CONSOLE)
  console_uart = 4;
#elif defined(CONFIG_UART5_SERIAL_CONSOLE)
  console_uart = 5;
#elif defined(CONFIG_USART6_SERIAL_CONSOLE)
  console_uart = 6;
#elif defined(CONFIG_UART7_SERIAL_CONSOLE)
  console_uart = 7;
#elif defined(CONFIG_UART8_SERIAL_CONSOLE)
  console_uart = 8;
#endif

  if (uart_num < 1 || uart_num > 8 || !enabled[uart_num])
    {
      return -1;
    }

  int minor = 0;
#ifndef CONFIG_STM32_SERIAL_DISABLE_REORDERING
  if (console_uart > 0)
    {
      if (uart_num == console_uart)
        {
          snprintf(out, out_len, "/dev/ttyS0");
          return 0;
        }
      minor = 1;
    }
#endif

  for (int i = 1; i <= 8; i++)
    {
      if (!enabled[i])
        {
          continue;
        }
#ifndef CONFIG_STM32_SERIAL_DISABLE_REORDERING
      if (i == console_uart)
        {
          continue;
        }
#endif
      if (i == uart_num)
        {
          snprintf(out, out_len, "/dev/ttyS%d", minor);
          return 0;
        }
      minor++;
    }

  return -1;
}

static int uart_open_raw_115200(const char *devpath)
{
  struct termios t;
  int fd = open(devpath, O_RDWR | O_NOCTTY | O_NONBLOCK);
  if (fd < 0)
    {
      return -1;
    }

  if (tcgetattr(fd, &t) == 0)
    {
      cfsetispeed(&t, B115200);
      cfsetospeed(&t, B115200);
      t.c_cflag     = CS8 | CREAD | CLOCAL;
      t.c_iflag     = 0;
      t.c_oflag     = 0;
      t.c_lflag     = 0;
      t.c_cc[VMIN]  = 0;
      t.c_cc[VTIME] = 0;
      tcsetattr(fd, TCSANOW, &t);
    }

  tcflush(fd, TCIOFLUSH);
  return fd;
}

static void uart_flush_rx(int fd)
{
  uint8_t dump[64];
  if (fd < 0)
    {
      return;
    }
  while (read(fd, dump, sizeof(dump)) > 0)
    {
    }
  tcflush(fd, TCIFLUSH);
}

static int uart_write_some(int fd, const uint8_t *buf, uint16_t len,
                           uint32_t timeout_ms, uint16_t *written_out)
{
  uint16_t sent = 0;
  uint32_t start = get_tick_ms();

  if (written_out != NULL)
    {
      *written_out = 0;
    }

  if (fd < 0 || buf == NULL || len == 0)
    {
      return -1;
    }

  while (sent < len)
    {
      ssize_t n = write(fd, &buf[sent], len - sent);
      if (n > 0)
        {
          sent += (uint16_t)n;
        }
      else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
        {
          if ((uint32_t)(get_tick_ms() - start) >= timeout_ms)
            {
              if (written_out != NULL)
                {
                  *written_out = sent;
                }
              return -1;
            }
          usleep(200);
        }
      else
        {
          if (written_out != NULL)
            {
              *written_out = sent;
            }
          return -1;
        }
    }

  if (written_out != NULL)
    {
      *written_out = sent;
    }
  return 0;
}

static int uart_write_all(int fd, const uint8_t *buf, uint16_t len,
                          uint32_t timeout_ms)
{
  return uart_write_some(fd, buf, len, timeout_ms, NULL);
}

/* ================================================================== */
/*  DEBUG FUNCTION - USART2 / FTDI                                    */
/* ================================================================== */

static void Debug_Printf(const char *format, ...)
{
  char message[192];
  va_list args;

  va_start(args, format);
  int length = vsnprintf(message, sizeof(message), format, args);
  va_end(args);

  if (length <= 0)
    {
      return;
    }

  if (length >= (int)sizeof(message))
    {
      length = (int)sizeof(message) - 1;
    }

  if (g_fd_usart2 >= 0)
    {
      uart_write_all(g_fd_usart2, (const uint8_t *)message,
                     (uint16_t)length, 100u);
    }
  else
    {
      fwrite(message, 1, (size_t)length, stdout);
      fflush(stdout);
    }
}

/* ================================================================== */
/*  Ring Buffer Helpers                                               */
/* ================================================================== */

static void Camera_ResetParser(void)
{
  jpeg_soi_count         = 0;
  jpeg_eoi_count         = 0;
  jpeg_completed_count   = 0;

  logged_soi_count       = 0;
  logged_eoi_count       = 0;
  logged_completed_count = 0;

  jpeg_previous_byte     = 0;
  jpeg_previous_valid    = 0;
  jpeg_in_frame          = 0;
}

static void OBC_BufferPush(uint8_t data)
{
  uint16_t next_index = (uint16_t)((obc_head + 1u) & OBC_RX_BUFFER_MASK);

  if (next_index != obc_tail)
    {
      obc_rx_buffer[obc_head] = data;
      obc_head = next_index;
    }
  else
    {
      obc_dropped_bytes++;
    }
}

static uint8_t OBC_BufferPop(uint8_t *data)
{
  if (obc_head == obc_tail)
    {
      return 0u;
    }

  *data = obc_rx_buffer[obc_tail];
  obc_tail = (uint16_t)((obc_tail + 1u) & OBC_RX_BUFFER_MASK);
  return 1u;
}

static void Camera_BufferPush(uint8_t data)
{
  uint16_t next_index = (uint16_t)((cam_head + 1u) & CAM_RX_BUFFER_MASK);

  if (next_index != cam_tail)
    {
      cam_rx_buffer[cam_head] = data;
      cam_head = next_index;
    }
  else
    {
      cam_dropped_bytes++;
    }
}

static void EPDM_BufferPush(uint8_t data)
{
  uint16_t next = (uint16_t)((epdm_head + 1u) & EPDM_RX_BUFFER_MASK);
  if (next != epdm_tail)
    {
      epdm_rx_buffer[epdm_head] = data;
      epdm_head = next;
    }
}

static void EPDM_ForwardData(bool force_now)
{
  uint8_t  tx_buf[CAM_TX_CHUNK_SIZE];
  uint16_t rd  = epdm_tail;
  uint16_t hd  = epdm_head;
  uint16_t cnt = 0u;

  if (!force_now && epdm_next_tx_tick != 0u &&
      (int32_t)(get_tick_ms() - epdm_next_tx_tick) < 0)
    {
      return;
    }

  while ((rd != hd) && (cnt < CAM_TX_CHUNK_SIZE))
    {
      tx_buf[cnt++] = epdm_rx_buffer[rd];
      rd = (uint16_t)((rd + 1u) & EPDM_RX_BUFFER_MASK);
    }

  if (cnt > 0u)
    {
      uint16_t sent = 0u;
      int wret = uart_write_some(g_fd_uart7, tx_buf, cnt, CAM_UART_TIMEOUT, &sent);
      if (sent > 0u)
        {
          msn_backup_write(tx_buf, sent);
          uint32_t prev = epdm_forwarded_bytes;
          epdm_tail = (uint16_t)((epdm_tail + sent) & EPDM_RX_BUFFER_MASK);
          epdm_forwarded_bytes += sent;
          if (prev == 0u)
            {
              Debug_Printf("[EPDM] Received data from UART4 & sent first %u B to OBC (UART7)\r\n",
                           (unsigned)sent);
            }
          else if ((epdm_forwarded_bytes / 2048u) > (prev / 2048u))
            {
              Debug_Printf("[EPDM] Received & sent %lu B to OBC (UART7)\r\n",
                           (unsigned long)epdm_forwarded_bytes);
            }
        }
      if (wret == 0)
        {
          epdm_next_tx_tick = get_tick_ms() + EPDM_TX_CHUNK_PACE_MS;
        }
    }
}

/* ================================================================== */
/*  ADCS Sensors: Gyro on SPI4 (CS=PE4) & Mag on SPI1 (CS=PA4)        */
/* ================================================================== */

static void ADCS_SPI_Init(void)
{
  if (adcs_spi_inited)
    {
      return;
    }

  stm32_configgpio(GPIO_ADCS_MAG_CS);
  stm32_gpiowrite(GPIO_ADCS_MAG_CS, true);

  stm32_configgpio(GPIO_ADCS_GYRO_CS);
  stm32_gpiowrite(GPIO_ADCS_GYRO_CS, true);

  g_spi1 = stm32_spibus_initialize(1);
  g_spi4 = stm32_spibus_initialize(4);

  adcs_spi_inited = 1;
}

static void ADCS_Gyro_WriteReg(uint8_t reg, uint8_t val)
{
  uint8_t tx[2] = { (uint8_t)(reg & 0x7Fu), val };
  uint8_t rx[2] = { 0, 0 };

  if (g_spi4 == NULL)
    {
      return;
    }

  SPI_LOCK(g_spi4, true);
  SPI_SETMODE(g_spi4, SPIDEV_MODE0);
  SPI_SETBITS(g_spi4, 8);
  SPI_SETFREQUENCY(g_spi4, ADCS_SPI_FREQ);

  stm32_gpiowrite(GPIO_ADCS_GYRO_CS, false);
  SPI_EXCHANGE(g_spi4, tx, rx, 2u);
  stm32_gpiowrite(GPIO_ADCS_GYRO_CS, true);

  SPI_LOCK(g_spi4, false);
}

static uint8_t ADCS_Gyro_ReadReg(uint8_t reg)
{
  uint8_t tx[2] = { (uint8_t)(reg | 0x80u), 0x00u };
  uint8_t rx[2] = { 0, 0 };

  if (g_spi4 == NULL)
    {
      return 0;
    }

  SPI_LOCK(g_spi4, true);
  SPI_SETMODE(g_spi4, SPIDEV_MODE0);
  SPI_SETBITS(g_spi4, 8);
  SPI_SETFREQUENCY(g_spi4, ADCS_SPI_FREQ);

  stm32_gpiowrite(GPIO_ADCS_GYRO_CS, false);
  SPI_EXCHANGE(g_spi4, tx, rx, 2u);
  stm32_gpiowrite(GPIO_ADCS_GYRO_CS, true);

  SPI_LOCK(g_spi4, false);
  return rx[1];
}

static void ADCS_Gyro_ReadBurst(uint8_t start_reg, uint8_t *buf, uint8_t len)
{
  uint8_t tx[16];
  uint8_t rx[16];

  if (g_spi4 == NULL || len == 0 || len > 15)
    {
      return;
    }

  memset(tx, 0, sizeof(tx));
  memset(rx, 0, sizeof(rx));
  tx[0] = (uint8_t)(start_reg | 0x80u);

  SPI_LOCK(g_spi4, true);
  SPI_SETMODE(g_spi4, SPIDEV_MODE0);
  SPI_SETBITS(g_spi4, 8);
  SPI_SETFREQUENCY(g_spi4, ADCS_SPI_FREQ);

  stm32_gpiowrite(GPIO_ADCS_GYRO_CS, false);
  SPI_EXCHANGE(g_spi4, tx, rx, (size_t)len + 1u);
  stm32_gpiowrite(GPIO_ADCS_GYRO_CS, true);

  SPI_LOCK(g_spi4, false);
  memcpy(buf, &rx[1], len);
}

static void ADCS_Mag_WriteReg(uint8_t reg, uint8_t val)
{
  uint8_t tx[2] = { (uint8_t)(reg & 0x3Fu), val };
  uint8_t rx[2] = { 0, 0 };

  if (g_spi1 == NULL)
    {
      return;
    }

  SPI_LOCK(g_spi1, true);
  SPI_SETMODE(g_spi1, SPIDEV_MODE0);
  SPI_SETBITS(g_spi1, 8);
  SPI_SETFREQUENCY(g_spi1, ADCS_SPI_FREQ);

  stm32_gpiowrite(GPIO_ADCS_MAG_CS, false);
  SPI_EXCHANGE(g_spi1, tx, rx, 2u);
  stm32_gpiowrite(GPIO_ADCS_MAG_CS, true);

  SPI_LOCK(g_spi1, false);
}

static uint8_t ADCS_Mag_ReadReg(uint8_t reg)
{
  uint8_t tx[2] = { (uint8_t)(reg | 0x80u), 0x00u };
  uint8_t rx[2] = { 0, 0 };

  if (g_spi1 == NULL)
    {
      return 0;
    }

  SPI_LOCK(g_spi1, true);
  SPI_SETMODE(g_spi1, SPIDEV_MODE0);
  SPI_SETBITS(g_spi1, 8);
  SPI_SETFREQUENCY(g_spi1, ADCS_SPI_FREQ);

  stm32_gpiowrite(GPIO_ADCS_MAG_CS, false);
  SPI_EXCHANGE(g_spi1, tx, rx, 2u);
  stm32_gpiowrite(GPIO_ADCS_MAG_CS, true);

  SPI_LOCK(g_spi1, false);
  return rx[1];
}

static void ADCS_Mag_ReadBurst(uint8_t start_reg, uint8_t *buf, uint8_t len)
{
  uint8_t tx[16];
  uint8_t rx[16];

  if (g_spi1 == NULL || len == 0 || len > 15)
    {
      return;
    }

  memset(tx, 0, sizeof(tx));
  memset(rx, 0, sizeof(rx));
  tx[0] = (uint8_t)(start_reg | 0x80u);

  SPI_LOCK(g_spi1, true);
  SPI_SETMODE(g_spi1, SPIDEV_MODE0);
  SPI_SETBITS(g_spi1, 8);
  SPI_SETFREQUENCY(g_spi1, ADCS_SPI_FREQ);

  stm32_gpiowrite(GPIO_ADCS_MAG_CS, false);
  SPI_EXCHANGE(g_spi1, tx, rx, (size_t)len + 1u);
  stm32_gpiowrite(GPIO_ADCS_MAG_CS, true);

  SPI_LOCK(g_spi1, false);
  memcpy(buf, &rx[1], len);
}

static void ADCS_ReadSample(int16_t *gx100, int16_t *gy100, int16_t *gz100,
                            int16_t *mx100, int16_t *my100, int16_t *mz100)
{
  const int samples = 4;
  int32_t sum_gx = 0, sum_gy = 0, sum_gz = 0;
  int32_t sum_mx = 0, sum_my = 0, sum_mz = 0;

  for (int i = 0; i < samples; i++)
    {
      uint8_t gbuf[6] = { 0 };
      ADCS_Gyro_ReadBurst(0x43u, gbuf, 6u);
      int16_t raw_x = (int16_t)(((uint16_t)gbuf[0] << 8) | gbuf[1]);
      int16_t raw_y = (int16_t)(((uint16_t)gbuf[2] << 8) | gbuf[3]);
      int16_t raw_z = (int16_t)(((uint16_t)gbuf[4] << 8) | gbuf[5]);

      sum_gx += (raw_x * 100L) / 131L;
      sum_gy += (raw_y * 100L) / 131L;
      sum_gz += (raw_z * 100L) / 131L;

      ADCS_Mag_WriteReg(0x09u, 0x01u);
      usleep(10000u);
      uint8_t mbuf[7] = { 0 };
      ADCS_Mag_ReadBurst(0x00u, mbuf, 7u);

      uint32_t ux = ((uint32_t)mbuf[0] << 10) | ((uint32_t)mbuf[1] << 2) |
                    ((mbuf[6] >> 6) & 0x03u);
      uint32_t uy = ((uint32_t)mbuf[2] << 10) | ((uint32_t)mbuf[3] << 2) |
                    ((mbuf[6] >> 4) & 0x03u);
      uint32_t uz = ((uint32_t)mbuf[4] << 10) | ((uint32_t)mbuf[5] << 2) |
                    ((mbuf[6] >> 2) & 0x03u);

      int32_t sx = (int32_t)ux - 131072L;
      int32_t sy = (int32_t)uy - 131072L;
      int32_t sz = (int32_t)uz - 131072L;

      sum_mx += (sx * 10000L) / 16384L;
      sum_my += (sy * 10000L) / 16384L;
      sum_mz += (sz * 10000L) / 16384L;
    }

  *gx100 = (int16_t)((sum_gx / samples) - g_gyro_bias_x100);
  *gy100 = (int16_t)((sum_gy / samples) - g_gyro_bias_y100);
  *gz100 = (int16_t)((sum_gz / samples) - g_gyro_bias_z100);
  *mx100 = (int16_t)(sum_mx / samples);
  *my100 = (int16_t)(sum_my / samples);
  *mz100 = (int16_t)(sum_mz / samples);
}

/* ================================================================== */
/*  B-dot & EKF + MTQ PWM (PB3 5V EN, PC8/PC9 TIM3, PD10/PD11)        */
/* ================================================================== */

#define STM32_RCC_APB1ENR   (*(volatile uint32_t *)0x40023840u)
#define STM32_TIM3_CR1      (*(volatile uint32_t *)0x40000400u)
#define STM32_TIM3_EGR      (*(volatile uint32_t *)0x40000414u)
#define STM32_TIM3_CCMR2    (*(volatile uint32_t *)0x4000041Cu)
#define STM32_TIM3_CCER     (*(volatile uint32_t *)0x40000420u)
#define STM32_TIM3_CNT      (*(volatile uint32_t *)0x40000424u)
#define STM32_TIM3_PSC      (*(volatile uint32_t *)0x40000428u)
#define STM32_TIM3_ARR      (*(volatile uint32_t *)0x4000042Cu)
#define STM32_TIM3_CCR3     (*(volatile uint32_t *)0x4000043Cu)
#define STM32_TIM3_CCR4     (*(volatile uint32_t *)0x40000440u)

#define ADCS_TIM3_ON_TICKS      1600u  /* 1600 * 0.5 ms = 800.0 ms ON  (80%) */
#define ADCS_TIM3_SETTLE_TICKS  1840u  /* 1600 + 240 (120 ms coil decay)     */
#define ADCS_MAX_SAMPLES        300u
#define ADCS_PKT_SIZE           24u

static uint8_t  g_adcs_ram_buf[ADCS_MAX_SAMPLES * ADCS_PKT_SIZE];
static uint32_t g_adcs_ram_len = 0u;
static bool     g_mtq1_next_pd11 = false;
static bool     g_mtq1_next_pd10 = false;

#define BDOT_KP             5000.0f  /* A*m^2 per (T/s) */
#define BDOT_MAX_MOMENT     0.2f
#define BDOT_MAX_DUTY       100.0f
#define BDOT_ERR_THRESH     0.05f    /* ~2.86 deg/s */

/* MTQ Coil Parameters (3 mm core, 0.15 mm wire, 39 mm length, 3120 turns, 5V, 42 ohm, 100 mA) */
#define MTQ_COIL_TURNS          3120.0f
#define MTQ_COIL_LENGTH_M       0.039f
#define MTQ_COIL_MAX_CURRENT_A  0.100f
#define MTQ_MU0                 1.25663706e-6f
#define MTQ_MAX_FIELD_UT        (MTQ_MU0 * (MTQ_COIL_TURNS / MTQ_COIL_LENGTH_M) * \
                                 MTQ_COIL_MAX_CURRENT_A * 1e6f) /* ~10053.10 uT @ 100% */

struct adcs_ekf_s
{
  float phi_r;
  float theta_r;
  float P[2][2];
  float Q[2];
  float R[3];
};

static struct adcs_ekf_s g_adcs_ekf;
static uint8_t g_mtq1_duty = 0u;
static uint8_t g_mtq2_duty = 0u;
static int8_t  g_mtq1_sign = 0;
static int8_t  g_mtq2_sign = 0;
static bool    g_mtq_active = false;

static void ADCS_MTQ_Init(void)
{
  stm32_configgpio(GPIO_MTQ_EN_5V);
  stm32_configgpio(GPIO_MTQ1_PD11);
  stm32_configgpio(GPIO_MTQ1_PD10);
  stm32_gpiowrite(GPIO_MTQ1_PD11, false);
  stm32_gpiowrite(GPIO_MTQ1_PD10, false);
  stm32_configgpio(GPIO_MTQ2_PC8_PWM);
  stm32_configgpio(GPIO_MTQ2_PC9_PWM);

  /* Enable TIM3 clock (APB1ENR bit 1) and configure CH3(PC8)/CH4(PC9) PWM:
   * TIM3CLK = 84 MHz (2 * PCLK1 @ 42 MHz on STM32F427)
   * PSC = 41999 -> 84 MHz / 42000 = 2000 Hz (0.5 ms per tick)
   * ARR = 1999  -> 2000 Hz / 2000 = 1.000 Hz (1000 ms period)
   * CCR = 1600  -> 800 ms ON / 200 ms OFF (80% duty cycle) */
  STM32_RCC_APB1ENR |= (1u << 1);
  STM32_TIM3_CR1   = 0u;
  STM32_TIM3_PSC   = 41999u;  /* 2 kHz tick (0.5 ms/tick) @ 84 MHz TIM3CLK */
  STM32_TIM3_ARR   = 1999u;   /* Exact 1.000 Hz PWM (1000 ms period) */
  STM32_TIM3_CCMR2 = (6u << 4) | (1u << 3) | (6u << 12) | (1u << 11); /* PWM1 + preload */
  STM32_TIM3_CCR3  = 0u;
  STM32_TIM3_CCR4  = 0u;
  STM32_TIM3_CCER  = (1u << 8) | (1u << 12); /* CC3E + CC4E */
  STM32_TIM3_EGR   = 1u;      /* UG: load PSC/ARR shadow registers immediately */
  STM32_TIM3_CR1   = (1u << 7) | (1u << 0);  /* ARPE + CEN */
}

static void ADCS_MTQ_Set(bool enable, uint8_t d1_pct, uint8_t d2_pct, float w1, float w2)
{
  g_mtq_active = enable;
  if (!enable)
    {
      g_mtq1_duty = 0u;
      g_mtq2_duty = 0u;
      g_mtq1_sign = 0;
      g_mtq2_sign = 0;
      g_mtq1_next_pd11 = false;
      g_mtq1_next_pd10 = false;
      stm32_gpiowrite(GPIO_MTQ1_PD11, false);
      stm32_gpiowrite(GPIO_MTQ1_PD10, false);
      STM32_TIM3_CCR3 = 0u;
      STM32_TIM3_CCR4 = 0u;
      STM32_TIM3_EGR  = 1u;   /* Latch CCR=0 immediately */
      stm32_gpiowrite(GPIO_MTQ_EN_5V, false);
      return;
    }

  stm32_gpiowrite(GPIO_MTQ_EN_5V, true);
  if (d1_pct > 100u) d1_pct = 100u;
  if (d2_pct > 100u) d2_pct = 100u;
  g_mtq1_duty = d1_pct;
  g_mtq2_duty = d2_pct;

  /* Stage MTQ1 (PD11/PD10) and preload MTQ2 (TIM3 CH3/CH4) for exact 1.000 Hz
   * (800.0 ms ON / 200.0 ms OFF). Because TIM3 OC3PE/OC4PE preload is enabled,
   * PC8/PC9 latch atomically at TIM3_CNT wrap 1999 -> 0 without any glitch. */
  if (d1_pct > 0u)
    {
      g_mtq1_sign = (w1 >= 0.0f) ? 1 : -1;
      g_mtq1_next_pd11 = (w1 >= 0.0f);
      g_mtq1_next_pd10 = (w1 < 0.0f);
    }
  else
    {
      g_mtq1_sign = 0;
      g_mtq1_next_pd11 = false;
      g_mtq1_next_pd10 = false;
    }

  uint32_t ccr_2 = (d2_pct > 0u) ? ADCS_TIM3_ON_TICKS : 0u; /* 1600 = 800.0 ms */
  if (d2_pct == 0u)
    {
      g_mtq2_sign = 0;
      STM32_TIM3_CCR3 = 0u;
      STM32_TIM3_CCR4 = 0u;
    }
  else if (w2 >= 0.0f)
    {
      g_mtq2_sign = 1;
      STM32_TIM3_CCR3 = ccr_2;
      STM32_TIM3_CCR4 = 0u;
    }
  else
    {
      g_mtq2_sign = -1;
      STM32_TIM3_CCR3 = 0u;
      STM32_TIM3_CCR4 = ccr_2;
    }
}

static void ADCS_MTQ_StageNextCycle(bool enable, uint8_t d1_pct, uint8_t d2_pct, float w1, float w2)
{
  if (!enable)
    {
      g_mtq_active = false;
      g_mtq1_duty = 0u;
      g_mtq2_duty = 0u;
      g_mtq1_sign = 0;
      g_mtq2_sign = 0;
      g_mtq1_next_pd11 = false;
      g_mtq1_next_pd10 = false;
      STM32_TIM3_CCR3 = 0u;
      STM32_TIM3_CCR4 = 0u;
      return;
    }
  ADCS_MTQ_Set(true, d1_pct, d2_pct, w1, w2);
}

static void ADCS_EKF_Init(struct adcs_ekf_s *ekf)
{
  memset(ekf, 0, sizeof(*ekf));
  ekf->P[0][0] = 0.1f;
  ekf->P[1][1] = 0.1f;
  ekf->Q[0]    = 0.001f;
  ekf->Q[1]    = 0.001f;
  ekf->R[0]    = 0.01f;
  ekf->R[1]    = 0.01f;
  ekf->R[2]    = 0.01f;
}

static void ADCS_EKF_Predict_Bdot(int16_t gx100, int16_t gy100, int16_t gz100,
                                  int16_t mx100, int16_t my100, int16_t mz100)
{
  const float dt = 1.0f;
  float wx = ((float)gx100 / 100.0f) * 0.01745329f;
  float wy = ((float)gy100 / 100.0f) * 0.01745329f;
  float wz = ((float)gz100 / 100.0f) * 0.01745329f;

  float sp = sinf(g_adcs_ekf.phi_r);
  float cp = cosf(g_adcs_ekf.phi_r);
  float tt = tanf(g_adcs_ekf.theta_r);
  g_adcs_ekf.phi_r   += dt * (wx + tt * (wy * sp + wz * cp));
  g_adcs_ekf.theta_r += dt * (wy * cp - wz * sp);

  float bx = ((float)mz100 / 100.0f) * 1e-6f;  /* Tesla */
  float by = ((float)my100 / 100.0f) * 1e-6f;  /* Tesla */
  float bz = -((float)mx100 / 100.0f) * 1e-6f; /* Tesla */

  float dBy_dt = wz * bx - wx * bz;
  float dBz_dt = wx * by - wy * bx;
  float mom_y  = -BDOT_KP * dBy_dt;
  float mom_z  = -BDOT_KP * dBz_dt;

  float dy = fabsf(mom_y / BDOT_MAX_MOMENT) * BDOT_MAX_DUTY;
  float dz = fabsf(mom_z / BDOT_MAX_MOMENT) * BDOT_MAX_DUTY;
  if (dy > BDOT_MAX_DUTY) dy = BDOT_MAX_DUTY;
  if (dz > BDOT_MAX_DUTY) dz = BDOT_MAX_DUTY;

  bool active = (fabsf(wx) > BDOT_ERR_THRESH ||
                 fabsf(wy) > BDOT_ERR_THRESH ||
                 fabsf(wz) > BDOT_ERR_THRESH);
  ADCS_MTQ_StageNextCycle(active, (uint8_t)dy, (uint8_t)dz, wy, wz);
}

static void ADCS_FormatC100_32(char *buf, size_t len, int32_t val100)
{
  long v = (long)val100;
  const char *sign = (v < 0) ? "-" : "";
  if (v < 0)
    {
      v = -v;
    }
  snprintf(buf, len, "%s%ld.%02ld", sign, v / 100L, v % 100L);
}

static void ADCS_FormatC100(char *buf, size_t len, int16_t val100)
{
  ADCS_FormatC100_32(buf, len, (int32_t)val100);
}

static int32_t ADCS_CalcMtqUt100(int8_t sign, uint8_t duty)
{
  float val = (float)sign * ((float)duty / 100.0f) * MTQ_MAX_FIELD_UT * 100.0f;
  return (int32_t)((val >= 0.0f) ? (val + 0.5f) : (val - 0.5f));
}

static void ADCS_LogSample(uint16_t sample, int16_t gx, int16_t gy, int16_t gz,
                           int16_t mx, int16_t my, int16_t mz)
{
  char s_gx[12], s_gy[12], s_gz[12];
  char s_mx[12], s_my[12], s_mz[12];
  char s_mtq1[16], s_mtq2[16];
  int32_t mtq1_ut100 = ADCS_CalcMtqUt100(g_mtq1_sign, g_mtq1_duty);
  int32_t mtq2_ut100 = ADCS_CalcMtqUt100(g_mtq2_sign, g_mtq2_duty);
  ADCS_FormatC100(s_gx, sizeof(s_gx), gx);
  ADCS_FormatC100(s_gy, sizeof(s_gy), gy);
  ADCS_FormatC100(s_gz, sizeof(s_gz), gz);
  ADCS_FormatC100(s_mx, sizeof(s_mx), mx);
  ADCS_FormatC100(s_my, sizeof(s_my), my);
  ADCS_FormatC100(s_mz, sizeof(s_mz), mz);
  ADCS_FormatC100_32(s_mtq1, sizeof(s_mtq1), mtq1_ut100);
  ADCS_FormatC100_32(s_mtq2, sizeof(s_mtq2), mtq2_ut100);

  Debug_Printf("[ADCS] #%u/%u G=%s,%s,%s dps M=%s,%s,%s uT MTQ1=%u%%(%s uT) MTQ2=%u%%(%s uT)\r\n",
               (unsigned)sample, (unsigned)ADCS_DURATION_SAMPLES,
               s_gx, s_gy, s_gz, s_mx, s_my, s_mz,
               (unsigned)g_mtq1_duty, s_mtq1,
               (unsigned)g_mtq2_duty, s_mtq2);
}

static void ADCS_HwInit(uint8_t *gyro_id_out, uint8_t *mag_id_out)
{
  /* First enable 5V PB3 before initializing MTQ, Gyro, and Mag */
  stm32_configgpio(GPIO_MTQ_EN_5V);
  stm32_gpiowrite(GPIO_MTQ_EN_5V, true);
  usleep(20000u);

  ADCS_SPI_Init();
  ADCS_MTQ_Init();
  ADCS_EKF_Init(&g_adcs_ekf);

  ADCS_Gyro_WriteReg(0x6Bu, 0x01u);
  usleep(20000u);
  ADCS_Gyro_WriteReg(0x1Au, 0x03u); /* DLPF ~41 Hz to reduce high-freq noise */
  ADCS_Gyro_WriteReg(0x1Bu, 0x00u); /* +/- 250 dps */
  uint8_t gyro_id = ADCS_Gyro_ReadReg(0x75u);

  uint8_t mag_id = ADCS_Mag_ReadReg(0x2Fu);
  ADCS_Mag_WriteReg(0x09u, 0x08u); /* SET pulse */
  usleep(20000u);

  /* Calibrate stationary gyro zero-rate bias (8 samples) */
  int32_t bx_sum = 0, by_sum = 0, bz_sum = 0;
  for (int i = 0; i < 8; i++)
    {
      uint8_t gbuf[8] = { 0 };
      ADCS_Gyro_ReadBurst(0x41u, gbuf, 8u);
      int16_t rx = (int16_t)(((uint16_t)gbuf[2] << 8) | gbuf[3]);
      int16_t ry = (int16_t)(((uint16_t)gbuf[4] << 8) | gbuf[5]);
      int16_t rz = (int16_t)(((uint16_t)gbuf[6] << 8) | gbuf[7]);
      bx_sum += (rx * 100L) / 131L;
      by_sum += (ry * 100L) / 131L;
      bz_sum += (rz * 100L) / 131L;
      usleep(5000u);
    }
  g_gyro_bias_x100 = (int16_t)(bx_sum / 8);
  g_gyro_bias_y100 = (int16_t)(by_sum / 8);
  g_gyro_bias_z100 = (int16_t)(bz_sum / 8);

  if (gyro_id_out != NULL)
    {
      *gyro_id_out = gyro_id;
    }
  if (mag_id_out != NULL)
    {
      *mag_id_out = mag_id;
    }
}

static uint32_t g_epdm_duration_ms = EPDM_DURATION_MS;
static bool     g_adcs_mtq_mode      = false;
static uint16_t g_adcs_target_samples = ADCS_DURATION_SAMPLES;

static void ADCS_StartMission(bool mtq_mode)
{
  if (adcs_msn_active || epdm_active || cam_active || cam_draining)
    {
      Debug_Printf("[OBC] ADCS command rejected: mission active\r\n");
      return;
    }

  uint8_t gyro_id = 0;
  uint8_t mag_id = 0;
  ADCS_HwInit(&gyro_id, &mag_id);

  g_adcs_mtq_mode = mtq_mode;
  g_adcs_target_samples = mtq_mode ? 300u : ADCS_DURATION_SAMPLES; /* Mode 2 detumbling = 5 min, Mode 1 Gyro+Mag = 1 min */
  Debug_Printf("[ADCS] %s started (%u min @ 1 Hz) | Gyro=0x%02X | Mag=0x%02X\r\n",
               mtq_mode ? "Mode 2 (EKF B-dot + 2 MTQ)" : "Mode 1 (Gyro+Mag only)",
               mtq_mode ? 5u : 1u,
               gyro_id, mag_id);

  static const uint8_t adcs_hdr[4] = { 'A', 'D', 'C', 'S' };
  g_adcs_ram_len = 0u;
  uart_write_all(g_fd_uart7, adcs_hdr, 4u, CAM_UART_TIMEOUT);

  /* Keep PB3 (EN_5V) ON for the mission; start TIM3 at start of 200 ms OFF window
   * (CNT = 1600) so the first sample reads cleanly and MTQs rise at exact CNT = 0. */
  stm32_gpiowrite(GPIO_MTQ1_PD11, false);
  stm32_gpiowrite(GPIO_MTQ1_PD10, false);
  g_mtq1_next_pd11 = false;
  g_mtq1_next_pd10 = false;
  STM32_TIM3_CCR3 = 0u;
  STM32_TIM3_CCR4 = 0u;
  STM32_TIM3_EGR  = 1u;
  STM32_TIM3_CNT  = ADCS_TIM3_ON_TICKS;
  stm32_gpiowrite(GPIO_MTQ_EN_5V, true);

  adcs_debug_only     = 0;
  adcs_msn_active     = 1;
  adcs_sample_count   = 0;
  adcs_sent_bytes     = 4u;
  adcs_mtq_off_phase  = 1u;
  adcs_phase_start_ms = get_tick_ms();
}

/* NSH `start` entry: read and display 1 minute of ADCS data via debug only (no flash/UART7). */
int msn_bus_adcs_debug_run(void)
{
  if (adcs_msn_active || epdm_active || cam_active || cam_draining)
    {
      Debug_Printf("[ADCS] Busy: mission already active\r\n");
      return -1;
    }

  adcs_debug_only = 1;
  adcs_msn_active = 1;

  uint8_t gyro_id = 0;
  uint8_t mag_id = 0;
  ADCS_HwInit(&gyro_id, &mag_id);

  Debug_Printf("[ADCS] Debug read started (1 min @ 1.000 Hz, 800 ms ON / 200 ms OFF, display only) | Gyro=0x%02X | Mag=0x%02X\r\n",
               gyro_id, mag_id);

  stm32_gpiowrite(GPIO_MTQ1_PD11, false);
  stm32_gpiowrite(GPIO_MTQ1_PD10, false);
  STM32_TIM3_CCR3 = 0u;
  STM32_TIM3_CCR4 = 0u;
  STM32_TIM3_EGR  = 1u;
  STM32_TIM3_CNT  = ADCS_TIM3_ON_TICKS;
  stm32_gpiowrite(GPIO_MTQ_EN_5V, true);

  for (uint16_t sample = 1; sample <= ADCS_DURATION_SAMPLES; sample++)
    {
      int16_t gx, gy, gz, mx, my, mz;

      /* Wait for 120 ms coil decay inside 200 ms OFF window (CNT = 1600..1839) */
      while (STM32_TIM3_CNT >= ADCS_TIM3_ON_TICKS && STM32_TIM3_CNT < ADCS_TIM3_SETTLE_TICKS)
        {
          usleep(1000u);
        }

      ADCS_ReadSample(&gx, &gy, &gz, &mx, &my, &mz);
      ADCS_EKF_Predict_Bdot(gx, gy, gz, mx, my, mz);

      /* Wait for exact hardware TIM3 wrap 1999 -> 0 (start of 800.0 ms ON window) */
      while (STM32_TIM3_CNT >= ADCS_TIM3_ON_TICKS)
        {
        }
      stm32_gpiowrite(GPIO_MTQ1_PD11, g_mtq1_next_pd11);
      stm32_gpiowrite(GPIO_MTQ1_PD10, g_mtq1_next_pd10);

      ADCS_LogSample(sample, gx, gy, gz, mx, my, mz);

      /* Hold ON until exact 800.0 ms (TIM3_CNT reaches 1600) */
      while (STM32_TIM3_CNT < ADCS_TIM3_ON_TICKS)
        {
          usleep(1000u);
        }
      stm32_gpiowrite(GPIO_MTQ1_PD11, false);
      stm32_gpiowrite(GPIO_MTQ1_PD10, false);
    }

  ADCS_MTQ_Set(false, 0u, 0u, 0.0f, 0.0f);
  adcs_debug_only = 0;
  adcs_msn_active = 0;
  Debug_Printf("[ADCS] 1-min debug read complete (%u samples, not stored)\r\n",
               (unsigned)ADCS_DURATION_SAMPLES);
  return 0;
}

static void ADCS_Service(void)
{
  if (!adcs_msn_active || adcs_debug_only)
    {
      return;
    }

  uint32_t cnt = STM32_TIM3_CNT;

  if (adcs_mtq_off_phase == 1u)
    {
      /* 20% OFF window (200.0 ms, CNT = 1600..1999): wait 120 ms coil decay */
      if (cnt >= ADCS_TIM3_ON_TICKS && cnt < ADCS_TIM3_SETTLE_TICKS)
        {
          return;
        }

      int16_t gx, gy, gz, mx, my, mz;
      ADCS_ReadSample(&gx, &gy, &gz, &mx, &my, &mz);

      adcs_sample_count++;
      if (g_adcs_mtq_mode)
        {
          ADCS_EKF_Predict_Bdot(gx, gy, gz, mx, my, mz);
        }
      else
        {
          ADCS_MTQ_StageNextCycle(false, 0u, 0u, 0.0f, 0.0f);
        }

      /* Wait for exact hardware TIM3 wrap 1999 -> 0 so MTQ1 (PD11/PD10) and
       * MTQ2 (PC8/PC9 TIM3 preload) both turn ON together at exact t = 0.0 ms. */
      while (STM32_TIM3_CNT >= ADCS_TIM3_ON_TICKS)
        {
        }
      stm32_gpiowrite(GPIO_MTQ1_PD11, g_mtq1_next_pd11);
      stm32_gpiowrite(GPIO_MTQ1_PD10, g_mtq1_next_pd10);
      adcs_mtq_off_phase = 0u;

      uint8_t pkt[ADCS_PKT_SIZE];
      int32_t mtq1_ut100 = ADCS_CalcMtqUt100(g_mtq1_sign, g_mtq1_duty);
      int32_t mtq2_ut100 = ADCS_CalcMtqUt100(g_mtq2_sign, g_mtq2_duty);
      pkt[0]  = (uint8_t)(adcs_sample_count >> 8);
      pkt[1]  = (uint8_t)(adcs_sample_count & 0xFFu);
      pkt[2]  = (uint8_t)((uint16_t)gx >> 8); pkt[3]  = (uint8_t)(gx & 0xFF);
      pkt[4]  = (uint8_t)((uint16_t)gy >> 8); pkt[5]  = (uint8_t)(gy & 0xFF);
      pkt[6]  = (uint8_t)((uint16_t)gz >> 8); pkt[7]  = (uint8_t)(gz & 0xFF);
      pkt[8]  = (uint8_t)((uint16_t)mx >> 8); pkt[9]  = (uint8_t)(mx & 0xFF);
      pkt[10] = (uint8_t)((uint16_t)my >> 8); pkt[11] = (uint8_t)(my & 0xFF);
      pkt[12] = (uint8_t)((uint16_t)mz >> 8); pkt[13] = (uint8_t)(mz & 0xFF);
      pkt[14] = (uint8_t)(((uint32_t)mtq1_ut100 >> 24) & 0xFFu);
      pkt[15] = (uint8_t)(((uint32_t)mtq1_ut100 >> 16) & 0xFFu);
      pkt[16] = (uint8_t)(((uint32_t)mtq1_ut100 >> 8)  & 0xFFu);
      pkt[17] = (uint8_t)((uint32_t)mtq1_ut100 & 0xFFu);
      pkt[18] = (uint8_t)(((uint32_t)mtq2_ut100 >> 24) & 0xFFu);
      pkt[19] = (uint8_t)(((uint32_t)mtq2_ut100 >> 16) & 0xFFu);
      pkt[20] = (uint8_t)(((uint32_t)mtq2_ut100 >> 8)  & 0xFFu);
      pkt[21] = (uint8_t)((uint32_t)mtq2_ut100 & 0xFFu);
      pkt[22] = g_mtq1_duty;
      pkt[23] = g_mtq2_duty;

      if (uart_write_all(g_fd_uart7, pkt, sizeof(pkt), 50u) == 0)
        {
          adcs_sent_bytes += sizeof(pkt);
        }
      /* Buffer backup in RAM so SPI3 LittleFS never stalls the 1.000 Hz MTQ loop */
      if (g_adcs_ram_len + sizeof(pkt) <= sizeof(g_adcs_ram_buf))
        {
          memcpy(&g_adcs_ram_buf[g_adcs_ram_len], pkt, sizeof(pkt));
          g_adcs_ram_len += sizeof(pkt);
        }

      ADCS_LogSample(adcs_sample_count, gx, gy, gz, mx, my, mz);
      return;
    }

  /* 80% ON window (800.0 ms, CNT = 0..1599): TIM3 drops PC8/PC9 automatically at 1600 */
  if (cnt < ADCS_TIM3_ON_TICKS)
    {
      return;
    }

  /* Turn MTQ1 (PD11/PD10) OFF at exact 800.0 ms (TIM3 already dropped MTQ2) */
  stm32_gpiowrite(GPIO_MTQ1_PD11, false);
  stm32_gpiowrite(GPIO_MTQ1_PD10, false);

  if (adcs_sample_count >= g_adcs_target_samples)
    {
      ADCS_MTQ_Set(false, 0u, 0u, 0.0f, 0.0f);
      uart_write_all(g_fd_uart7, k_msn_eoi5, sizeof(k_msn_eoi5), CAM_UART_TIMEOUT);
      /* Flush buffered ADCS backup to SPI3 LittleFS once cleanly after MTQs are OFF */
      static const uint8_t adcs_hdr[4] = { 'A', 'D', 'C', 'S' };
      msn_backup_open(msn_find_fm2_part(0xD4u, g_adcs_mtq_mode ? 0xFCu : 0xF8u), true);
      msn_backup_write(adcs_hdr, 4u);
      if (g_adcs_ram_len > 0u)
        {
          msn_backup_write(g_adcs_ram_buf, g_adcs_ram_len);
        }
      msn_backup_write(k_msn_eoi5, 2u);
      msn_backup_close();
      adcs_sent_bytes += sizeof(k_msn_eoi5);
      adcs_msn_active = 0;
      Debug_Printf("[ADCS] %u-min mission complete (%u samples, %lu B + 5x FF D9, MTQ OFF)\r\n",
                   g_adcs_mtq_mode ? 5u : 1u,
                   (unsigned)adcs_sample_count, (unsigned long)adcs_sent_bytes);
      adcs_state = ADCS_STATE_WAIT_HANDSHAKE;
      handshake_match_idx = 0;
    }
  else
    {
      adcs_mtq_off_phase = 1u;
    }
}

/* ================================================================== */
/*  EPDM Mission Control                                              */
/* ================================================================== */

static void EPDM_StartMission(uint32_t duration_ms)
{
  if (epdm_active || cam_active || cam_draining)
    {
      Debug_Printf("[OBC] EPDM command rejected: mission active\r\n");
      return;
    }

  if (g_fd_uart4 < 0)
    {
      Debug_Printf("[ERROR] UART4 EPDM reception failed\r\n");
      return;
    }

  g_epdm_duration_ms       = (duration_ms > 0u) ? duration_ms : EPDM_DURATION_MS;

  epdm_head                = 0;
  epdm_tail                = 0;
  epdm_hs_done             = 0;
  epdm_start_cmd_pending   = 0;
  epdm_hs_rx_idx           = 0;
  epdm_rx_bytes            = 0;
  epdm_data_rx_bytes       = 0;
  epdm_forwarded_bytes     = 0;
  epdm_next_tx_tick        = 0;
  epdm_last_start_tick     = 0;
  epdm_start_retry_count   = 0;
  epdm_rx_activity_pending = 0;
  epdm_first_byte          = 0;
  epdm_active              = 1;
  epdm_start_tick          = get_tick_ms();
  epdm_last_hs_tick        = epdm_start_tick;

  uart_flush_rx(g_fd_uart4);

  stm32_gpiowrite(GPIO_OCP_EPDM, true);
  stm32_gpiowrite(GPIO_EN_EPDM, true);
  msn_backup_open(msn_find_fm2_part(0xD4u, 0xF7u), true);
  Debug_Printf("[EPDM] PB14 OCP_EPDM = HIGH, PB13 EN_EPDM = HIGH (1-min mission started)\r\n");
}

static void EPDM_StopMission(void)
{
  if (!epdm_active)
    {
      return;
    }

  epdm_active = 0;
  stm32_gpiowrite(GPIO_EN_EPDM, false);
  stm32_gpiowrite(GPIO_OCP_EPDM, false);

  for (int guard = 0; epdm_tail != epdm_head && guard < 128; guard++)
    {
      EPDM_ForwardData(true);
      if (epdm_tail != epdm_head)
        {
          usleep(EPDM_TX_CHUNK_PACE_MS * 1000u);
        }
    }

  if (epdm_forwarded_bytes > 0u)
    {
      uart_write_all(g_fd_uart7, k_msn_eoi5, sizeof(k_msn_eoi5), CAM_UART_TIMEOUT);
      msn_backup_write(k_msn_eoi5, 2u);
      epdm_forwarded_bytes += sizeof(k_msn_eoi5);
    }

  uart_flush_rx(g_fd_uart4);
  msn_backup_close();
  Debug_Printf("[EPDM] 1-min timeout -> PB13 EN_EPDM = LOW, PB14 OCP_EPDM = LOW | Forwarded %lu B (5x FF D9)\r\n",
               (unsigned long)epdm_forwarded_bytes);
  adcs_state = ADCS_STATE_WAIT_HANDSHAKE;
  handshake_match_idx = 0;
}

/* ================================================================== */
/*  Camera Mission Control                                            */
/* ================================================================== */

static uint8_t s_cam_trigger_cmd[3] = { CAM_COMMAND, 0u, 0u };
static uint8_t s_cam_trigger_len    = 1u;
static uint8_t s_cam_fetch_buf[3]   = { 0u, 0u, 0u };
static uint8_t s_cam_fetch_idx      = 0u;

static void Camera_StartCaptureWithCmd(const uint8_t *cmd, uint8_t len)
{
  if (cam_active || cam_draining)
    {
      cam_busy_pending = 1;
      return;
    }

  if (cmd != NULL && len >= 1u && len <= 3u)
    {
      memcpy(s_cam_trigger_cmd, cmd, len);
      s_cam_trigger_len = len;
    }
  else
    {
      s_cam_trigger_cmd[0] = CAM_COMMAND;
      s_cam_trigger_len    = 1u;
    }

  cam_head                = 0;
  cam_tail                = 0;
  cam_received_bytes      = 0;
  cam_dropped_bytes       = 0;
  cam_uart_errors         = 0;
  cam_forwarded_bytes     = 0;

  Camera_ResetParser();

  jpeg_stream_active      = 0;
  jpeg_wait_ff            = 0;
  cam_log_stream_active   = 0;
  cam_log_wait_ca         = 0;
  cam_log_completed       = 0;
  cam_post_log_requested  = 0;
  cam_post_log_tick       = 0;
  s_cam_log_bkp_active    = 0;
  s_cam_log_bkp_cad9      = 0;
  cam_nonimage_bytes      = 0;
  cam_rx_activity_pending = 0;
  cam_first_byte          = 0;
  cam_finish_pending      = 0;
  cam_stop_log_pending    = 0;

  if (g_fd_uart8 < 0)
    {
      cam_active = 0;
      adcs_state = ADCS_STATE_WAIT_HANDSHAKE;
      stm32_gpiowrite(GPIO_EN_CAM, false);
      cam_start_fail_pending = 1;
      return;
    }

  uart_flush_rx(g_fd_uart8);

  cam_active        = 1;
  adcs_state        = ADCS_STATE_CAPTURING;
  cam_trigger_count = 0;
  cam_next_tx_tick  = 0;

  /* Enable camera power (PB12 HIGH triggers OCP of camera board) */
  stm32_gpiowrite(GPIO_EN_CAM, true);
  g_cam_bkp_img = 0u;
  if (s_cam_trigger_cmd[0] == 0xCBu)
    {
      msn_backup_open(msn_find_fm2_part(0xD4u, 0xF1u), true);
    }
  else
    {
      msn_backup_open(msn_find_fm2_part(0xD4u, 0xF5u), true);
    }

  cam_start_tick        = get_tick_ms();
  last_cam_trigger_tick = cam_start_tick;
  last_cam_rx_tick      = cam_start_tick;
  cam_start_log_pending = 1;
}

static void Camera_StartCapture(void)
{
  const uint8_t ca = CAM_COMMAND;
  Camera_StartCaptureWithCmd(&ca, 1u);
}

static void Camera_DeletePayload(void)
{
  if (cam_active || cam_draining || g_fd_uart8 < 0)
    {
      return;
    }

  Debug_Printf("[CAM] Delete stored payload (0xCD) -> powering camera...\r\n");
  stm32_gpiowrite(GPIO_EN_CAM, true);
  usleep(CAM_BOOT_DELAY_MS * 1000u);
  uart_flush_rx(g_fd_uart8);
  const uint8_t cd = 0xCDu;
  uart_write_all(g_fd_uart8, &cd, 1u, 50u);
  usleep(2500000u);
  stm32_gpiowrite(GPIO_EN_CAM, false);
  Debug_Printf("[CAM] Delete stored payload (0xCD) done -> PB12 LOW\r\n");
}

static void Camera_StopCapture(void)
{
  if (!cam_active)
    {
      return;
    }

  cam_active   = 0;
  cam_draining = 1;
  adcs_state   = ADCS_STATE_DRAINING;

  stm32_gpiowrite(GPIO_EN_CAM, false);

  cam_finish_pending   = 1;
  cam_stop_log_pending = 1;
}

/* ================================================================== */
/*  JPEG Marker Parser & Logger                                       */
/* ================================================================== */

static void Camera_ParseByte(uint8_t data)
{
  if (jpeg_previous_valid && jpeg_previous_byte == 0xFFu)
    {
      if (data == 0xD8u)
        {
          jpeg_soi_count++;
          jpeg_in_frame = 1;
        }
      else if (data == 0xD9u)
        {
          jpeg_eoi_count++;
          if (jpeg_in_frame)
            {
              jpeg_completed_count++;
              jpeg_in_frame = 0;
            }
        }
    }

  jpeg_previous_byte  = data;
  jpeg_previous_valid = 1;
}

static void Camera_LogMarkers(void)
{
  while (logged_soi_count < jpeg_soi_count)
    {
      logged_soi_count++;
      Debug_Printf("[JPEG] SOI detected. Marker #%lu\r\n",
                   (unsigned long)logged_soi_count);
    }

  while (logged_eoi_count < jpeg_eoi_count)
    {
      logged_eoi_count++;
      if (logged_completed_count < jpeg_completed_count)
        {
          logged_completed_count++;
          if (logged_completed_count <= CAM_PACKETS_PER_SENSOR)
            {
              Debug_Printf("[RGB] Packet %lu/%u COMPLETED\r\n",
                           (unsigned long)logged_completed_count,
                           CAM_PACKETS_PER_SENSOR);
            }
          else if (logged_completed_count <= CAM_EXPECTED_PACKETS)
            {
              Debug_Printf("[NIR] Packet %lu/%u COMPLETED\r\n",
                           (unsigned long)(logged_completed_count -
                                           CAM_PACKETS_PER_SENSOR),
                           CAM_PACKETS_PER_SENSOR);
            }
          else
            {
              Debug_Printf("[CAM] Additional JPEG frame completed: %lu\r\n",
                           (unsigned long)logged_completed_count);
            }
        }
      else
        {
          Debug_Printf("[JPEG] EOI detected without matching SOI\r\n");
        }
    }
}

static void Camera_ForwardOneChunk(void)
{
  static uint8_t tx_error_reported = 0;
  uint8_t  tx_buffer[CAM_TX_CHUNK_SIZE];
  uint16_t read_index    = cam_tail;
  uint16_t head_snapshot = cam_head;
  uint16_t count              = 0;
  uint8_t  chunk_hit_eoi      = 0;
  uint8_t  chunk_hit_log_eoi  = 0;
  uint8_t  sim_prev      = jpeg_previous_byte;
  uint8_t  sim_prev_ok   = jpeg_previous_valid;
  uint8_t  sim_in_frame  = jpeg_in_frame;

  if (cam_next_tx_tick != 0u &&
      (int32_t)(get_tick_ms() - cam_next_tx_tick) < 0)
    {
      return;
    }

  while ((read_index != head_snapshot) && (count < CAM_TX_CHUNK_SIZE))
    {
      uint8_t b = cam_rx_buffer[read_index];
      tx_buffer[count++] = b;
      read_index = (uint16_t)((read_index + 1u) & CAM_RX_BUFFER_MASK);

      if (sim_prev_ok && sim_prev == 0xCAu && b == 0xD8u && !sim_in_frame)
        {
          if (!s_cam_log_bkp_active)
            {
              s_cam_log_bkp_active = 1u;
              s_cam_log_bkp_cad9   = 0u;
              msn_backup_open(msn_find_fm2_part(0xD4u, 0xF1u), true);
            }
        }
      else if (s_cam_log_bkp_active && sim_prev_ok && sim_prev == 0xCAu && b == 0xD9u)
        {
          s_cam_log_bkp_cad9++;
          s_cam_log_bkp_active = 0u;
          chunk_hit_log_eoi    = 1u;
          /* Do NOT switch away from CAM_LOG here — msn_backup_write() below must
           * write this chunk into CAM_LOG first! Partition switch happens AFTER write. */
          break;
        }
      else if (sim_prev_ok && sim_prev == 0xFFu)
        {
          if (b == 0xD8u)
            {
              if (s_cam_log_bkp_active)
                {
                  s_cam_log_bkp_active = 0u;
                  msn_backup_open(msn_find_fm2_part(0xD4u, 0xF5u), true);
                }
              sim_in_frame = 1;
            }
          else if (b == 0xD9u && sim_in_frame)
            {
              sim_in_frame = 0;
              chunk_hit_eoi = 1;
              break; /* Never coalesce Frame 1 FF D9 and Frame 2 FF D8 in one chunk */
            }
        }
      sim_prev    = b;
      sim_prev_ok = 1;
    }

  if (count == 0u)
    {
      return;
    }

  uint16_t sent = 0u;
  int wret = uart_write_some(g_fd_uart7, tx_buffer, count, CAM_UART_TIMEOUT, &sent);
  if (sent > 0u)
    {
      msn_backup_write(tx_buffer, sent);
      cam_tail = (uint16_t)((cam_tail + sent) & CAM_RX_BUFFER_MASK);
      cam_forwarded_bytes += sent;

      for (uint16_t i = 0; i < sent; i++)
        {
          Camera_ParseByte(tx_buffer[i]);
        }

      tx_error_reported = 0;
    }

  if (wret == 0)
    {
      if (chunk_hit_eoi)
        {
          if (sent == count && g_fd_uart7 >= 0)
            {
              /* Camera chunk ends with 1x FF D9; send 4 more (total 5x FF D9) to OBC */
              uart_write_all(g_fd_uart7, &k_msn_eoi5[2], 8u, CAM_UART_TIMEOUT);
            }
          g_cam_bkp_img++;
          if (g_cam_bkp_img == 1u)
            {
              msn_backup_open(msn_find_fm2_part(0xD4u, 0xF6u), true);
            }
          else
            {
              msn_backup_close();
            }
          cam_next_tx_tick = get_tick_ms() + CAM_INTER_IMAGE_PAUSE_MS;
          Debug_Printf("[CAM] EOI (5x FF D9) forwarded -> pausing %u ms for OBC partition switch\r\n",
                       (unsigned)CAM_INTER_IMAGE_PAUSE_MS);
        }
      else if (chunk_hit_log_eoi)
        {
          if (sent == count && g_fd_uart7 >= 0)
            {
              static const uint8_t k_log_eoi4[8] = { 0xCAu, 0xD9u, 0xCAu, 0xD9u, 0xCAu, 0xD9u, 0xCAu, 0xD9u };
              uart_write_all(g_fd_uart7, k_log_eoi4, 8u, CAM_UART_TIMEOUT);
              msn_backup_write(k_log_eoi4, 8u);
            }
          if (s_cam_trigger_cmd[0] == 0xCBu || g_cam_bkp_img >= 2u)
            {
              msn_backup_close();
              cam_next_tx_tick = get_tick_ms() + CAM_TX_CHUNK_PACE_MS;
            }
          else
            {
              /* Inline log arrived BEFORE RGB: flush CAM_LOG and switch backup to CAM_RGB */
              msn_backup_open(msn_find_fm2_part(0xD4u, 0xF5u), true);
              cam_next_tx_tick = get_tick_ms() + 400u;
            }
          Debug_Printf("[CAM] LOG EOI (5x CA D9) stored to CAM_LOG & forwarded to OBC\r\n");
        }
      else
        {
          cam_next_tx_tick = get_tick_ms() + CAM_TX_CHUNK_PACE_MS;
        }
    }
  else
    {
      if (!tx_error_reported)
        {
          uart7_tx_error_code    = (uint32_t)errno;
          uart7_tx_error_pending = 1;
          tx_error_reported      = 1;
        }
    }

  Camera_LogMarkers();
}

static uint8_t Camera_BufferEmpty(void)
{
  return (cam_head == cam_tail) ? 1u : 0u;
}

/* ================================================================== */
/*  Non-blocking UART RX Drain (mirrors bare-metal RxCpltCallback)    */
/* ================================================================== */

static void drain_uart7_obc(void)
{
  uint8_t buf[64];
  ssize_t n;

  while ((n = read(g_fd_uart7, buf, sizeof(buf))) > 0)
    {
      for (ssize_t i = 0; i < n; i++)
        {
          OBC_BufferPush(buf[i]);
        }
    }
}

static void drain_uart4_epdm(void)
{
  uint8_t buf[128];
  ssize_t n;

  if (!epdm_active || g_fd_uart4 < 0)
    {
      return;
    }

  while ((n = read(g_fd_uart4, buf, sizeof(buf))) > 0)
    {
      for (ssize_t i = 0; i < n; i++)
        {
          uint8_t b = buf[i];

          if (epdm_rx_bytes == 0u)
            {
              epdm_first_byte          = b;
              epdm_rx_activity_pending = 1u;
            }
          epdm_rx_bytes++;

          if (!epdm_hs_done)
            {
              if ((epdm_hs_rx_idx == 0u && b == 'M') ||
                  (epdm_hs_rx_idx == 1u && b == 'S'))
                {
                  epdm_hs_rx_idx++;
                }
              else if (epdm_hs_rx_idx == 2u && b == 'N')
                {
                  epdm_hs_rx_idx         = 0u;
                  epdm_hs_done           = 1u;
                  epdm_start_cmd_pending = 1u;
                }
              else
                {
                  epdm_hs_rx_idx = (b == 'M') ? 1u : 0u;
                }
            }
          else
            {
              epdm_data_rx_bytes++;
              EPDM_BufferPush(b);
            }
        }
    }
}

static void drain_uart8_cam(void)
{
  uint8_t buf[256];
  ssize_t n;

  if (!cam_active || g_fd_uart8 < 0)
    {
      return;
    }

  while ((n = read(g_fd_uart8, buf, sizeof(buf))) > 0)
    {
      last_cam_rx_tick = get_tick_ms();

      for (ssize_t i = 0; i < n; i++)
        {
          uint8_t cam_rx_byte = buf[i];

          if (cam_received_bytes == 0u)
            {
              cam_first_byte          = cam_rx_byte;
              cam_rx_activity_pending = 1;
            }

          cam_received_bytes++;

          if (!jpeg_stream_active && !cam_log_stream_active)
            {
              if (jpeg_wait_ff)
                {
                  if (cam_rx_byte == 0xD8u)
                    {
                      Camera_BufferPush(0xFFu);
                      Camera_BufferPush(0xD8u);
                      jpeg_stream_active = 1;
                      jpeg_wait_ff       = 0;
                    }
                  else if (cam_rx_byte == 0xFFu)
                    {
                      cam_nonimage_bytes++;
                      jpeg_wait_ff = 1;
                    }
                  else if (cam_rx_byte == 0xCAu)
                    {
                      cam_nonimage_bytes++;
                      jpeg_wait_ff    = 0;
                      cam_log_wait_ca = 1;
                    }
                  else
                    {
                      cam_nonimage_bytes += 2u;
                      jpeg_wait_ff = 0;
                    }
                }
              else if (cam_log_wait_ca)
                {
                  if (cam_rx_byte == 0xD8u)
                    {
                      Camera_BufferPush(0xCAu);
                      Camera_BufferPush(0xD8u);
                      cam_log_stream_active = 1;
                      cam_log_wait_ca       = 0;
                    }
                  else if (cam_rx_byte == 0xCAu)
                    {
                      cam_nonimage_bytes++;
                      cam_log_wait_ca = 1;
                    }
                  else if (cam_rx_byte == 0xFFu)
                    {
                      cam_nonimage_bytes++;
                      cam_log_wait_ca = 0;
                      jpeg_wait_ff    = 1;
                    }
                  else
                    {
                      cam_nonimage_bytes += 2u;
                      cam_log_wait_ca = 0;
                    }
                }
              else
                {
                  if (cam_rx_byte == 0xFFu)
                    {
                      jpeg_wait_ff = 1;
                    }
                  else if (cam_rx_byte == 0xCAu)
                    {
                      cam_log_wait_ca = 1;
                    }
                  else
                    {
                      cam_nonimage_bytes++;
                    }
                }
            }
          else if (cam_log_stream_active)
            {
              uint8_t previous_was_ca = cam_log_wait_ca;
              Camera_BufferPush(cam_rx_byte);

              if (previous_was_ca && cam_rx_byte == 0xD9u)
                {
                  cam_log_stream_active = 0;
                  cam_log_wait_ca       = 0;
                  cam_log_completed     = 1;
                }
              else
                {
                  cam_log_wait_ca = (cam_rx_byte == 0xCAu) ? 1u : 0u;
                }
            }
          else
            {
              uint8_t previous_was_ff = jpeg_wait_ff;
              Camera_BufferPush(cam_rx_byte);

              if (previous_was_ff && cam_rx_byte == 0xD9u)
                {
                  jpeg_stream_active = 0;
                  jpeg_wait_ff       = 0;
                }
              else
                {
                  jpeg_wait_ff = (cam_rx_byte == 0xFFu) ? 1u : 0u;
                }
            }
        }
    }
}

/* ================================================================== */
/*  Application Entry Point                                           */
/* ================================================================== */

int main(int argc, FAR char *argv[])
{
  char devpath[16];
  char path_uart7[16] = "none";
  char path_uart8[16] = "none";
  char path_uart4[16] = "none";

  (void)argc;
  (void)argv;
  (void)obc_dropped_bytes;

  /* Configure mission power GPIOs (PB12/PB13/PB14 = LOW) */
  stm32_configgpio(GPIO_EN_CAM);
  stm32_configgpio(GPIO_EN_EPDM);
  stm32_configgpio(GPIO_OCP_EPDM);
  stm32_gpiowrite(GPIO_EN_CAM, false);
  stm32_gpiowrite(GPIO_EN_EPDM, false);
  stm32_gpiowrite(GPIO_OCP_EPDM, false);

  /* Open USART2 debug console unless USART2 is already /dev/console */
#ifndef CONFIG_USART2_SERIAL_CONSOLE
  if (get_stm32_uart_devpath(2, devpath, sizeof(devpath)) == 0)
    {
      g_fd_usart2 = uart_open_raw_115200(devpath);
    }
#endif

  /* Open UART7 (OBC), UART8 (Camera), UART4 (EPDM) */
  if (get_stm32_uart_devpath(7, devpath, sizeof(devpath)) == 0)
    {
      snprintf(path_uart7, sizeof(path_uart7), "%s", devpath);
      g_fd_uart7 = uart_open_raw_115200(devpath);
    }
  if (get_stm32_uart_devpath(8, devpath, sizeof(devpath)) == 0)
    {
      snprintf(path_uart8, sizeof(path_uart8), "%s", devpath);
      g_fd_uart8 = uart_open_raw_115200(devpath);
    }
  if (get_stm32_uart_devpath(4, devpath, sizeof(devpath)) == 0)
    {
      snprintf(path_uart4, sizeof(path_uart4), "%s", devpath);
      g_fd_uart4 = uart_open_raw_115200(devpath);
    }

  Debug_Printf("\r\n");
  Debug_Printf("================================\r\n");
  Debug_Printf("       ADCS CAMERA CONTROLLER   \r\n");
  Debug_Printf("================================\r\n");
  Debug_Printf("[BOOT] STM32F427 initialized\r\n");
  Debug_Printf("[GPIO] PB12 EN_CAM = LOW\r\n");
  Debug_Printf("[UART] UART7(OBC) %s fd=%d | UART8(CAM) %s fd=%d | UART4(EPDM) %s fd=%d\r\n",
               path_uart7, g_fd_uart7,
               path_uart8, g_fd_uart8,
               path_uart4, g_fd_uart4);
  Debug_Printf("[UART] USART2 Debug interface initialized\r\n");

  if (g_fd_uart7 < 0)
    {
      Debug_Printf("[ERROR] UART7 command reception failed\r\n");
      return -1;
    }

  Debug_Printf("[READY] Always waiting for OBC handshake 'MSN' -> command 0xCA\r\n");

  uint32_t last_progress_tick = get_tick_ms();
  uint32_t last_progress_rx   = 0;
  uint32_t last_progress_tx   = 0;

  while (1)
    {
      /* Poll active UARTs briefly to avoid busy-waiting while staying responsive */
      struct pollfd pfds[3];
      nfds_t nfds = 0;

      pfds[nfds].fd      = g_fd_uart7;
      pfds[nfds].events  = POLLIN;
      pfds[nfds].revents = 0;
      nfds++;

      if (cam_active && g_fd_uart8 >= 0)
        {
          pfds[nfds].fd      = g_fd_uart8;
          pfds[nfds].events  = POLLIN;
          pfds[nfds].revents = 0;
          nfds++;
        }

      if (epdm_active && g_fd_uart4 >= 0)
        {
          pfds[nfds].fd      = g_fd_uart4;
          pfds[nfds].events  = POLLIN;
          pfds[nfds].revents = 0;
          nfds++;
        }

      int poll_ms = (cam_active || cam_draining || epdm_active || adcs_msn_active)
                    ? 1 : 10;
      poll(pfds, nfds, poll_ms);

      /* Drain UART RX buffers (mirrors ISR RxCpltCallback) */
      drain_uart7_obc();
      drain_uart4_epdm();
      drain_uart8_cam();

      /* =========================================
       * 0. PROCESS OBC UART7 RING BUFFER
       * ========================================= */
      {
        uint8_t rx_b = 0;
        while (OBC_BufferPop(&rx_b))
          {
            if (cam_active || cam_draining)
              {
                if (rx_b == CAM_COMMAND)
                  {
                    cam_busy_pending = 1;
                  }
                continue;
              }

            if (epdm_active || adcs_msn_active)
              {
                continue;
              }

            if (adcs_state == ADCS_STATE_WAIT_HANDSHAKE)
              {
                if (rx_b == CAM_COMMAND)
                  {
                    handshake_match_idx  = 0;
                    cam_ascii_match_idx  = 0;
                    epdm_ascii_match_idx = 0;
                    adcs_ascii_match_idx = 0;
                    cmd_frame_idx        = 0;
                    Camera_StartCapture();
                    continue;
                  }

                /* Handshake mode: echo back handshake bytes */
                uart_write_all(g_fd_uart7, &rx_b, 1u, 50u);

                if ((handshake_match_idx == 0u && rx_b == 'M') ||
                    (handshake_match_idx == 1u && rx_b == 'S'))
                  {
                    handshake_match_idx++;
                  }
                else if (handshake_match_idx == 2u && rx_b == 'N')
                  {
                    handshake_match_idx  = 0;
                    cam_ascii_match_idx  = 0;
                    epdm_ascii_match_idx = 0;
                    adcs_ascii_match_idx = 0;
                    cmd_frame_idx        = 0;
                    adcs_state           = ADCS_STATE_WAIT_COMMAND;
                    Debug_Printf("[OBC] Handshake 'MSN' OK -> Waiting for command (0xCA / 'CAM' / 13B 0x53)\r\n");
                  }
                else
                  {
                    handshake_match_idx = (rx_b == 'M') ? 1u : 0u;
                  }
              }
            else
              {
                if (cmd_frame_idx > 0u &&
                    (uint32_t)(get_tick_ms() - cmd_frame_last_tick) >= CMD_FRAME_TIMEOUT_MS)
                  {
                    cmd_frame_idx = 0u;
                  }

                if (cmd_frame_idx > 0u)
                  {
                    cmd_frame[cmd_frame_idx++] = rx_b;
                    cmd_frame_last_tick        = get_tick_ms();
                    if (cmd_frame_idx >= CMD_FRAME_LEN)
                      {
                        cmd_frame_idx = 0;
                        uint8_t mcu_id = cmd_frame[1];
                        uint8_t op0    = cmd_frame[2];
                        uint8_t op1    = cmd_frame[3];
                        uint8_t op2    = cmd_frame[4];
                        last_cmd_start_addr = ((uint32_t)cmd_frame[7] << 24) |
                                              ((uint32_t)cmd_frame[8] << 16) |
                                              ((uint32_t)cmd_frame[9] << 8)  |
                                              (uint32_t)cmd_frame[10];
                        last_cmd_num_packets = ((uint16_t)cmd_frame[11] << 8) |
                                               (uint16_t)cmd_frame[12];

                        Debug_Printf("[OBC] 13B CMD: MCU=0x%02X OP=%02X %02X %02X ADDR=0x%08lX PKTS=%u\r\n",
                                     mcu_id, op0, op1, op2,
                                     (unsigned long)last_cmd_start_addr,
                                     (unsigned)last_cmd_num_packets);

                        if (mcu_id == MCU_ID_CAM && op0 == 0xCCu &&
                            (op1 == 0x5Eu || op1 == 0x58u) &&
                            (op2 == 0xBDu || op2 == 0xBCu))
                          {
                            Camera_StartCapture();
                          }
                        else if (mcu_id == MCU_ID_EPDM || mcu_id == 0x07u || mcu_id == 0x08u)
                          {
                            uint32_t dur = (mcu_id == 0x08u) ? 300000u :
                                           (mcu_id == 0x07u) ? 180000u : 60000u;
                            Debug_Printf("[MSN] EPDM mission command accepted (%lu ms)\r\n",
                                         (unsigned long)dur);
                            EPDM_StartMission(dur);
                          }
                        else if (mcu_id == MCU_ID_ADCS || mcu_id == 0x06u)
                          {
                            bool mtq = (mcu_id == 0x06u);
                            Debug_Printf("[MSN] ADCS %s command accepted\r\n",
                                         mtq ? "Mode 2 (MTQ)" : "Mode 1 (Sensor)");
                            ADCS_StartMission(mtq);
                          }
                        else if (op0 == 0xFFu && op1 == 0xBEu && op2 == 0xBBu)
                          {
                            msn_handle_fm2_erase_all();
                          }
                        else if (op0 == 0x1Eu && (op1 == 0xD3u || op1 == 0xD4u))
                          {
                            msn_handle_fm2_erase(op1, op2, cmd_frame);
                          }
                        else if ((op0 == 0x1Cu || op0 == 0xC9u) && op1 == 0xD3u)
                          {
                            msn_handle_fm2_copy(op1, op2);
                          }
                        else if (op0 == 0x1Du && (op1 == 0xD3u || op1 == 0xD4u))
                          {
                            msn_handle_fm2_download(cmd_frame);
                          }
                        else
                          {
                            unknown_command_value   = mcu_id;
                            unknown_command_pending = 1;
                          }
                      }
                  }
                else if (adcs_ascii_match_idx == 3u && (rx_b == 'S' || rx_b == '1' || rx_b == '2'))
                  {
                    bool mtq = (rx_b == '2');
                    adcs_ascii_match_idx = 0;
                    cam_ascii_match_idx  = 0;
                    epdm_ascii_match_idx = 0;
                    handshake_match_idx  = 0;
                    Debug_Printf("[OBC] Command 'ADC%c' RECEIVED\r\n", (char)rx_b);
                    ADCS_StartMission(mtq);
                  }
                else if (handshake_match_idx == 1u && rx_b == 'S')
                  {
                    handshake_match_idx  = 2u;
                    cam_ascii_match_idx  = 0;
                    epdm_ascii_match_idx = 0;
                    adcs_ascii_match_idx = 0;
                  }
                else if (rx_b == CMD_SAT_ID)
                  {
                    cam_ascii_match_idx  = 0;
                    epdm_ascii_match_idx = 0;
                    adcs_ascii_match_idx = 0;
                    handshake_match_idx  = 0;
                    cmd_frame[0]         = rx_b;
                    cmd_frame_idx        = 1;
                    cmd_frame_last_tick  = get_tick_ms();
                  }
                else if (s_cam_fetch_idx > 0u)
                  {
                    s_cam_fetch_buf[s_cam_fetch_idx++] = rx_b;
                    if (s_cam_fetch_idx >= 3u)
                      {
                        s_cam_fetch_idx = 0u;
                        Camera_StartCaptureWithCmd(s_cam_fetch_buf, 3u);
                      }
                  }
                else if (rx_b == CAM_COMMAND || rx_b == 0xCEu || rx_b == 0xCBu)
                  {
                    cam_ascii_match_idx  = 0;
                    epdm_ascii_match_idx = 0;
                    adcs_ascii_match_idx = 0;
                    handshake_match_idx  = 0;
                    Camera_StartCaptureWithCmd(&rx_b, 1u);
                  }
                else if (rx_b == 0xCDu)
                  {
                    cam_ascii_match_idx  = 0;
                    epdm_ascii_match_idx = 0;
                    adcs_ascii_match_idx = 0;
                    handshake_match_idx  = 0;
                    Camera_DeletePayload();
                  }
                else if (rx_b == 0xCCu)
                  {
                    cam_ascii_match_idx  = 0;
                    epdm_ascii_match_idx = 0;
                    adcs_ascii_match_idx = 0;
                    handshake_match_idx  = 0;
                    s_cam_fetch_buf[0]   = rx_b;
                    s_cam_fetch_idx      = 1u;
                  }
                else if (rx_b == EPDM_COMMAND)
                  {
                    cam_ascii_match_idx  = 0;
                    epdm_ascii_match_idx = 0;
                    adcs_ascii_match_idx = 0;
                    handshake_match_idx  = 0;
                    EPDM_StartMission(EPDM_DURATION_MS);
                  }
                else
                  {
                    /* Independent ASCII matchers for CAM, EPDM, ADCS, and MSN */
                    uint8_t matched_cmd = 0;

                    if ((adcs_ascii_match_idx == 0u && rx_b == 'A') ||
                        (adcs_ascii_match_idx == 1u && rx_b == 'D') ||
                        (adcs_ascii_match_idx == 2u && rx_b == 'C'))
                      {
                        adcs_ascii_match_idx++;
                      }
                    else
                      {
                        adcs_ascii_match_idx = (rx_b == 'A') ? 1u : 0u;
                      }

                    if ((epdm_ascii_match_idx == 0u && rx_b == 'E') ||
                        (epdm_ascii_match_idx == 1u && rx_b == 'P') ||
                        (epdm_ascii_match_idx == 2u && rx_b == 'D'))
                      {
                        epdm_ascii_match_idx++;
                      }
                    else if (epdm_ascii_match_idx == 3u &&
                             (rx_b == 'M' || rx_b == '1' || rx_b == '3' || rx_b == '5'))
                      {
                        uint32_t dur = (rx_b == '5') ? 300000u :
                                       (rx_b == '3') ? 180000u : 60000u;
                        epdm_ascii_match_idx = 0;
                        cam_ascii_match_idx  = 0;
                        adcs_ascii_match_idx = 0;
                        handshake_match_idx  = 0;
                        matched_cmd          = 1;
                        Debug_Printf("[OBC] Command 'EPD%c' RECEIVED (%lu ms)\r\n",
                                     (char)rx_b, (unsigned long)dur);
                        EPDM_StartMission(dur);
                      }
                    else
                      {
                        epdm_ascii_match_idx = (rx_b == 'E') ? 1u : 0u;
                      }

                    if (!matched_cmd)
                      {
                        if ((cam_ascii_match_idx == 0u && rx_b == 'C') ||
                            (cam_ascii_match_idx == 1u && rx_b == 'A'))
                          {
                            cam_ascii_match_idx++;
                          }
                        else if (cam_ascii_match_idx == 2u && rx_b == 'M')
                          {
                            cam_ascii_match_idx  = 0;
                            epdm_ascii_match_idx = 0;
                            adcs_ascii_match_idx = 0;
                            handshake_match_idx  = 0;
                            matched_cmd          = 1;
                            Debug_Printf("[OBC] Command 'CAM' RECEIVED\r\n");
                            Camera_StartCapture();
                          }
                        else
                          {
                            cam_ascii_match_idx = (rx_b == 'C') ? 1u : 0u;
                          }
                      }

                    if (!matched_cmd)
                      {
                        if ((handshake_match_idx == 0u && rx_b == 'M') ||
                            (handshake_match_idx == 1u && rx_b == 'S'))
                          {
                            handshake_match_idx++;
                          }
                        else if (handshake_match_idx == 2u && rx_b == 'N')
                          {
                            handshake_match_idx  = 0;
                            cam_ascii_match_idx  = 0;
                            epdm_ascii_match_idx = 0;
                            adcs_ascii_match_idx = 0;
                            uart_write_all(g_fd_uart7, (const uint8_t *)"MSN",
                                           3u, 50u);
                            Debug_Printf("[OBC] Re-handshake 'MSN' OK\r\n");
                          }
                        else
                          {
                            handshake_match_idx = (rx_b == 'M') ? 1u : 0u;
                          }
                      }
                  }
              }
          }
      }

      /* Trigger camera board on UART8 after PB12 power-on, retry if no data yet */
      if (cam_active && (cam_received_bytes == 0u))
        {
          uint32_t now_tick = get_tick_ms();
          uint32_t wait_ms  = (cam_trigger_count == 0u)
                              ? CAM_BOOT_DELAY_MS : CAM_TRIGGER_RETRY_MS;
          if ((uint32_t)(now_tick - last_cam_trigger_tick) >= wait_ms)
            {
              uart_write_all(g_fd_uart8, s_cam_trigger_cmd, s_cam_trigger_len, 50u);
              last_cam_trigger_tick = now_tick;
              cam_trigger_count++;
              Debug_Printf("[CAM] Sent 0x%02X (%uB) trigger to camera (#%lu)\r\n",
                           s_cam_trigger_cmd[0], (unsigned)s_cam_trigger_len,
                           (unsigned long)cam_trigger_count);
            }
        }

      /* =========================================
       * 1. CAMERA START EVENTS
       * ========================================= */
      if (cam_start_log_pending)
        {
          cam_start_log_pending = 0;
          last_progress_tick    = get_tick_ms();
          last_progress_rx      = 0;
          last_progress_tx      = 0;

          Debug_Printf("\r\n");
          Debug_Printf("[OBC] Camera command 0x%02X (%uB) RECEIVED\r\n",
                       s_cam_trigger_cmd[0], (unsigned)s_cam_trigger_len);
          Debug_Printf("[GPIO] PB12 EN_CAM = HIGH\r\n");
          Debug_Printf("[CAM] Camera power enabled\r\n");
          Debug_Printf("[CAM] Capture window = %lu seconds\r\n",
                       (unsigned long)(CAM_CAPTURE_TIME_MS / 1000u));
          Debug_Printf("[CAM] UART8 reception ACTIVE\r\n");
        }

      if (cam_start_fail_pending)
        {
          cam_start_fail_pending = 0;
          Debug_Printf("[ERROR] Could not start UART8 reception\r\n");
          Debug_Printf("[GPIO] Camera disabled for safety\r\n");
        }

      if (cam_busy_pending)
        {
          cam_busy_pending = 0;
          Debug_Printf("[OBC] Camera command rejected: previous capture/drain active\r\n");
        }

      /* =========================================
       * 2. UNKNOWN COMMANDS
       * ========================================= */
      if (unknown_command_pending)
        {
          unknown_command_pending = 0;
          Debug_Printf("[OBC] Unknown command: 0x%02X\r\n",
                       unknown_command_value);
        }

      /* =========================================
       * 3. FIRST CAMERA BYTE DIAGNOSTIC
       * ========================================= */
      if (cam_rx_activity_pending)
        {
          cam_rx_activity_pending = 0;
          Debug_Printf("[UART8] First raw byte received: 0x%02X\r\n",
                       cam_first_byte);
        }

      if (epdm_rx_activity_pending)
        {
          epdm_rx_activity_pending = 0;
          Debug_Printf("[UART4] First raw byte received from EPDM: 0x%02X\r\n",
                       epdm_first_byte);
        }

      /* =========================================
       * 4. PERIODIC PROGRESS DIAGNOSTIC
       * ========================================= */
      if ((uint32_t)(get_tick_ms() - last_progress_tick) >= 1000u)
        {
          last_progress_tick = get_tick_ms();
          if (cam_active)
            {
              uint32_t current_rx = cam_received_bytes;
              uint32_t current_tx = cam_forwarded_bytes;
              if ((current_rx != last_progress_rx) ||
                  (current_tx != last_progress_tx))
                {
                  Debug_Printf("[PROGRESS] RX: %lu B | JPEG forwarded: %lu B | Filtered: %lu B | Dropped: %lu B\r\n",
                               (unsigned long)current_rx,
                               (unsigned long)current_tx,
                               (unsigned long)cam_nonimage_bytes,
                               (unsigned long)cam_dropped_bytes);
                }
              last_progress_rx = current_rx;
              last_progress_tx = current_tx;
            }
        }

      /* =========================================
       * 5. CAMERA TIMEOUT / EARLY COMPLETION
       * ========================================= */
      if (cam_active &&
          (s_cam_trigger_cmd[0] == CAM_COMMAND || s_cam_trigger_cmd[0] == 0xCEu) &&
          (jpeg_completed_count >= CAM_EXPECTED_IMAGES) &&
          !cam_log_completed && !cam_post_log_requested &&
          Camera_BufferEmpty() &&
          ((uint32_t)(get_tick_ms() - last_cam_rx_tick) >= 1500u))
        {
          /* Fallback for CAM_BBM firmware that caches REPORT_TXT at end of capture:
           * fetch 0xCB while PB12 EN_CAM is still HIGH so RAM report is not lost! */
          const uint8_t cb_req = 0xCBu;
          uart_write_all(g_fd_uart8, &cb_req, 1u, 50u);
          cam_post_log_requested = 1u;
          cam_post_log_tick      = get_tick_ms();
          Debug_Printf("[CAM] Post-capture log fetch -> sent 0xCB (PB12 still HIGH)\r\n");
        }

      if (cam_active &&
          (((jpeg_completed_count >= CAM_EXPECTED_IMAGES) &&
            (cam_log_completed ||
             (s_cam_trigger_cmd[0] != CAM_COMMAND && s_cam_trigger_cmd[0] != 0xCEu) ||
             (cam_post_log_requested &&
              ((uint32_t)(get_tick_ms() - cam_post_log_tick) >= 4000u)))) ||
           (s_cam_trigger_cmd[0] == 0xCBu && cam_log_completed)) &&
          Camera_BufferEmpty() &&
          ((uint32_t)(get_tick_ms() - last_cam_rx_tick) >= CAM_POST_IMAGES_IDLE_MS))
        {
          Debug_Printf("[CAM] %s completed -> stopping capture\r\n",
                       (s_cam_trigger_cmd[0] == 0xCBu) ? "Camera LOG" : "JPEG images");
          Camera_StopCapture();
        }
      else if (cam_active &&
               ((uint32_t)(get_tick_ms() - cam_start_tick) >= CAM_CAPTURE_TIME_MS))
        {
          Debug_Printf("[CAM] %lu-second capture timeout\r\n",
                       (unsigned long)(CAM_CAPTURE_TIME_MS / 1000u));
          Camera_StopCapture();
        }

      if (cam_stop_log_pending)
        {
          cam_stop_log_pending = 0;
          Debug_Printf("[GPIO] PB12 EN_CAM = LOW\r\n");
          Debug_Printf("[CAM] Camera reception stopped\r\n");
          Debug_Printf("[CAM] Forwarding buffered data...\r\n");
        }

      /* =========================================
       * 6. UART ERROR REPORTING
       * ========================================= */
      if (uart7_tx_error_pending)
        {
          uart7_tx_error_pending = 0;
          Debug_Printf("[ERROR] UART7 transmission error: 0x%08lX\r\n",
                       (unsigned long)uart7_tx_error_code);
        }

      /* =========================================
       * 7. SERVICE ADCS, EPDM, AND CAMERA STREAM
       * ========================================= */
      ADCS_Service();

      if (epdm_active)
        {
          uint32_t now_epdm = get_tick_ms();
          if (!epdm_hs_done)
            {
              uint32_t wait_hs = (epdm_last_hs_tick == epdm_start_tick)
                                 ? EPDM_BOOT_DELAY_MS : EPDM_HS_RETRY_MS;
              if ((uint32_t)(now_epdm - epdm_last_hs_tick) >= wait_hs)
                {
                  uart_write_all(g_fd_uart4, (const uint8_t *)"MSN", 3u, 50u);
                  epdm_last_hs_tick = now_epdm;
                  Debug_Printf("[EPDM] Sent 'MSN' handshake on UART4 (PA0/PA1)\r\n");
                }
            }
          else
            {
              if (epdm_start_cmd_pending)
                {
                  epdm_start_cmd_pending = 0;
                  epdm_head              = 0;
                  epdm_tail              = 0;
                  epdm_data_rx_bytes     = 0;
                  uart_write_all(g_fd_uart4, (const uint8_t *)"START\r\n",
                                 7u, 50u);
                  epdm_last_start_tick   = now_epdm;
                  epdm_start_retry_count = 1u;
                  Debug_Printf("[EPDM] Handshake 'MSN' OK -> Sent 'START' command on UART4\r\n");
                }
              else if (epdm_data_rx_bytes == 0u &&
                       (uint32_t)(now_epdm - epdm_last_start_tick) >= EPDM_START_RETRY_MS)
                {
                  uart_write_all(g_fd_uart4, (const uint8_t *)"START\r\n",
                                 7u, 50u);
                  epdm_last_start_tick = now_epdm;
                  epdm_start_retry_count++;
                  Debug_Printf("[EPDM] No data yet -> re-sent 'START' on UART4 (#%lu)\r\n",
                               (unsigned long)epdm_start_retry_count);
                }
              EPDM_ForwardData(false);
            }

          if ((uint32_t)(now_epdm - epdm_start_tick) >= g_epdm_duration_ms)
            {
              EPDM_StopMission();
            }
        }

      Camera_ForwardOneChunk();

      /* =========================================
       * 8. FINAL STATISTICS
       * ========================================= */
      if (cam_finish_pending && Camera_BufferEmpty())
        {
          cam_finish_pending = 0;

          Debug_Printf("\r\n");
          Debug_Printf("========== CAMERA SUMMARY ==========\r\n");
          Debug_Printf("[CAM] Total raw bytes received : %lu\r\n",
                       (unsigned long)cam_received_bytes);
          Debug_Printf("[OBC] JPEG bytes forwarded     : %lu\r\n",
                       (unsigned long)cam_forwarded_bytes);
          Debug_Printf("[CAM] Non-JPEG bytes filtered  : %lu\r\n",
                       (unsigned long)cam_nonimage_bytes);
          Debug_Printf("[CAM] Dropped JPEG bytes       : %lu\r\n",
                       (unsigned long)cam_dropped_bytes);
          Debug_Printf("[UART8] UART errors            : %lu\r\n",
                       (unsigned long)cam_uart_errors);
          Debug_Printf("[JPEG] SOI markers             : %lu\r\n",
                       (unsigned long)jpeg_soi_count);
          Debug_Printf("[JPEG] EOI markers             : %lu\r\n",
                       (unsigned long)jpeg_eoi_count);
          Debug_Printf("[JPEG] Completed frames        : %lu\r\n",
                       (unsigned long)jpeg_completed_count);

          if (jpeg_in_frame)
            {
              Debug_Printf("[WARNING] Incomplete JPEG: SOI received without EOI\r\n");
            }
          if (cam_dropped_bytes > 0u)
            {
              Debug_Printf("[WARNING] Camera buffer overflow detected\r\n");
            }
          if (cam_uart_errors > 0u)
            {
              Debug_Printf("[WARNING] UART8 reception errors occurred\r\n");
            }
          if (jpeg_completed_count != CAM_EXPECTED_PACKETS)
            {
              Debug_Printf("[WARNING] Expected %u frames, received %lu\r\n",
                           CAM_EXPECTED_PACKETS,
                           (unsigned long)jpeg_completed_count);
            }

          Debug_Printf("====================================\r\n");

          cam_draining        = 0;
          adcs_state          = ADCS_STATE_WAIT_HANDSHAKE;
          handshake_match_idx = 0;
          Debug_Printf("[READY] Always waiting for OBC handshake 'MSN' -> command 0xCA\r\n");
        }
    }

  return 0;
}

#ifdef CONFIG_SYSTEM_NSH
extern int nsh_consolemain(int argc, FAR char *argv[]);

int msn_boot_main(int argc, FAR char *argv[])
{
  pid_t pid = task_create("MSN_BUS",
                          CONFIG_EXAMPLES_MSN_BUS_PRIORITY,
                          CONFIG_EXAMPLES_MSN_BUS_STACKSIZE,
                          main, NULL);
  if (pid < 0)
    {
      printf("[BOOT] ERROR: failed to start MSN_BUS task: %d\n", errno);
    }
  return nsh_consolemain(argc, argv);
}
#endif
