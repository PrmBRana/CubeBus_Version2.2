/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    radio_board_if.c
  * @author  MCD Application Team
  * @brief   This file provides an interface layer between MW and Radio Board
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2021 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */

/* Includes ------------------------------------------------------------------*/
#include "radio_board_if.h"
#include "stm32wlxx_hal.h"

/* USER CODE BEGIN Includes */

/* USER CODE END Includes */

/* External variables ---------------------------------------------------------*/
/* USER CODE BEGIN EV */
extern bool Satellite_GetDCDCHold(void);
/* USER CODE END EV */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
/* USER CODE BEGIN PV */

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

static uint8_t s_pa_enabled = 1U;
static RBI_Switch_TypeDef s_tx_switch_config = RBI_SWITCH_RFO_LP; /* Default: LP 3.3V PA for CW */

void RBI_EnablePA(uint8_t enable)
{
    s_pa_enabled = enable ? 1U : 0U;

    if (!s_pa_enabled)
    {
        /* Global PA & 5V DC/DC OFF */
        HAL_GPIO_WritePin(AMP_3V3_EN_PORT,
                          AMP_3V3_EN_PIN,
                          GPIO_PIN_RESET);

        HAL_GPIO_WritePin(AMP_5V_EN_PORT,
                          AMP_5V_EN_PIN,
                          GPIO_PIN_RESET);

        HAL_GPIO_WritePin(DCDC_5V_EN_PORT,
                          DCDC_5V_EN_PIN,
                          GPIO_PIN_RESET);
    }
}

uint8_t RBI_IsPAEnabled(void)
{
    return s_pa_enabled;
}

