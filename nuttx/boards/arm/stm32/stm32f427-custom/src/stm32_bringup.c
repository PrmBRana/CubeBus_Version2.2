/****************************************************************************
 * boards/arm/stm32/stm32f427-custom/src/stm32_bringup.c
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Licensed to the Apache Software Foundation (ASF) under one or more
 * contributor license agreements.  See the NOTICE file distributed with
 * this work for additional information regarding copyright ownership.  The
 * ASF licenses this file to you under the Apache License, Version 2.0 (the
 * "License"); you may not use this file except in compliance with the
 * License.  You may obtain a copy of the License at
 *
 *   http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS, WITHOUT
 * WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.  See the
 * License for the specific language governing permissions and limitations
 * under the License.
 *
 ****************************************************************************/

/****************************************************************************
 * Included Files
 ****************************************************************************/

#include <nuttx/config.h>

#include <stdbool.h>
#include <stdio.h>
#include <nuttx/debug.h>
#include <errno.h>

#include <nuttx/board.h>
#include <arch/board/board.h>
#include <nuttx/fs/fs.h>
#include <nuttx/kmalloc.h>

#ifdef CONFIG_STM32_SPI4
#  include <nuttx/mmcsd.h>
#endif

#ifdef CONFIG_STM32_SPI3
#  include <nuttx/mmcsd.h>
#endif

#if defined(CONFIG_MTD_SST25XX) || defined(CONFIG_MTD_PROGMEM) || defined(CONFIG_MTD_M25P)
#  include <nuttx/mtd/mtd.h>
#endif

#ifdef CONFIG_VIDEO_FB
#  include <nuttx/video/fb.h>
#endif

#ifdef CONFIG_USBMONITOR
#  include <nuttx/usb/usbmonitor.h>
#endif

#ifndef CONFIG_STM32F427_CUSTOM_FLASH_MINOR
#define CONFIG_STM32F427_CUSTOM_FLASH_MINOR 0
#endif

#ifdef CONFIG_STM32F427_CUSTOM_FLASH_CONFIG_PART
#ifdef CONFIG_PLATFORM_CONFIGDATA
#  include <nuttx/mtd/configdata.h>
#endif
#endif

#ifdef CONFIG_STM32_OTGHS
#  include "stm32_usbhost.h"
#endif

#include "stm32.h"
#include "stm32f427-custom.h"
#include "stm32_romfs.h"

#ifdef CONFIG_INPUT_BUTTONS_LOWER
#  include <nuttx/input/buttons.h>
#endif

#ifdef CONFIG_SENSORS_L3GD20
#include "stm32_l3gd20.h"
#endif

/****************************************************************************
 * Public Functions
 ****************************************************************************/

/****************************************************************************
 * Name: stm32_bringup
 *
 * Description:
 *   Perform architecture-specific initialization
 *
 *   CONFIG_BOARD_LATE_INITIALIZE=y :
 *     Called from board_late_initialize().
 *
 ****************************************************************************/

