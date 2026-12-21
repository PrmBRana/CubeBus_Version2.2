/****************************************************************************
 * apps/examples/OBC_main/ring_buffer.c
 *
 * Unified Single Ring Buffer + Semaphore + Single-Active-Mount LittleFS
 * Storage Manager for all 11 MT25Q external flash partitions.
 ****************************************************************************/

#include "ring_buffer.h"

#include <stdio.h>
#include <stdlib.h>
#include <malloc.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <time.h>
#include <semaphore.h>
#include <sys/stat.h>
#include <sys/mount.h>
#include <nuttx/mutex.h>
#include <nuttx/arch.h>

#define OBC_WDT_RST_MAGIC_ADDR  0x20008048UL
#define OBC_WDT_RST_MAGIC_VAL   0x57445452UL /* "WDTR" */

void obc_trigger_wdt_reset(const char *reason)
{
  printf("\n[WDT] CRITICAL: %s -> triggering watchdog reset!\n",
         reason ? reason : "storage fault");
  fflush(stdout);
  *(volatile uint32_t *)OBC_WDT_RST_MAGIC_ADDR = OBC_WDT_RST_MAGIC_VAL;
  for (int i = 0; i < 35; i++)
    {
      usleep(100000);
    }
  up_systemreset();
}

/* ========================================================================= */
/* Partition Table (Matches stm32_boot.c 11 MT25Q MTD Partitions)            */
/* ========================================================================= */

struct storage_part_desc_s
{
  const char *name;
  const char *dev_path;
  const char *mnt_path;
  const char *file_path;
  uint32_t    base_addr;
  uint32_t    max_size;
};

static const struct storage_part_desc_s g_storage_parts[STORAGE_PART_COUNT] =
{
  [STORAGE_PART_HK1]       = { "HK1",       "/dev/hk1",       "/mnt/hk1",       "/mnt/hk1/telemetry.bin",      0x00000000U, 30U * 1024U * 1024U },
  [STORAGE_PART_HK2]       = { "HK2",       "/dev/hk2",       "/mnt/hk2",       "/mnt/hk2/imu.bin",            0x02000000U, 30U * 1024U * 1024U },
  [STORAGE_PART_ADCS]      = { "ADCS",      "/dev/adcs",      "/mnt/adcs",      "/mnt/adcs/adcs.bin",          0x04000000U,  1U * 1024U * 1024U },
  [STORAGE_PART_ADCS_MTQ]  = { "ADCS_MTQ",  "/dev/adcs_mtq",  "/mnt/adcs_mtq",  "/mnt/adcs_mtq/adcs_mtq.bin",  0x04200000U,  5U * 1024U * 1024U },
  [STORAGE_PART_CAM_RGB]   = { "CAM_RGB",   "/dev/cam_rgb",   "/mnt/cam_rgb",   "/mnt/cam_rgb/capture_01.raw", 0x04800000U, 13U * 1024U * 1024U },
  [STORAGE_PART_CAM_NIR]   = { "CAM_NIR",   "/dev/cam_nir",   "/mnt/cam_nir",   "/mnt/cam_nir/capture_02.raw", 0x05600000U, 13U * 1024U * 1024U },
  [STORAGE_PART_CAM_LOG]   = { "CAM_LOG",   "/dev/cam_log",   "/mnt/cam_log",   "/mnt/cam_log/cam_log.bin",    0x06400000U,  3U * 1024U * 1024U },
  [STORAGE_PART_SEEK_PTR]  = { "SEEK_PTR",  "/dev/seek_ptr",  "/mnt/seek_ptr",  "/mnt/seek_ptr/seek.bin",      0x06800000U,  1U * 1024U * 1024U },
  [STORAGE_PART_EPDM]      = { "EPDM",      "/dev/epdm",      "/mnt/epdm",      "/mnt/epdm/epdm.bin",          0x06A00000U,  7U * 1024U * 1024U },
  [STORAGE_PART_DPM]       = { "DPM",       "/dev/dpm",       "/mnt/dpm",       "/mnt/dpm/dpm.bin",            0x07200000U,  7U * 1024U * 1024U },
  [STORAGE_PART_RSV_TABLE] = { "RSV_TABLE", "/dev/rsv_table", "/mnt/rsv_table", "/mnt/rsv_table/rsv.bin",      0x07A00000U,  1U * 1024U * 1024U },
  [STORAGE_PART_IMP_FLAGS] = { "IMP_FLAGS", "/dev/imp_flags", "/mnt/imp_flags", "/mnt/imp_flags/flags.bin",    0x07C00000U,  1U * 1024U * 1024U },
  [STORAGE_PART_PART_SIZE] = { "PART_SIZE", "/dev/part_size", "/mnt/part_size", "/mnt/part_size/size.bin",     0x07E00000U,  1U * 1024U * 1024U },
};

