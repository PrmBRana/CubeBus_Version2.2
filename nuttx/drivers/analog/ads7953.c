/****************************************************************************
 * drivers/analog/ads7953.c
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

#include <sys/types.h>
#include <sys/ioctl.h>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <errno.h>
#include <assert.h>
#include <nuttx/debug.h>

#include <nuttx/arch.h>
#include <nuttx/kmalloc.h>
#include <nuttx/mutex.h>
#include <nuttx/analog/adc.h>
#include <nuttx/analog/ioctl.h>
#include <nuttx/analog/ads7953.h>
#include <nuttx/spi/spi.h>

#if defined(CONFIG_ADC_ADS7953)

/****************************************************************************
 * Pre-processor Definitions
 ****************************************************************************/

#ifndef CONFIG_ADS7953_FREQUENCY
#  define CONFIG_ADS7953_FREQUENCY 2000000
#endif

/* Safe SPI clock cap (2 MHz) and CS-high / MUX settling delay (5 us) for
 * accurate 12-bit sampling on shared SPI2 with 1.1k/931R voltage dividers. */
#define ADS7953_SAFE_MAX_FREQ     2000000
#define ADS7953_SETTLE_US         20

/* Device uses SPI Mode 0: CPOL = 0, CPHA = 0 */

#define ADS7953_SPI_MODE          (SPIDEV_MODE0)
#define ADS7953_SPI_BITS          8

/* ADS7953 Protocol Definitions (matching bare-metal ADS7953SDBT.c AUTO-2) */

#define ADS7953_CMD_CONTINUE      (0x0000)
#define ADS7953_CMD_MANUAL        (0x1 << 12)
#define ADS7953_CMD_RESET         (0x4 << 12)
#define ADS7953_CMD_AUTO2_MODE    (0x3C00)
#define ADS7953_CMD_AUTO2_NO_RST  (0x3800)
#define ADS7953_CMD_AUTO2_PROG15  (0x93C0) /* Program AUTO-2 last channel = CH15 */

/* TI ADS7953 Manual Mode control word bits:
 *   DI15..12 : 0001 (Manual Mode)
 *   DI11     : 1 = Enable programming of DI06..DI00
 *   DI10..07 : Channel address (CH0..CH15)
 *   DI06     : Range (0 = 0..VREF [1X], 1 = 0..2*VREF [2X])
 */
#define ADS7953_EN_PROG_BIT       (1 << 11)
#define ADS7953_CHANNEL_SHIFT     7
#define ADS7953_RANGE_SHIFT       6

/****************************************************************************
 * Private Types
 ****************************************************************************/

struct ads7953_dev_s
{
  FAR const struct adc_callback_s *cb;
  FAR struct spi_dev_s            *spi;
  uint32_t                         devno;
  mutex_t                          lock;
  uint8_t                          range;
};

/****************************************************************************
 * Private Function Prototypes
 ****************************************************************************/

static void ads7953_configspi(FAR struct spi_dev_s *spi);
static int  ads7953_readall(FAR struct adc_dev_s *dev);

/* ADC operations */

static int  ads7953_bind(FAR struct adc_dev_s *dev,
                         FAR const struct adc_callback_s *callback);
static void ads7953_reset(FAR struct adc_dev_s *dev);
static int  ads7953_setup(FAR struct adc_dev_s *dev);
static void ads7953_shutdown(FAR struct adc_dev_s *dev);
static void ads7953_rxint(FAR struct adc_dev_s *dev, bool enable);
static int  ads7953_ioctl(FAR struct adc_dev_s *dev, int cmd,
                          unsigned long arg);

/****************************************************************************
 * Private Data
 ****************************************************************************/

static const struct adc_ops_s g_adcops =
{
  ads7953_bind,      /* ao_bind */
  ads7953_reset,     /* ao_reset */
  ads7953_setup,     /* ao_setup */
  ads7953_shutdown,  /* ao_shutdown */
  ads7953_rxint,     /* ao_rxint */
  ads7953_ioctl      /* ao_ioctl */
};

/****************************************************************************
 * Private Functions
 ****************************************************************************/

/****************************************************************************
 * Name: ads7953_configspi
 ****************************************************************************/

