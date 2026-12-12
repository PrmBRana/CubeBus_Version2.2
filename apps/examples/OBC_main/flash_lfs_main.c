/****************************************************************************
 * apps/examples/OBC_main/flash_lfs_main.c
 *
 * NSH built-in utility to inspect/read and erase all 11 external LittleFS
 * flash partitions on both OBC (FM-1) and ADCS (FM-2).
 *
 * Usage:
 *   flash_lfs list
 *   flash_lfs read  <part|all> [max_bytes]
 *   flash_lfs erase <part|all>
 ****************************************************************************/

#include <nuttx/config.h>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef CONFIG_EXAMPLES_OBC_MAIN
#  include "ring_buffer.h"
#endif

struct lfs_part_info_s
{
  const char *name;
  const char *dev;
  const char *mnt;
};

static const struct lfs_part_info_s g_lfs_parts[] =
{
  { "hk1",       "/dev/hk1",       "/mnt/hk1"       },
  { "hk2",       "/dev/hk2",       "/mnt/hk2"       },
  { "adcs",      "/dev/adcs",      "/mnt/adcs"      },
  { "adcs_mtq",  "/dev/adcs_mtq",  "/mnt/adcs_mtq"  },
  { "cam_rgb",   "/dev/cam_rgb",   "/mnt/cam_rgb"   },
  { "cam_nir",   "/dev/cam_nir",   "/mnt/cam_nir"   },
  { "cam_log",   "/dev/cam_log",   "/mnt/cam_log"   },
  { "seek_ptr",  "/dev/seek_ptr",  "/mnt/seek_ptr"  },
  { "epdm",      "/dev/epdm",      "/mnt/epdm"      },
  { "dpm",       "/dev/dpm",       "/mnt/dpm"       },
  { "rsv_table", "/dev/rsv_table", "/mnt/rsv_table" },
  { "imp_flags", "/dev/imp_flags", "/mnt/imp_flags" },
  { "part_size", "/dev/part_size", "/mnt/part_size" },
};

#define NUM_LFS_PARTS (sizeof(g_lfs_parts) / sizeof(g_lfs_parts[0]))

static void print_usage(void)
{
  printf("Usage:\n");
  printf("  littlefs list\n");
  printf("  littlefs read  <part|all> [max_bytes]\n");
  printf("  littlefs clean <part|all>\n");
  printf("Partitions: hk1 hk2 adcs cam_rgb cam_nir epdm dpm rsv_table imp_flags part_size seek_ptr\n");
}

static void dump_file_contents(const char *path, size_t max_bytes)
{
  struct stat st;
  if (stat(path, &st) < 0)
    {
      printf("    %s (stat failed errno=%d)\n", path, errno);
      return;
    }

  printf("    %s (%lu B):\n", path, (unsigned long)st.st_size);
  if (st.st_size == 0)
    {
      return;
    }

  int fd = open(path, O_RDONLY);
  if (fd < 0)
    {
      printf("      open failed (errno=%d)\n", errno);
      return;
    }

  uint8_t buf[16];
  size_t limit = (max_bytes == 0 || (size_t)st.st_size < max_bytes)
                 ? (size_t)st.st_size : max_bytes;
  size_t off = 0;

  while (off < limit)
    {
      size_t want = limit - off;
      if (want > sizeof(buf))
        {
          want = sizeof(buf);
        }

      ssize_t rd = read(fd, buf, want);
      if (rd <= 0)
        {
          break;
        }

      printf("      %06lX: ", (unsigned long)off);
      for (ssize_t i = 0; i < 16; i++)
        {
          if (i < rd)
            {
              printf("%02X ", buf[i]);
            }
          else
            {
              printf("   ");
            }
        }
      printf("|");
      for (ssize_t i = 0; i < rd; i++)
        {
          char c = (char)buf[i];
          printf("%c", (c >= 32 && c <= 126) ? c : '.');
        }
      printf("|\n");
      off += (size_t)rd;
    }

  if ((size_t)st.st_size > limit)
    {
      printf("      ... (%lu more bytes; pass 0 for full dump)\n",
             (unsigned long)((size_t)st.st_size - limit));
    }

  close(fd);
}