/* ========================================================================= */
/* ONE Unified Ring Buffer + Two Semaphores (Items Ready / Free Slots)       */
/* ========================================================================= */

struct storage_rb_s
{
  struct storage_item_s slots[STORAGE_RB_DEPTH];
  volatile uint32_t     wr_ptr;
  volatile uint32_t     rd_ptr;
  volatile uint32_t     count;
};

static struct storage_rb_s g_storage_rb;
static mutex_t             g_storage_lock      = NXMUTEX_INITIALIZER;
static sem_t               g_storage_items_sem; /* Wakes consumer when data ready */
static sem_t               g_storage_space_sem; /* Backpressure when queue full   */
static bool                g_storage_inited    = false;
static volatile bool       g_consumer_running  = false;

/* Single-active-mount LittleFS state (ONLY 1 partition mounted at a time) */

static mutex_t             g_flash_io_lock     = NXMUTEX_INITIALIZER;
static uint8_t             g_active_part       = STORAGE_PART_NONE;
static int                 g_active_fd         = -1;
static size_t              g_active_written    = 0;
static volatile uint32_t   g_prepare_seq       = 0;
static volatile uint32_t   g_flush_seq         = 0;
static volatile bool       g_consumer_busy     = false;
static volatile long       g_last_align_offset = 0;
static volatile bool       g_hold_mount        = false;
static bool                g_pending_align128  = false;
static off_t               g_pending_existing  = 0;
static size_t              g_last_final_written[STORAGE_PART_COUNT];
static long                g_last_final_filesize[STORAGE_PART_COUNT];
static volatile uint8_t    g_open_fail_streak  = 0;
static time_t              g_last_open_fail_sec = 0;

/* Exported legacy symbols required by apps/include/telemetry_rb.h */

struct telemetry_rb_s g_telemetry_rb;
sem_t                 g_telemetry_sem;

/* ========================================================================= */
/* Internal Single-Mount Flash Helpers (caller holds g_flash_io_lock)        */
/* ========================================================================= */

static void storage_close_and_unmount_locked(void)
{
  if (g_active_fd >= 0)
    {
      fsync(g_active_fd);
      close(g_active_fd);
      g_active_fd = -1;
    }

  if (g_active_part < STORAGE_PART_COUNT)
    {
      const char *mnt = g_storage_parts[g_active_part].mnt_path;
      int last_err = 0;
      bool unmounted = false;
      for (int attempt = 0; attempt < 3; attempt++)
        {
          int uret = umount(mnt);
          if (uret == 0 || errno == ENOENT || errno == EINVAL)
            {
              unmounted = true;
              break;
            }
          last_err = errno;
          printf("[STORAGE] WARN: umount(%s) attempt %d/3 failed (errno=%d)\n",
                 mnt, attempt + 1, last_err);
          if (attempt < 2)
            {
              usleep(20000);
            }
        }
      if (!unmounted)
        {
          printf("[STORAGE] ERROR: umount(%s) failed after 3 attempts (errno=%d) while storing!\n",
                 mnt, last_err);
          obc_trigger_wdt_reset("unmount failed while storing");
        }
      g_active_part = STORAGE_PART_NONE;
      g_active_written = 0;
      g_pending_align128 = false;
      g_pending_existing = 0;
    }
}

static void storage_handle_open_failure_locked(const char *file_path, int err);

static int storage_mount_locked(uint8_t part)
{
  if (part >= STORAGE_PART_COUNT)
    {
      return -EINVAL;
    }

  if (g_active_part == part)
    {
      return 0;
    }

  /* Unmount any previously active partition FIRST so only 1 mount exists in RAM */

  storage_close_and_unmount_locked();

  const struct storage_part_desc_s *p = &g_storage_parts[part];

  /* Do NOT pre-create p->mnt_path with mkdir() before mount(): in NuttX,
   * mounting over an existing pseudodir increments i_crefs twice so umount()
   * never frees the mountpoint inode (~48-56 B leaked per mount/umount).
   * Let mount() create p->mnt_path via inode_reserve() directly. */
  mkdir("/mnt", 0777);

  int ret = -1;
  int last_err = 0;
  for (int attempt = 0; attempt < 3; attempt++)
    {
      ret = mount(p->dev_path, p->mnt_path, "littlefs", 0, "autoformat");
      if (ret == 0 || errno == EBUSY)
        {
          ret = 0;
          break;
        }
      last_err = errno;
      /* Sweep any stale LittleFS mounts left behind and wait briefly before retrying */
      for (uint8_t i = 0; i < STORAGE_PART_COUNT; i++)
        {
          umount(g_storage_parts[i].mnt_path);
        }
      usleep(20000);
    }

  if (ret < 0)
    {
      storage_handle_open_failure_locked(p->dev_path, last_err);
      return -last_err;
    }

  g_active_part = part;
  g_active_written = 0;
  return 0;
}