static void ads7953_configspi(FAR struct spi_dev_s *spi)
{
  uint32_t freq = CONFIG_ADS7953_FREQUENCY;
  if (freq > ADS7953_SAFE_MAX_FREQ)
    {
      freq = ADS7953_SAFE_MAX_FREQ;
    }

  SPI_SETMODE(spi, ADS7953_SPI_MODE);
  SPI_SETBITS(spi, ADS7953_SPI_BITS);
  SPI_HWFEATURES(spi, 0);
  SPI_SETFREQUENCY(spi, freq);
}


/****************************************************************************
 * Name: ads7953_readall
 *
 * Description:
 *   Reads all 16 channels in Manual Mode taking into account the 2-frame
 *   pipeline latency:
 *     Cycle 0: Request CH0
 *     Cycle 1: Request CH1
 *     Cycle 2: Request CH2  -> DOUT yields CH0
 *     ...
 *     Cycle 15: Request CH15 -> DOUT yields CH13
 *     Cycle 16: Continue     -> DOUT yields CH14
 *     Cycle 17: Continue     -> DOUT yields CH15
 ****************************************************************************/

static uint16_t ads7953_xfer16_8bit(FAR struct spi_dev_s *spi,
                                    uint32_t devno, uint16_t cmd)
{
  uint8_t tx[2];
  uint8_t rx[2];

  tx[0] = (uint8_t)(cmd >> 8);
  tx[1] = (uint8_t)(cmd & 0xFF);
  rx[0] = 0;
  rx[1] = 0;

  SPI_SELECT(spi, devno, true);
  up_udelay(5);
  SPI_EXCHANGE(spi, tx, rx, 2);
  up_udelay(5);
  SPI_SELECT(spi, devno, false);
  up_udelay(ADS7953_SETTLE_US);

  return ((uint16_t)rx[0] << 8) | (uint16_t)rx[1];
}

static int ads7953_readall(FAR struct adc_dev_s *dev)
{
  FAR struct ads7953_dev_s *priv = (FAR struct ads7953_dev_s *)dev->ad_priv;
  FAR struct spi_dev_s *spi = priv->spi;
  uint16_t dout;
  uint16_t ch_vals[ADS7953_NCHANNELS];
  bool     ch_seen[ADS7953_NCHANNELS];
  uint8_t ch;
  int32_t val;
  int cycle;
  int valid = 0;
  int ret;

  ret = nxmutex_lock(&priv->lock);
  if (ret < 0)
    {
      return ret;
    }

  memset(ch_vals, 0, sizeof(ch_vals));
  memset(ch_seen, 0, sizeof(ch_seen));

  SPI_LOCK(spi, true);
  ads7953_configspi(spi);

  /* Match bare-metal ADS7953SDBT.c AUTO-2 sequence using 8-bit SPI transfers:
   * 1) Select AUTO-2 mode (reset channel counter to CH0)
   * 2) Program AUTO-2 last channel = CH15 (0x93C0)
   * 3) Read 18 frames (2-frame pipeline + 16 channels) with AUTO_2_MODE_NO_RST
   */

  (void)ads7953_xfer16_8bit(spi, priv->devno, ADS7953_CMD_AUTO2_MODE);
  (void)ads7953_xfer16_8bit(spi, priv->devno, ADS7953_CMD_AUTO2_PROG15);

  for (cycle = 0; cycle < (ADS7953_NCHANNELS + 2); cycle++)
    {
      dout = ads7953_xfer16_8bit(spi, priv->devno, ADS7953_CMD_AUTO2_NO_RST);

      if (cycle >= 2)
        {
          ch  = (dout >> 12) & 0x0F;
          val = dout & 0x0FFF;

          if (ch < ADS7953_NCHANNELS)
            {
              ch_vals[ch] = (uint16_t)val;
              ch_seen[ch] = true;
            }
        }
    }

  SPI_LOCK(spi, false);

  if (priv->cb != NULL)
    {
      for (ch = 0; ch < ADS7953_NCHANNELS; ch++)
        {
          if (ch_seen[ch])
            {
              priv->cb->au_receive(dev, ch, ch_vals[ch]);
              valid++;
            }
        }
    }

  nxmutex_unlock(&priv->lock);

  return (valid > 0) ? OK : -EIO;
}