void RBI_Enable5VDCDC(uint8_t enable)
{
    HAL_GPIO_WritePin(DCDC_5V_EN_PORT,
                      DCDC_5V_EN_PIN,
                      enable ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

void RBI_SetTxSwitchConfig(RBI_Switch_TypeDef config)
{
    s_tx_switch_config = config;
}

RBI_Switch_TypeDef RBI_GetTxSwitchConfig(void)
{
    return s_tx_switch_config;
}

/* Exported functions --------------------------------------------------------*/
int32_t RBI_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStruct = {0};

    /* Enable GPIOA and GPIOC clocks in CPU1 & CPU2 domains */
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    RCC->AHB2ENR   |= (RCC_AHB2ENR_GPIOAEN | RCC_AHB2ENR_GPIOCEN);
    RCC->C2AHB2ENR |= (RCC_C2AHB2ENR_GPIOAEN | RCC_C2AHB2ENR_GPIOCEN);

    /* Configure 5V DC/DC Converter Enable (PA0: High = 5V ON, Low = OFF) */
    GPIO_InitStruct.Pin   = DCDC_5V_EN_PIN;
    GPIO_InitStruct.Mode  = GPIO_MODE_OUTPUT_PP;
    GPIO_InitStruct.Pull  = GPIO_NOPULL;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    HAL_GPIO_Init(DCDC_5V_EN_PORT, &GPIO_InitStruct);

    /* Configure 3.3V PA Enable (PC2), 5V PA Enable (PC3), RF Switch FE_CTRL1 (PC4), RF Switch FE_CTRL2 (PC5) */
    GPIO_InitStruct.Pin   = AMP_3V3_EN_PIN | AMP_5V_EN_PIN | FE_CTRL1_PIN | FE_CTRL2_PIN;
    GPIO_InitStruct.Mode  = GPIO_MODE_OUTPUT_PP;
    GPIO_InitStruct.Pull  = GPIO_NOPULL;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

    /* Default: All OFF (PA0=0, PC2=0, PC3=0, PC4=0, PC5=0) */
    HAL_GPIO_WritePin(DCDC_5V_EN_PORT, DCDC_5V_EN_PIN, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(GPIOC, AMP_3V3_EN_PIN | AMP_5V_EN_PIN | FE_CTRL1_PIN | FE_CTRL2_PIN, GPIO_PIN_RESET);

    /* External 1.6s watchdog WDI (PB8) is owned exclusively by CPU1 (M4 NuttX
     * ext_wdt kernel thread, 500 ms toggle). Do not drive PB8 from CPU2 so the
     * 500 ms waveform is undisturbed and an M4 hang still triggers WDT reset.
     */
    g_ext_wdt_armed = 0;

    return 0;
}

int32_t RBI_DeInit(void)
{
    /* Safe shutdown: deassert all controls */
    HAL_GPIO_WritePin(DCDC_5V_EN_PORT, DCDC_5V_EN_PIN, GPIO_PIN_RESET);
    HAL_GPIO_DeInit(DCDC_5V_EN_PORT, DCDC_5V_EN_PIN);

    HAL_GPIO_WritePin(GPIOC, AMP_3V3_EN_PIN | AMP_5V_EN_PIN | FE_CTRL1_PIN | FE_CTRL2_PIN, GPIO_PIN_RESET);
    HAL_GPIO_DeInit(GPIOC, AMP_3V3_EN_PIN | AMP_5V_EN_PIN | FE_CTRL1_PIN | FE_CTRL2_PIN);

    return 0;
}

static inline void rbi_gpio_write(GPIO_TypeDef *port, uint16_t pin, GPIO_PinState state)
{
    if (state != GPIO_PIN_RESET)
    {
        port->BSRR = (uint32_t)pin;
    }
    else
    {
        port->BSRR = (uint32_t)pin << 16U;
    }
}

static inline GPIO_PinState rbi_gpio_read(GPIO_TypeDef *port, uint16_t pin)
{
    return ((port->IDR & (uint32_t)pin) != 0U) ? GPIO_PIN_SET : GPIO_PIN_RESET;
}

/* Execute RF switch & PA power-on sequencing from SRAM (.RamFunc) so CPU2
 * does not fetch instructions from Flash during PA/DC-DC turn-on transients. */
__attribute__((section(".RamFunc"), noinline))
int32_t RBI_ConfigRFSwitch(RBI_Switch_TypeDef Config)
{
    /* Ensure GPIOA and GPIOC clocks are active in CPU2 domain */
    RCC->C2AHB2ENR |= (RCC_C2AHB2ENR_GPIOAEN | RCC_C2AHB2ENR_GPIOCEN);

    /* If generic TX is requested by SUBGRF_SetSwitch(), route according to active config */
    if (Config == RBI_SWITCH_RFO_LP || Config == RBI_SWITCH_RFO_HP)
    {
        if (s_tx_switch_config == RBI_SWITCH_RFO_LP5V)
        {
            Config = RBI_SWITCH_RFO_LP5V;
        }
        else
        {
            Config = RBI_SWITCH_RFO_LP;
        }
    }
    else if (Config == RBI_SWITCH_RFO_LP5V)
    {
        s_tx_switch_config = RBI_SWITCH_RFO_LP5V;
    }

    switch (Config)
    {
    case RBI_SWITCH_RFO_LP5V:
        /*
         * TRANSMIT MODE (5V PA for GMSK). Never overlap 3.3V and 5V PAs:
         * 1. 3.3V PA OFF first (PC2 = 0)
         * 2. 5V DC/DC ON (PA0 = 1) and settle
         * 3. 5V PA ON (PC3 = 1)
         * 4. RF switch TX last (FE_CTRL1 = 0, FE_CTRL2 = 1)
         */
        s_tx_switch_config = RBI_SWITCH_RFO_LP5V;

        rbi_gpio_write(AMP_3V3_EN_PORT, AMP_3V3_EN_PIN, GPIO_PIN_RESET);
        for (volatile uint32_t i = 0; i < 12000; i++) { __NOP(); }

        if (rbi_gpio_read(DCDC_5V_EN_PORT, DCDC_5V_EN_PIN) != GPIO_PIN_SET)
        {
            rbi_gpio_write(DCDC_5V_EN_PORT, DCDC_5V_EN_PIN, GPIO_PIN_SET);
            __DSB();
            for (volatile uint32_t i = 0; i < 240000; i++) { __NOP(); } /* ~20 ms */
        }

        rbi_gpio_write(AMP_5V_EN_PORT, AMP_5V_EN_PIN,
                       s_pa_enabled ? GPIO_PIN_SET : GPIO_PIN_RESET);
        __DSB();
        for (volatile uint32_t i = 0; i < 60000; i++) { __NOP(); } /* ~5 ms bias */

        rbi_gpio_write(FE_CTRL1_PORT, FE_CTRL1_PIN, GPIO_PIN_RESET);
        rbi_gpio_write(FE_CTRL2_PORT, FE_CTRL2_PIN, GPIO_PIN_SET);
        for (volatile uint32_t i = 0; i < 12000; i++) { __NOP(); }
        break;

    case RBI_SWITCH_RFO_HP:
    case RBI_SWITCH_RFO_LP:
        /*
         * TRANSMIT MODE (3.3V PA for CW Morse Beacon):
         * 1. 5V DC/DC is strictly OFF (PA0 = 0) - ONLY ON during GMSK
         * 2. 5V External PA is strictly OFF (PC3 = 0)
         * 3. RF Switch -> TX Path (FE_CTRL1 = 0, FE_CTRL2 = 1)
         * 4. Assert 3.3V External Power Amplifier (PC2 = 1)
         * 5. PA bias & switch settle delay (~200 us)
         */
        s_tx_switch_config = RBI_SWITCH_RFO_LP;
        rbi_gpio_write(DCDC_5V_EN_PORT, DCDC_5V_EN_PIN, GPIO_PIN_RESET);
        rbi_gpio_write(AMP_5V_EN_PORT, AMP_5V_EN_PIN, GPIO_PIN_RESET);

        rbi_gpio_write(FE_CTRL1_PORT, FE_CTRL1_PIN, GPIO_PIN_RESET);
        rbi_gpio_write(FE_CTRL2_PORT, FE_CTRL2_PIN, GPIO_PIN_SET);

        {
            uint32_t primask = __get_PRIMASK();
            __disable_irq();
            if (s_pa_enabled)
            {
                rbi_gpio_write(AMP_3V3_EN_PORT, AMP_3V3_EN_PIN, GPIO_PIN_SET);
            }
            else
            {
                rbi_gpio_write(AMP_3V3_EN_PORT, AMP_3V3_EN_PIN, GPIO_PIN_RESET);
            }
            __DSB();

            /* PA bias & RF switch settle delay (~200 us at 48 MHz) */
            for (volatile uint32_t i = 0; i < 2500; i++) { __NOP(); }
            if (!primask)
            {
                __enable_irq();
            }
        }
        break;

    case RBI_SWITCH_RX:
        /*
         * RECEIVE MODE:
         * 1. Disable 5V External Power Amplifier (PC3 = 0)
         * 2. Disable 5V DC/DC Converter (PA0 = 0) unless DCDC hold is active
         * 3. 3.3V External Power Amplifier is strictly OFF (PC2 = 0) - only for CW!
         * 4. RF Switch -> RX Path (FE_CTRL1 = 1, FE_CTRL2 = 0)
         * 5. Default next TX config to RBI_SWITCH_RFO_LP (3.3V PA for CW)
         *
         * During a GMSK downlink (DCDC hold) keep the 5V PA biased.
         */
        if (Satellite_GetDCDCHold())
        {
            break;
        }
        s_tx_switch_config = RBI_SWITCH_RFO_LP;
        rbi_gpio_write(AMP_5V_EN_PORT, AMP_5V_EN_PIN, GPIO_PIN_RESET);
        rbi_gpio_write(DCDC_5V_EN_PORT, DCDC_5V_EN_PIN, GPIO_PIN_RESET);
        rbi_gpio_write(AMP_3V3_EN_PORT, AMP_3V3_EN_PIN, GPIO_PIN_RESET);
        rbi_gpio_write(FE_CTRL1_PORT, FE_CTRL1_PIN, GPIO_PIN_SET);
        rbi_gpio_write(FE_CTRL2_PORT, FE_CTRL2_PIN, GPIO_PIN_RESET);

        /* Settle delay (~50 us) */
        for (volatile uint32_t i = 0; i < 500; i++) { __NOP(); }
        break;

    case RBI_SWITCH_OFF:
    default:
        /*
         * STANDBY / OFF. During a GMSK downlink the 5V PA must stay biased:
         * Radio.Sleep / SUBGRF_SetSleep also land here and used to drop PC3
         * mid-burst, which put GMSK onto the 3.3V PA (same ~24.8 dBm as CW).
         */
        if (Satellite_GetDCDCHold())
        {
            break;
        }
        s_tx_switch_config = RBI_SWITCH_RFO_LP;
        rbi_gpio_write(DCDC_5V_EN_PORT, DCDC_5V_EN_PIN, GPIO_PIN_RESET);
        rbi_gpio_write(AMP_5V_EN_PORT, AMP_5V_EN_PIN, GPIO_PIN_RESET);
        rbi_gpio_write(AMP_3V3_EN_PORT, AMP_3V3_EN_PIN, GPIO_PIN_RESET);
        rbi_gpio_write(GPIOC, FE_CTRL1_PIN | FE_CTRL2_PIN, GPIO_PIN_RESET);
        break;
    }

    return 0;
}

int32_t RBI_GetTxConfig(void)
{
    /* Satellite uses SX1262 RFO_LP (PB2 / Low Power) wired to external 3.3V and 5V PAs */
    return RBI_CONF_RFO_LP;
}

int32_t RBI_IsTCXO(void)
{
    return IS_TCXO_SUPPORTED;
}

int32_t RBI_IsDCDC(void)
{
    return IS_DCDC_SUPPORTED;
}

int32_t RBI_GetRFOMaxPowerConfig(RBI_RFOMaxPowerConfig_TypeDef Config)
{
  if (Config == RBI_RFO_LP_MAXPOWER)
  {
    return 14; /* 14 dBm: optimal drive for linear GMSK and safe current budget (prevents brownout reset) */
  }
  else
  {
    return 22; /* 22 dBm */
  }
}
/* USER CODE BEGIN EF */

/* USER CODE END EF */

/* Private Functions Definition -----------------------------------------------*/
/* USER CODE BEGIN PrFD */

/* USER CODE END PrFD */