static void storage_handle_open_failure_locked(const char *file_path, int err)
{
  struct mallinfo mi = mallinfo();
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);

  if (g_open_fail_streak == 0U || (ts.tv_sec - g_last_open_fail_sec) >= 30)
    {
      g_open_fail_streak++;
      g_last_open_fail_sec = ts.tv_sec;
    }

  printf("[STORAGE] ERROR: open/mount %s failed "
         "(errno=%d, free=%d B, largest=%d B, streak=%u/3) - preserving existing data\n",
         file_path, err, mi.fordblks, mi.mxordblk,
         (unsigned)g_open_fail_streak);

  storage_close_and_unmount_locked();

  if (g_open_fail_streak >= 3U)
    {
      obc_trigger_wdt_reset("open failed while storing");
    }
  else
    {
      printf("[STORAGE] WARN: keeping record queued; deferring reset until 3 cycles fail\n");
    }
}

static int storage_open_append_aligned_locked(const struct storage_part_desc_s *p,
                                              bool align128,
                                              long *out_offset)
{
  if (g_active_fd >= 0)
    {
      fsync(g_active_fd);
      close(g_active_fd);
      g_active_fd = -1;
    }

  struct stat st;
  off_t existing_sz = (stat(p->file_path, &st) == 0) ? st.st_size : 0;

  g_active_written = 0;
  int err = 0;
  for (int attempt = 0; attempt < 3; attempt++)
    {
      g_active_fd = open(p->file_path, O_WRONLY | O_CREAT | O_APPEND, 0666);
      if (g_active_fd >= 0)
        {
          break;
        }
      err = errno;
      printf("[STORAGE] WARN: open(%s, APPEND) attempt %d/3 failed (errno=%d)\n",
             p->file_path, attempt + 1, err);
      if (attempt < 2)
        {
          usleep(20000);
        }
    }
  if (g_active_fd < 0)
    {
      storage_handle_open_failure_locked(p->file_path, err);
      return -err;
    }
  g_open_fail_streak = 0;

  /* Defer writing the 128-byte zero-pad until the first real data byte arrives
   * so an empty/timed-out capture NEVER appends blank zero bytes to flash. */
  g_pending_align128 = align128;
  g_pending_existing = existing_sz;

  off_t aligned_sz = existing_sz;
  if (align128 && existing_sz > 0 && (existing_sz % 128) != 0)
    {
      aligned_sz += (off_t)(128U - (uint32_t)(existing_sz % 128));
    }

  if (out_offset != NULL)
    {
      *out_offset = (long)aligned_sz;
    }
  g_last_align_offset = (long)aligned_sz;

  printf("[STORAGE %s] Ready to append -> offset=%ld B (skip=%lu pkts, addr=0x%08lX)\n",
         p->name, (long)aligned_sz,
         (unsigned long)(aligned_sz / 128),
         (unsigned long)(p->base_addr + (uint32_t)aligned_sz));
  return 0;
}