/****************************************************************************
 * Name: ads7953_bind
 ****************************************************************************/

static int ads7953_bind(FAR struct adc_dev_s *dev,
                        FAR const struct adc_callback_s *callback)
{
  FAR struct ads7953_dev_s *priv = (FAR struct ads7953_dev_s *)dev->ad_priv;

  DEBUGASSERT(priv != NULL);
  priv->cb = callback;
  return OK;
}

/****************************************************************************
 * Name: ads7953_reset
 ****************************************************************************/

static void ads7953_reset(FAR struct adc_dev_s *dev)
{
  /* No hardware reset on registration; hardware transactions
   * are performed on-demand via ANIOC_TRIGGER.
   */
}

/****************************************************************************
 * Name: ads7953_setup
 ****************************************************************************/

static int ads7953_setup(FAR struct adc_dev_s *dev)
{
  return OK;
}

/****************************************************************************
 * Name: ads7953_shutdown
 ****************************************************************************/

static void ads7953_shutdown(FAR struct adc_dev_s *dev)
{
  /* No special shutdown required for ADS7953 */
}

/****************************************************************************
 * Name: ads7953_rxint
 ****************************************************************************/

static void ads7953_rxint(FAR struct adc_dev_s *dev, bool enable)
{
}

/****************************************************************************
 * Name: ads7953_ioctl
 ****************************************************************************/

static int ads7953_ioctl(FAR struct adc_dev_s *dev, int cmd,
                         unsigned long arg)
{
  FAR struct ads7953_dev_s *priv = (FAR struct ads7953_dev_s *)dev->ad_priv;
  int ret = OK;

  switch (cmd)
    {
      case ANIOC_TRIGGER:
        ret = ads7953_readall(dev);
        break;

      case ANIOC_GET_NCHANNELS:
        ret = ADS7953_NCHANNELS;
        break;

      case ANIOC_ADS7953_SET_RANGE:
        if (arg == ADS7953_RANGE_1X || arg == ADS7953_RANGE_2X)
          {
            priv->range = (uint8_t)arg;
          }
        else
          {
            ret = -EINVAL;
          }
        break;

      default:
        aerr("ERROR: Unrecognized cmd: %d\n", cmd);
        ret = -ENOTTY;
        break;
    }

  return ret;
}

/****************************************************************************
 * Public Functions
 ****************************************************************************/

/****************************************************************************
 * Name: ads7953_register
 ****************************************************************************/

int ads7953_register(FAR const char *devpath, FAR struct spi_dev_s *spi,
                     uint32_t devno)
{
  FAR struct ads7953_dev_s *priv;
  FAR struct adc_dev_s *adcdev;
  int ret;

  DEBUGASSERT(devpath != NULL);
  DEBUGASSERT(spi != NULL);

  priv = kmm_zalloc(sizeof(struct ads7953_dev_s));
  if (priv == NULL)
    {
      aerr("ERROR: Failed to allocate ads7953_dev_s\n");
      return -ENOMEM;
    }

  priv->spi   = spi;
  priv->devno = devno;
  priv->range = ADS7953_RANGE_1X; /* Default to 0..VREF (2.5V with REF3125-Q1, +VA=3.3V) */

  nxmutex_init(&priv->lock);

  adcdev = kmm_zalloc(sizeof(struct adc_dev_s));
  if (adcdev == NULL)
    {
      aerr("ERROR: Failed to allocate adc_dev_s\n");
      nxmutex_destroy(&priv->lock);
      kmm_free(priv);
      return -ENOMEM;
    }

  adcdev->ad_ops  = &g_adcops;
  adcdev->ad_priv = priv;

  ret = adc_register(devpath, adcdev);
  if (ret < 0)
    {
      aerr("ERROR: Failed to register %s: %d\n", devpath, ret);
      nxmutex_destroy(&priv->lock);
      kmm_free(priv);
      kmm_free(adcdev);
    }

  return ret;
}

#endif /* CONFIG_ADC_ADS7953 */