int stm32_bringup(void)
{
#if defined(CONFIG_STM32_SPI1)
  struct spi_dev_s *spi1 = NULL;
#endif
#if 0
  struct spi_dev_s *spi4 = NULL;
#endif
#if defined(CONFIG_STM32_SPI3)
  struct spi_dev_s *spi3 = NULL;
#endif
#if defined(CONFIG_MTD)
  struct mtd_dev_s *mtd;
#if defined (CONFIG_MTD_SST25XX)
  struct mtd_geometry_s geo;
#endif
#endif
#if defined(CONFIG_MTD_PARTITION_NAMES)
  const char *partname = CONFIG_STM32F427_CUSTOM_FLASH_PART_NAMES;
#endif
  int ret;

#ifdef HAVE_PROC
  /* mount the proc filesystem */

  ret = nx_mount(NULL, CONFIG_NSH_PROC_MOUNTPOINT, "procfs", 0, NULL);
  if (ret < 0)
    {
      syslog(LOG_ERR,
             "ERROR: Failed to mount the PROC filesystem: %d\n", ret);
      return ret;
    }
#endif

#ifdef CONFIG_EXAMPLES_CAMERA_MSN2
  /* Power on OpenMV H7 RGB & NIR cameras (PB4 HIGH, matching bare-metal) */

  stm32_configgpio(GPIO_CAM_ENABLE);
  stm32_gpiowrite(GPIO_CAM_ENABLE, true);
#endif

  /* Configure SPI-based devices */

#if defined(CONFIG_MTD) && defined(CONFIG_MTD_PROGMEM)
  mtd = progmem_initialize();
  if (mtd == NULL)
    {
      syslog(LOG_ERR, "ERROR: progmem_initialize\n");
    }

  ret = register_mtddriver("/dev/flash", mtd, 0, mtd);
  if (ret < 0)
    {
      syslog(LOG_ERR, "ERROR: register_mtddriver() failed: %d\n", ret);
    }

#endif

#ifdef CONFIG_STM32_SPI1
  /* Get the SPI port 1 */

  syslog(LOG_INFO, "Initializing SPI port 1\n");

  spi1 = stm32_spibus_initialize(1);
  if (!spi1)
    {
      syslog(LOG_ERR, "ERROR: Failed to initialize SPI port 1\n");
      return -ENODEV;
    }

  syslog(LOG_INFO, "Successfully initialized SPI port 1\n");
#endif

#ifdef CONFIG_STM32_SPI3
  /* Get the SPI port 3 */

  syslog(LOG_INFO, "Initializing SPI port 3\n");

  spi3 = stm32_spibus_initialize(3);
  if (!spi3)
    {
      syslog(LOG_ERR, "ERROR: Failed to initialize SPI port 3\n");
      return -ENODEV;
    }

  syslog(LOG_INFO, "Successfully initialized SPI port 3\n");

#if defined(CONFIG_MTD) && defined(CONFIG_MTD_M25P)
  {
    /* Read JEDEC ID (0x9F) on SPI3 (PC10/PC11/PC12, CS=PA15) in Mode 0 and Mode 3 */
    uint8_t jid[3] = { 0, 0, 0 };

    printf("[ADCS/MSN] SPI3 Regs: RCC_APB1ENR=0x%08lX SPI3_CR1=0x%04lX GPIOA_MODER=0x%08lX GPIOC_MODER=0x%08lX GPIOC_AFRH=0x%08lX\n",
           (unsigned long)getreg32(STM32_RCC_APB1ENR),
           (unsigned long)getreg32(STM32_SPI3_BASE + STM32_SPI_CR1_OFFSET),
           (unsigned long)getreg32(STM32_GPIOA_MODER),
           (unsigned long)getreg32(STM32_GPIOC_MODER),
           (unsigned long)getreg32(STM32_GPIOC_AFRH));

    for (int mode = 0; mode <= 1; mode++)
      {
        SPI_LOCK(spi3, true);
        SPI_SETMODE(spi3, mode == 0 ? SPIDEV_MODE0 : SPIDEV_MODE3);
        SPI_SETBITS(spi3, 8);
        SPI_SETFREQUENCY(spi3, 1000000);

        /* Wake from deep power-down (0xAB) if needed */
        SPI_SELECT(spi3, SPIDEV_FLASH(0), true);
        SPI_SEND(spi3, 0xab);
        SPI_SELECT(spi3, SPIDEV_FLASH(0), false);
        up_udelay(50);

        SPI_SELECT(spi3, SPIDEV_FLASH(0), true);
        SPI_SEND(spi3, 0x9f);
        jid[0] = SPI_SEND(spi3, 0xff);
        jid[1] = SPI_SEND(spi3, 0xff);
        jid[2] = SPI_SEND(spi3, 0xff);
        SPI_SELECT(spi3, SPIDEV_FLASH(0), false);
        SPI_LOCK(spi3, false);

        printf("[ADCS/MSN] SPI3 Mode%d -> JEDEC: %02X %02X %02X\n",
               mode == 0 ? 0 : 3, jid[0], jid[1], jid[2]);
        if (jid[0] != 0xff && jid[0] != 0x00)
          {
            break;
          }
      }

    printf("[ADCS/MSN] SPI3 Flash (CS=PA15) | JEDEC ID: Mfg=0x%02X Type=0x%02X Cap=0x%02X%s\n",
           jid[0], jid[1], jid[2],
           (jid[0] == 0x20 && (jid[1] == 0xba || jid[1] == 0xbb) && jid[2] == 0x21)
           ? " (Micron MT25QL01G 128MB OK)" : " (WARNING: Unexpected ID)");

    FAR struct mtd_dev_s *mtd_spi3 = m25p_initialize(spi3);
    if (mtd_spi3 == NULL)
      {
        syslog(LOG_ERR, "ERROR: m25p_initialize(spi3) failed\n");
      }
    else
      {
        syslog(LOG_INFO, "SPI3 Backup MT25Q MTD initialized (CS=PA15)\n");
#ifdef CONFIG_MTD_PARTITION
        static const struct
        {
          const char *dev_path;
          uint32_t    start_addr;
          uint32_t    size_bytes;
        } g_msn_parts[] =
        {
          { "/dev/hk1",       0x00000000U, 32U * 1024U * 1024U },
          { "/dev/hk2",       0x02000000U, 32U * 1024U * 1024U },
          { "/dev/adcs",      0x04000000U,  2U * 1024U * 1024U },
          { "/dev/adcs_mtq",  0x04200000U,  6U * 1024U * 1024U },
          { "/dev/cam_rgb",   0x04800000U, 14U * 1024U * 1024U },
          { "/dev/cam_nir",   0x05600000U, 14U * 1024U * 1024U },
          { "/dev/cam_log",   0x06400000U,  4U * 1024U * 1024U },
          { "/dev/seek_ptr",  0x06800000U,  2U * 1024U * 1024U },
          { "/dev/epdm",      0x06A00000U,  8U * 1024U * 1024U },
          { "/dev/dpm",       0x07200000U,  8U * 1024U * 1024U },
          { "/dev/rsv_table", 0x07A00000U,  2U * 1024U * 1024U },
          { "/dev/imp_flags", 0x07C00000U,  2U * 1024U * 1024U },
          { "/dev/part_size", 0x07E00000U,  2U * 1024U * 1024U },
        };

        int reg_ok = 0;
        for (size_t pi = 0; pi < sizeof(g_msn_parts) / sizeof(g_msn_parts[0]); pi++)
          {
            uint32_t start_blk = g_msn_parts[pi].start_addr / 256U;
            uint32_t num_blks  = g_msn_parts[pi].size_bytes / 256U;
            FAR struct mtd_dev_s *mpart = mtd_partition(mtd_spi3, start_blk, num_blks);
            if (mpart != NULL &&
                register_mtddriver(g_msn_parts[pi].dev_path, mpart, 0666, NULL) == 0)
              {
                reg_ok++;
              }
          }
        printf("[ADCS/MSN] Registered %d/13 SPI3 Backup Flash partitions (128 MB)\n", reg_ok);
#endif
      }
  }
#endif
#endif

#if 0 /* SPI4 belongs to another MCU; ADCS only uses SPI3 for Flash */
#ifdef CONFIG_STM32_SPI4
  /* Get the SPI port 4 */

  syslog(LOG_INFO, "Initializing SPI port 4\n");

  spi4 = stm32_spibus_initialize(4);
  if (!spi4)
    {
      syslog(LOG_ERR, "ERROR: Failed to initialize SPI port 4\n");
      return -ENODEV;
    }

  syslog(LOG_INFO, "Successfully initialized SPI port 4\n");

  /* Now bind the SPI interface to the SST25F064 SPI FLASH driver.  This
   * is a FLASH device that has been added external to the board (i.e.
   * the board does not ship from STM with any on-board FLASH.
   */

#if defined(CONFIG_MTD) && defined(CONFIG_MTD_SST25XX)
  syslog(LOG_INFO, "Bind SPI to the SPI flash driver\n");

  mtd = sst25xx_initialize(spi4);
  if (!mtd)
    {
      syslog(LOG_ERR, "ERROR: Failed to bind SPI port 3 to the SPI FLASH"
                      " driver\n");
    }
  else
    {
      syslog(LOG_INFO, "Successfully bound SPI port 4 to the SPI FLASH"
                       " driver\n");

      /* Get the geometry of the FLASH device */

      ret = mtd->ioctl(mtd, MTDIOC_GEOMETRY,
                       (unsigned long)((uintptr_t)&geo));
      if (ret < 0)
        {
          ferr("ERROR: mtd->ioctl failed: %d\n", ret);
          return ret;
        }

#ifdef CONFIG_STM32F427_CUSTOM_FLASH_PART
        {
          int partno;
          int partsize;
          int partoffset;
          int partszbytes;
          int erasesize;
          const char *partstring = CONFIG_STM32F427_CUSTOM_FLASH_PART_LIST;
          const char *ptr;
          struct mtd_dev_s *mtd_part;
          char  partref[16];

          /* Now create a partition on the FLASH device */

          partno = 0;
          ptr = partstring;
          partoffset = 0;

          /* Get the Flash erase size */

          erasesize = geo.erasesize;

          while (*ptr != '\0')
            {
              /* Get the partition size */

              partsize = atoi(ptr);
              partszbytes = (partsize << 10); /* partsize is defined in KB */

              /* Check if partition size is bigger then erase block */

              if (partszbytes < erasesize)
                {
                  ferr("ERROR: Partition size is lesser than erasesize!\n");
                  return -1;
                }

              /* Check if partition size is multiple of erase block */

              if ((partszbytes % erasesize) != 0)
                {
                  ferr("ERROR: Partition size is not multiple of"
                       " erasesize!\n");
                  return -1;
                }

              mtd_part    = mtd_partition(mtd, partoffset,
                                          partszbytes / erasesize);
              partoffset += partszbytes / erasesize;

#ifdef CONFIG_STM32F427_CUSTOM_FLASH_CONFIG_PART
              /* Test if this is the config partition */

              if (CONFIG_STM32F427_CUSTOM_FLASH_CONFIG_PART_NUMBER == partno)
                {
                  /* Register the partition as the config device */

                  mtdconfig_register(mtd_part);
                }
              else
#endif
                {
                  /* Now initialize a SMART Flash block device and bind it
                   * to the MTD device.
                   */

#if defined(CONFIG_MTD_SMART) && defined(CONFIG_FS_SMARTFS)
                  snprintf(partref, sizeof(partref), "p%d", partno);
                  smart_initialize(CONFIG_STM32F427_CUSTOM_FLASH_MINOR,
                                   mtd_part, partref);
#endif
                }

#if defined(CONFIG_MTD_PARTITION_NAMES)
              /* Set the partition name */

              if (mtd_part == NULL)
                {
                  ferr("ERROR: failed to create partition %s\n", partname);
                  return -1;
                }

              mtd_setpartitionname(mtd_part, partname);

              /* Now skip to next name.  We don't need to split the string
               * here because the MTD partition logic will only display names
               * up to the comma, thus allowing us to use a single static
               * name in the code.
               */

              while (*partname != ',' && *partname != '\0')
                {
                  /* Skip to next ',' */

                  partname++;
                }

              if (*partname == ',')
                {
                  partname++;
                }
#endif

              /* Update the pointer to point to the next size in the list */

              while ((*ptr >= '0') && (*ptr <= '9'))
                {
                  ptr++;
                }

              if (*ptr == ',')
                {
                  ptr++;
                }

              /* Increment the part number */

              partno++;
            }
        }
#else /* CONFIG_STM32F427_CUSTOM_FLASH_PART */

      /* Configure the device with no partition support */

      smart_initialize(CONFIG_STM32F427_CUSTOM_FLASH_MINOR, mtd, NULL);

#endif /* CONFIG_STM32F427_CUSTOM_FLASH_PART */
    }

#endif /* CONFIG_MTD */
#endif /* CONFIG_STM32_SPI4 */
#endif /* 0 */

#ifdef CONFIG_VIDEO_FB
  /* Initialize and register the framebuffer driver */

  ret = fb_register(0, 0);
  if (ret < 0)
    {
      syslog(LOG_ERR, "ERROR: fb_register() failed: %d\n", ret);
    }
#endif

#if defined(CONFIG_RAMMTD) && defined(CONFIG_STM32F427_CUSTOM_RAMMTD)
  /* Create a RAM MTD device if configured */

    {
      uint8_t *start =
          kmm_malloc(CONFIG_STM32F427_CUSTOM_RAMMTD_SIZE * 1024);
      mtd = rammtd_initialize(start,
                              CONFIG_STM32F427_CUSTOM_RAMMTD_SIZE * 1024);
      mtd->ioctl(mtd, MTDIOC_BULKERASE, 0);

      /* Now initialize a SMART Flash block device and bind it to the MTD
       * device
       */

#if defined(CONFIG_MTD_SMART) && defined(CONFIG_FS_SMARTFS)
      smart_initialize(CONFIG_STM32F427_CUSTOM_RAMMTD_MINOR, mtd, NULL);
#endif
    }

#endif /* CONFIG_RAMMTD && CONFIG_STM32F427_CUSTOM_RAMMTD */

#ifdef HAVE_USBHOST
  /* Initialize USB host operation.  stm32_usbhost_initialize() starts a
   * thread will monitor for USB connection and disconnection events.
   */

  ret = stm32_usbhost_initialize();
  if (ret != OK)
    {
      syslog(LOG_ERR, "ERROR: Failed to initialize USB host: %d\n", ret);
      return ret;
    }
#endif

#ifdef HAVE_USBMONITOR
  /* Start the USB Monitor */

  ret = usbmonitor_start();
  if (ret != OK)
    {
      syslog(LOG_ERR, "ERROR: Failed to start USB monitor: %d\n", ret);
    }
#endif

#ifdef CONFIG_INPUT_BUTTONS_LOWER
  /* Register the BUTTON driver */

  ret = btn_lower_initialize("/dev/buttons");
  if (ret < 0)
    {
      syslog(LOG_ERR, "ERROR: btn_lower_initialize() failed: %d\n", ret);
    }
#endif /* CONFIG_INPUT_BUTTONS_LOWER */

#ifdef CONFIG_INPUT_STMPE811
  /* Initialize the touchscreen */

  ret = stm32_tsc_setup(0);
  if (ret < 0)
    {
      syslog(LOG_ERR, "ERROR: stm32_tsc_setup failed: %d\n", ret);
    }
#endif

#ifdef CONFIG_SENSORS_L3GD20
  ret = board_l3gd20_initialize(0, 5);
  if (ret != OK)
    {
      syslog(LOG_ERR, "ERROR: Failed to initialize l3gd20 sensor:"
             " %d\n", ret);
    }
#endif

#ifdef CONFIG_PWM
  /* Initialize PWM and register the PWM device. */

  ret = stm32_pwm_setup();
  if (ret < 0)
    {
      syslog(LOG_ERR, "ERROR: stm32_pwm_setup() failed: %d\n", ret);
    }
#endif

#ifdef CONFIG_ADC
  /* Initialize ADC and register the ADC device. */

  ret = stm32_adc_setup();
  if (ret < 0)
    {
      syslog(LOG_ERR, "ERROR: stm32_adc_setup() failed: %d\n", ret);
    }
#endif

#ifdef CONFIG_STM32_CAN_CHARDRIVER
  /* Initialize CAN and register the CAN driver. */

  ret = stm32_can_setup();
  if (ret < 0)
    {
      syslog(LOG_ERR, "ERROR: stm32_can_setup failed: %d\n", ret);
    }
#endif

#ifdef CONFIG_STM32_ROMFS
  ret = stm32_romfs_initialize();
  if (ret < 0)
    {
      serr("ERROR: Failed to mount romfs at %s: %d\n",
           CONFIG_STM32_ROMFS_MOUNTPOINT, ret);
    }
#endif

  UNUSED(ret);
  return OK;
}