static int storage_write_item_locked(const struct storage_item_s *item)
{
  if (item == NULL)
    {
      return 0;
    }

  /* Flush/unmount sentinel: ALWAYS executed inside the storage daemon's own
   * task context so g_active_fd is closed in the task that opened it! */
  if ((item->flags & STORAGE_FLAG_UNMOUNT) != 0U)
    {
      storage_close_and_unmount_locked();
      g_flush_seq++;
      return 0;
    }

  if (item->part >= STORAGE_PART_COUNT)
    {
      return 0;
    }

  const struct storage_part_desc_s *p = &g_storage_parts[item->part];

  if (storage_mount_locked(item->part) < 0)
    {
      if ((item->flags & STORAGE_FLAG_ALIGN128) != 0U)
        {
          g_prepare_seq++;
        }
      return -EIO;
    }

  /* Start a new 128-byte-aligned capture appended continuously (NEVER erase/truncate).
   * If storage_prepare_partition() already mounted, aligned, and opened this file
   * with 0 bytes written so far, keep it open without re-mounting or re-padding. */

  if ((item->flags & STORAGE_FLAG_ALIGN128) != 0U)
    {
      if (g_active_fd < 0 || g_active_written > 0)
        {
          if (storage_open_append_aligned_locked(p, true, NULL) < 0)
            {
              g_prepare_seq++;
              return -EIO;
            }
        }
      g_prepare_seq++;
    }
  else if (g_active_fd < 0)
    {
      /* Always open in continuous APPEND mode (never truncate/erase existing data) */
      int err = 0;
      g_active_fd = open(p->file_path, O_WRONLY | O_CREAT | O_APPEND, 0666);
      if (g_active_fd < 0)
        {
          err = errno;
        }
      for (int attempt = 0; attempt < 3 && g_active_fd < 0; attempt++)
        {
          if (attempt > 0)
            {
              printf("[STORAGE] WARN: open(%s, APPEND) retry %d/3 (errno=%d)\n",
                     p->file_path, attempt + 1, err);
              storage_close_and_unmount_locked();
              usleep(20000);
              if (storage_mount_locked(item->part) != 0)
                {
                  continue;
                }
            }
          g_active_fd = open(p->file_path, O_WRONLY | O_CREAT | O_APPEND, 0666);
          if (g_active_fd < 0)
            {
              err = errno;
            }
        }
      if (g_active_fd < 0)
        {
          storage_handle_open_failure_locked(p->file_path, err);
          return -err;
        }
      g_open_fail_streak = 0;
    }

  /* Write payload bytes */

  if (item->len > 0 && g_active_fd >= 0)
    {
      /* Write deferred 128-byte alignment pad right before the first real payload byte */
      if (g_pending_align128)
        {
          g_pending_align128 = false;
          if (g_pending_existing > 0)
            {
              uint32_t rem = (uint32_t)(g_pending_existing % 128);
              if (rem != 0U)
                {
                  uint8_t pad[128];
                  uint32_t pad_len = 128U - rem;
                  memset(pad, 0x00, pad_len);
                  size_t pad_done = 0;
                  while (pad_done < pad_len)
                    {
                      ssize_t pw = write(g_active_fd, &pad[pad_done], pad_len - pad_done);
                      if (pw <= 0)
                        {
                          break;
                        }
                      pad_done += (size_t)pw;
                    }
                }
            }
        }

      size_t done = 0;
      int write_retries = 0;
      while (done < item->len)
        {
          ssize_t w = write(g_active_fd, &item->data[done], item->len - done);
          if (w < 0)
            {
              if (errno == EINTR)
                {
                  continue;
                }
              printf("[STORAGE] WARN: write(%s) attempt %d/3 err=%d at %u/%u B\n",
                     p->file_path, write_retries + 1, errno, (unsigned)done, (unsigned)item->len);
              if (write_retries < 2)
                {
                  write_retries++;
                  close(g_active_fd);
                  g_active_fd = -1;
                  usleep(10000);
                  g_active_fd = open(p->file_path, O_WRONLY | O_CREAT | O_APPEND, 0666);
                  if (g_active_fd >= 0)
                    {
                      continue;
                    }
                }
              storage_close_and_unmount_locked();
              obc_trigger_wdt_reset("write failed while storing");
              break;
            }
          if (w == 0)
            {
              break;
            }
          done += (size_t)w;
        }

      if (done > 0)
        {
          g_active_written += done;
          /* Avoid mid-stream console printf during high-speed camera LPUART1 capture */
          if (item->part == STORAGE_PART_ADCS)
            {
              printf("[STORAGE %s] Stored +%u B -> %s (total=%u B)\n",
                     p->name, (unsigned)done, p->file_path, (unsigned)g_active_written);
            }
        }

      if (done < item->len)
        {
          printf("[STORAGE] ERROR: write(%s, %u B) incomplete (%u B written, errno=%d)\n",
                 p->file_path, (unsigned)item->len, (unsigned)done, errno);
        }
    }

  /* Finalize stream: fsync, close, log size, and unmount to free RAM */

  if ((item->flags & STORAGE_FLAG_FINAL) != 0U)
    {
      if (g_active_fd >= 0)
        {
          fsync(g_active_fd);
          close(g_active_fd);
          g_active_fd = -1;
        }

      struct stat st;
      long disk_sz = (stat(p->file_path, &st) == 0) ? (long)st.st_size : -1L;
      g_last_final_written[item->part]  = g_active_written;
      g_last_final_filesize[item->part] = disk_sz;
      if (disk_sz > 0)
        {
          uint32_t next_skip = (uint32_t)(((uint32_t)disk_sz + 127U) / 128U);
          printf("[STORAGE %s] SUCCESSFULLY STORED in external flash -> %s (this=%u B, total file=%ld B, next_skip=%lu, next_addr=0x%08lX)\n",
                 p->name, p->file_path, (unsigned)g_active_written, disk_sz,
                 (unsigned long)next_skip,
                 (unsigned long)(p->base_addr + next_skip * 128U));
        }
      else
        {
          printf("[STORAGE %s] FAILED to store data in external flash -> %s (written=%u B, file size=%ld B)\n",
                 p->name, p->file_path, (unsigned)g_active_written, disk_sz);
        }

      storage_close_and_unmount_locked();
    }

  return 0;
}