static int lfs_read_one(const struct lfs_part_info_s *p, size_t max_bytes)
{
  struct stat st;
  mkdir("/mnt", 0777);
  if (stat(p->mnt, &st) != 0)
    {
      mkdir(p->mnt, 0777);
    }

  bool mounted_here = false;
  if (mount(p->dev, p->mnt, "littlefs", 0, NULL) == 0)
    {
      mounted_here = true;
    }
  else if (errno != EBUSY)
    {
      printf("[LFS] %-9s (%s): not formatted / mount failed (errno=%d)\n",
             p->name, p->dev, errno);
      return -1;
    }

  printf("[LFS] %-9s (%s -> %s):\n", p->name, p->dev, p->mnt);

  DIR *dir = opendir(p->mnt);
  if (dir == NULL)
    {
      printf("  opendir(%s) failed (errno=%d)\n", p->mnt, errno);
    }
  else
    {
      int files = 0;
      struct dirent *de;
      char fpath[96];
      while ((de = readdir(dir)) != NULL)
        {
          if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0)
            {
              continue;
            }
          snprintf(fpath, sizeof(fpath), "%s/%s", p->mnt, de->d_name);
          dump_file_contents(fpath, max_bytes);
          files++;
        }
      closedir(dir);
      if (files == 0)
        {
          printf("  (empty)\n");
        }
    }

  if (mounted_here)
    {
      umount(p->mnt);
    }
  return 0;
}

static int lfs_erase_one(const struct lfs_part_info_s *p)
{
  struct stat st;
  mkdir("/mnt", 0777);
  if (stat(p->mnt, &st) != 0)
    {
      mkdir(p->mnt, 0777);
    }

  umount(p->mnt);
  int ret = mount(p->dev, p->mnt, "littlefs", 0, "forceformat");
  if (ret == 0)
    {
      umount(p->mnt);
      printf("[LFS] ERASED %-9s (%s)\n", p->name, p->dev);
      return 0;
    }

  printf("[LFS] ERASE FAILED %-9s (%s, errno=%d)\n", p->name, p->dev, errno);
  return -1;
}

int main(int argc, FAR char *argv[])
{
  if (argc < 2)
    {
      print_usage();
      return 0;
    }

  if (strcmp(argv[1], "list") == 0)
    {
      printf("External LittleFS Partitions (%u):\n", (unsigned)NUM_LFS_PARTS);
      for (size_t i = 0; i < NUM_LFS_PARTS; i++)
        {
          printf("  %-10s  dev=%-15s  mnt=%s\n",
                 g_lfs_parts[i].name, g_lfs_parts[i].dev, g_lfs_parts[i].mnt);
        }
      return 0;
    }

  bool is_read  = (strcmp(argv[1], "read") == 0);
  bool is_erase = (strcmp(argv[1], "clean") == 0 || strcmp(argv[1], "erase") == 0);
  if ((!is_read && !is_erase) || argc < 3)
    {
      print_usage();
      return -1;
    }

  size_t max_bytes = 256;
  if (is_read && argc >= 4)
    {
      max_bytes = (size_t)strtoul(argv[3], NULL, 0);
    }

#ifdef CONFIG_EXAMPLES_OBC_MAIN
  storage_rb_flush();
#endif

  if (strcmp(argv[2], "all") == 0)
    {
      for (size_t i = 0; i < NUM_LFS_PARTS; i++)
        {
          if (is_read)
            {
              lfs_read_one(&g_lfs_parts[i], max_bytes);
            }
          else
            {
              lfs_erase_one(&g_lfs_parts[i]);
            }
        }
      return 0;
    }

  for (size_t i = 0; i < NUM_LFS_PARTS; i++)
    {
      if (strcmp(argv[2], g_lfs_parts[i].name) == 0)
        {
          return is_read ? lfs_read_one(&g_lfs_parts[i], max_bytes)
                         : lfs_erase_one(&g_lfs_parts[i]);
        }
    }

  printf("Unknown partition: %s\n", argv[2]);
  print_usage();
  return -1;
}