/* Peek or pop one item non-blocking (internal helpers) */

static int storage_rb_peek_nowait(struct storage_item_s *out)
{
  nxmutex_lock(&g_storage_lock);
  if (g_storage_rb.count == 0)
    {
      nxmutex_unlock(&g_storage_lock);
      return -1;
    }

  uint32_t slot = g_storage_rb.rd_ptr & (STORAGE_RB_DEPTH - 1U);
  *out = g_storage_rb.slots[slot];
  if (g_consumer_running)
    {
      g_consumer_busy = true;
    }
  nxmutex_unlock(&g_storage_lock);
  return 0;
}

static void storage_rb_consume_nowait(void)
{
  nxmutex_lock(&g_storage_lock);
  if (g_storage_rb.count > 0)
    {
      g_storage_rb.rd_ptr++;
      g_storage_rb.count--;
    }
  nxmutex_unlock(&g_storage_lock);

  sem_post(&g_storage_space_sem);
}

static int storage_rb_pop_nowait(struct storage_item_s *out)
{
  if (storage_rb_peek_nowait(out) < 0)
    {
      return -1;
    }

  storage_rb_consume_nowait();
  return 0;
}

/* ========================================================================= */
/* Unified Ring Buffer Public API                                            */
/* ========================================================================= */

void storage_rb_init(void)
{
  if (!g_storage_inited)
    {
      memset(&g_storage_rb, 0, sizeof(g_storage_rb));
      sem_init(&g_storage_items_sem, 0, 0);
      sem_init(&g_storage_space_sem, 0, STORAGE_RB_DEPTH);
      sem_init(&g_telemetry_sem, 0, 0);
      g_storage_inited = true;
    }
}

int storage_rb_push(storage_part_t part, uint8_t flags,
                    const void *data, uint16_t len)
{
  bool is_unmount = ((flags & STORAGE_FLAG_UNMOUNT) != 0U);
  if ((!is_unmount && part >= STORAGE_PART_COUNT) || len > STORAGE_CHUNK_SIZE)
    {
      return -EINVAL;
    }

  storage_rb_init();

  /* If no background consumer is running and buffer is full, drain 1 slot
   * synchronously so we never block or lose data in standalone mode.
   */
  if (!g_consumer_running)
    {
      if (sem_trywait(&g_storage_space_sem) < 0)
        {
          static struct storage_item_s standalone_tmp;
          if (storage_rb_pop_nowait(&standalone_tmp) == 0)
            {
              nxmutex_lock(&g_flash_io_lock);
              storage_write_item_locked(&standalone_tmp);
              nxmutex_unlock(&g_flash_io_lock);
            }
          if (sem_trywait(&g_storage_space_sem) < 0)
            {
              printf("[STORAGE] WARN: ring buffer full, dropping part=%u len=%u (EAGAIN)\n",
                     (unsigned)part, (unsigned)len);
              return -EAGAIN;
            }
        }
    }
  else
    {
      struct timespec ts;
      clock_gettime(CLOCK_REALTIME, &ts);
      if (g_open_fail_streak == 0U)
        {
          ts.tv_sec += 5;
        }
      if (sem_timedwait(&g_storage_space_sem, &ts) < 0)
        {
          printf("[STORAGE] WARN: ring buffer full, dropping part=%u len=%u (ETIMEDOUT)\n",
                 (unsigned)part, (unsigned)len);
          return -ETIMEDOUT;
        }
    }

  nxmutex_lock(&g_storage_lock);
  uint32_t slot = g_storage_rb.wr_ptr & (STORAGE_RB_DEPTH - 1U);
  g_storage_rb.slots[slot].part  = (uint8_t)part;
  g_storage_rb.slots[slot].flags = flags;
  g_storage_rb.slots[slot].len   = len;
  if (len > 0 && data != NULL)
    {
      memcpy(g_storage_rb.slots[slot].data, data, len);
    }
  g_storage_rb.wr_ptr++;
  g_storage_rb.count++;
  nxmutex_unlock(&g_storage_lock);

  /* Notify single storage consumer via semaphore */

  sem_post(&g_storage_items_sem);
  return 0;
}

int storage_rb_count(void)
{
  if (!g_storage_inited)
    {
      return 0;
    }

  nxmutex_lock(&g_storage_lock);
  int n = (int)g_storage_rb.count;
  nxmutex_unlock(&g_storage_lock);
  return n;
}

int storage_prepare_partition(storage_part_t part, bool align128,
                              long *out_offset)
{
  if (part >= STORAGE_PART_COUNT)
    {
      return -EINVAL;
    }

  storage_rb_init();

  /* Always delegate LittleFS mount/align to the dedicated storage daemon task
   * so caller tasks with large local buffers (e.g. obc_main camera capture)
   * NEVER run LittleFS mount() on their own stack! */
  if (g_consumer_running)
    {
      uint32_t target_seq = g_prepare_seq + 1U;
      uint8_t flags = align128 ? STORAGE_FLAG_ALIGN128 : STORAGE_FLAG_APPEND;
      int ret = storage_rb_push(part, flags, NULL, 0);
      if (ret < 0)
        {
          return ret;
        }

      int retries = 5000; /* up to 10 seconds (2 ms poll) for daemon to flush prior part & mount */
      while (retries-- > 0)
        {
          if (align128)
            {
              if (g_prepare_seq >= target_seq && storage_rb_count() == 0 && !g_consumer_busy)
                {
                  break;
                }
            }
          else if (storage_rb_count() == 0 && !g_consumer_busy &&
                   g_active_part == (uint8_t)part)
            {
              break;
            }
          usleep(2000);
        }

      if (out_offset != NULL)
        {
          *out_offset = g_last_align_offset;
        }
      return (g_active_part == (uint8_t)part && g_active_fd >= 0) ? 0 : -EIO;
    }

  /* Standalone fallback (only when storage daemon is not running) */
  struct storage_item_s item;
  nxmutex_lock(&g_flash_io_lock);
  while (storage_rb_pop_nowait(&item) == 0)
    {
      storage_write_item_locked(&item);
    }
  int ret = storage_mount_locked(part);
  if (ret == 0)
    {
      ret = storage_open_append_aligned_locked(&g_storage_parts[part], align128, out_offset);
    }
  nxmutex_unlock(&g_flash_io_lock);
  return ret;
}

void storage_set_hold_mount(bool hold)
{
  g_hold_mount = hold;
}

storage_part_t storage_get_active_part(void)
{
  return (storage_part_t)g_active_part;
}

void storage_reset_last_final_stats(storage_part_t part)
{
  if (part < STORAGE_PART_COUNT)
    {
      g_last_final_written[part]  = 0;
      g_last_final_filesize[part] = -1L;
    }
}

size_t storage_get_last_final_written(storage_part_t part)
{
  return (part < STORAGE_PART_COUNT) ? g_last_final_written[part] : 0;
}

long storage_get_last_final_filesize(storage_part_t part)
{
  return (part < STORAGE_PART_COUNT) ? g_last_final_filesize[part] : -1L;
}

void storage_rb_flush(void)
{
  storage_rb_init();

  if (g_consumer_running)
    {
      /* Always delegate close(g_active_fd) + umount() to the dedicated littlefs
       * daemon (PID 4) via the FIFO ring buffer so:
       *   1. Every prior queued item is written before closing/unmounting.
       *   2. close(g_active_fd) executes in PID 4's FD table (never obc_main's),
       *      preventing leaked FDs and EBUSY umount failures on CAM_RGB/CAM_NIR! */
      if (g_open_fail_streak > 0U && storage_rb_count() > 0)
        {
          printf("[STORAGE] WARN: flush skipped, %d item(s) still queued\n",
                 storage_rb_count());
          return;
        }

      uint32_t target_seq = g_flush_seq + 1U;
      if (storage_rb_push(STORAGE_PART_NONE, STORAGE_FLAG_UNMOUNT, NULL, 0) == 0)
        {
          int retries = 5000; /* up to 10 seconds (2 ms poll) */
          while (retries-- > 0)
            {
              if ((g_flush_seq >= target_seq &&
                   storage_rb_count() == 0 &&
                   !g_consumer_busy) ||
                  (g_open_fail_streak > 0U && !g_consumer_busy))
                {
                  break;
                }
              usleep(2000);
            }
        }
      else
        {
          /* Queue push timed out; still wait for daemon to drain */
          sem_post(&g_storage_items_sem);
          int retries = 1000;
          while ((storage_rb_count() > 0 || g_consumer_busy) && retries-- > 0)
            {
              usleep(10000);
            }
        }
      return;
    }

  /* Standalone mode (no daemon running): drain queue and unmount synchronously */
  struct storage_item_s item;
  nxmutex_lock(&g_flash_io_lock);
  while (storage_rb_pop_nowait(&item) == 0)
    {
      storage_write_item_locked(&item);
    }
  storage_close_and_unmount_locked();
  nxmutex_unlock(&g_flash_io_lock);
}

int storage_consumer_run(void)
{
  struct storage_item_s item;

  storage_rb_init();
  g_consumer_running = true;

  printf("\n=======================================================\n");
  printf("  [STORAGE DAEMON] Unified Ring Buffer Consumer Active\n");
  printf("  Buffer : %d slots x %d B (%d B RAM)\n",
         STORAGE_RB_DEPTH, STORAGE_CHUNK_SIZE,
         STORAGE_RB_DEPTH * STORAGE_CHUNK_SIZE);
  printf("  Policy : Single active LittleFS mount (all 11 parts)\n");
  printf("=======================================================\n");

  for (;;)
    {
      /* Sleep on semaphore (0% CPU). If idle for 5 seconds (longer than the
       * 4 s EPDM silence timeout), unmount active partition so heap stays free.
       */
      struct timespec ts;
      clock_gettime(CLOCK_REALTIME, &ts);
      ts.tv_sec += 5;

      int wret = sem_timedwait(&g_storage_items_sem, &ts);
      if (wret < 0 && errno == ETIMEDOUT && storage_rb_count() == 0)
        {
          /* Do NOT unmount a pre-mounted partition while a capture (Camera/EPDM/ADCS)
           * is actively waiting for UART data (camera boot takes ~8 seconds!). */
          if (!g_hold_mount && storage_rb_count() == 0)
            {
              nxmutex_lock(&g_flash_io_lock);
              if (g_active_part != STORAGE_PART_NONE)
                {
                  storage_close_and_unmount_locked();
                }
              nxmutex_unlock(&g_flash_io_lock);
            }
          continue;
        }

      /* Drain all queued items (keep failed item queued for next cycle) */

      while (storage_rb_peek_nowait(&item) == 0)
        {
          nxmutex_lock(&g_flash_io_lock);
          int wstatus = storage_write_item_locked(&item);
          nxmutex_unlock(&g_flash_io_lock);
          g_consumer_busy = false;
          if (wstatus < 0)
            {
              break;
            }
          storage_rb_consume_nowait();
        }
    }

  g_consumer_running = false;
  return 0;
}

int storage_daemon_main(int argc, char *argv[])
{
  (void)argc;
  (void)argv;
  return storage_consumer_run();
}

/* ========================================================================= */
/* Legacy Camera Ring Buffer Wrappers -> Unified Ring Buffer                 */
/* ========================================================================= */

void rb_init(void)
{
  storage_rb_init();
}

int rb_write(const struct image_chunk_s *c)
{
  if (c == NULL)
    {
      return -1;
    }

  storage_part_t part = (c->frame_id == 3) ? STORAGE_PART_CAM_LOG
                      : (c->frame_id == 2) ? STORAGE_PART_CAM_NIR
                                           : STORAGE_PART_CAM_RGB;
  uint8_t flags = STORAGE_FLAG_APPEND;
  uint16_t len  = c->len;

  if (c->is_meta)
    {
      /* Metadata marker signals start of a new image appended on a 128B boundary */
      flags |= STORAGE_FLAG_ALIGN128;
      len    = 0;
    }

  if (c->is_last)
    {
      flags |= STORAGE_FLAG_FINAL;
    }

  return (storage_rb_push(part, flags, c->data, len) == 0) ? 0 : -1;
}

int rb_read(struct image_chunk_s *c)
{
  (void)c;
  return -1; /* Drained directly by unified storage consumer */
}

int rb_count(void)
{
  return storage_rb_count();
}

int rb_full(void)
{
  return (storage_rb_count() >= STORAGE_RB_DEPTH) ? 1 : 0;
}

int rb_empty(void)
{
  return (storage_rb_count() == 0) ? 1 : 0;
}

int ensure_camera_partition_mounted(void)
{
  /* Partitions are mounted on demand (1 at a time) to preserve SRAM */
  return 0;
}

void unmount_camera_partitions(void)
{
  storage_rb_flush();
  umount("/mnt/cam_rgb");
  umount("/mnt/cam_nir");
}

void cam_rb_drain_to_flash(void)
{
  storage_rb_flush();
}

void cam_rb_close_all_files(void)
{
  storage_rb_flush();
}

/* ========================================================================= */
/* Legacy HK Telemetry Wrappers -> Unified Ring Buffer (HK1 + HK2)           */
/* ========================================================================= */

static struct adc1_packet_s g_cached_adc1;
static bool                 g_have_adc1    = false;
static uint32_t             g_hk_flash_seq = 0;

static uint16_t hk_flash_crc16(const uint8_t *buf, uint16_t len)
{
  uint16_t crc = 0xFFFFU;
  for (uint16_t i = 0; i < len; i++)
    {
      crc ^= ((uint16_t)buf[i] << 8);
      for (uint8_t b = 0; b < 8; b++)
        {
          crc = (crc & 0x8000U) ? ((crc << 1) ^ 0x1021U) : (crc << 1);
        }
    }
  return crc;
}

void telemetry_rb_init(void)
{
  storage_rb_init();
}

int telemetry_rb_write(const struct telemetry_envelope_s *data)
{
  if (data == NULL)
    {
      return -1;
    }

  storage_rb_init();

  if (data->footer == TELEM_FOOTER_ADC1)
    {
      g_cached_adc1 = data->pkt.adc1;
      g_have_adc1   = true;
      return 0;
    }

  if (data->footer == TELEM_FOOTER_ADC2)
    {
      uint8_t hk128[128];
      memset(hk128, 0, sizeof(hk128));

      if (g_have_adc1)
        {
          memcpy(&hk128[0], g_cached_adc1.data, 32);
        }
      hk128[32] = 0x55;
      hk128[33] = 0xAA;

      memcpy(&hk128[34], data->pkt.adc2.data, 24);
      memcpy(&hk128[58], &data->pkt.adc2.gyro_x, 12);
      hk128[70] = 0x66;
      hk128[71] = 0xBB;

      g_hk_flash_seq++;
      struct timespec ts;
      clock_gettime(CLOCK_MONOTONIC, &ts);
      uint32_t now_ms = (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);

      memcpy(&hk128[72], &g_hk_flash_seq, 4);
      memcpy(&hk128[76], &now_ms, 4);

      uint16_t crc = hk_flash_crc16(hk128, 124);
      hk128[124] = (uint8_t)(crc & 0xFF);
      hk128[125] = (uint8_t)(crc >> 8);
      hk128[126] = 0xAA;
      hk128[127] = 0xCC;

      /* Push HK1 record into unified ring buffer */
      storage_rb_push(STORAGE_PART_HK1, STORAGE_FLAG_APPEND | STORAGE_FLAG_FINAL,
                      hk128, sizeof(hk128));

      /* Pack and push HK2 (Mag & Gyro) record into unified ring buffer */
      uint8_t hk2_128[128];
      memset(hk2_128, 0, sizeof(hk2_128));
      memcpy(&hk2_128[0], &data->pkt.adc2.gyro_x, 12);
      hk2_128[70] = 0x66;
      hk2_128[71] = 0xBB;
      memcpy(&hk2_128[72], &g_hk_flash_seq, 4);
      memcpy(&hk2_128[76], &now_ms, 4);

      uint16_t crc2 = hk_flash_crc16(hk2_128, 124);
      hk2_128[124] = (uint8_t)(crc2 & 0xFF);
      hk2_128[125] = (uint8_t)(crc2 >> 8);
      hk2_128[126] = 0xAA;
      hk2_128[127] = 0xCC;

      storage_rb_push(STORAGE_PART_HK2, STORAGE_FLAG_APPEND | STORAGE_FLAG_FINAL,
                      hk2_128, sizeof(hk2_128));
      return 0;
    }

  return -1;
}

int telemetry_rb_read(struct telemetry_envelope_s *data)
{
  (void)data;
  return -1; /* Drained directly by unified storage consumer */
}

int telemetry_rb_count(void)
{
  return storage_rb_count();
}

int ensure_hk_partition_mounted(void)
{
  /* Partitions are mounted on demand (1 at a time) to preserve SRAM */
  return 0;
}

void hk_rb_drain_to_flash(void)
{
  storage_rb_flush();
}
