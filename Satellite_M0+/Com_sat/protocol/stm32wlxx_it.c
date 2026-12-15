/**
  ******************************************************************************
  * @file    stm32wlxx_it.c
  * @brief   Interrupt Service Routines for CPU2 (Cortex-M0+).
  ******************************************************************************
  */

#include "main.h"
#include "stm32wlxx_hal.h"
#include "stm32wlxx_it.h"
#include "Sring_buffer.h"
#include "radio_board_if.h"

volatile uint32_t g_system_tick_ms = 0;
volatile uint8_t g_ext_wdt_armed = 0;

/* Shared SRAM2 liveness heartbeat read by CPU1 (M4 ext_wdt kthread) */
#define M0_HB_MAGIC_ADDR  (*(volatile uint32_t *)0x20008040UL)
#define M0_HB_COUNT_ADDR  (*(volatile uint32_t *)0x20008044UL)
#define M0_HB_MAGIC_VAL   0x4D304842UL /* "M0HB" */

void CPU2_Heartbeat(void)
{
    M0_HB_COUNT_ADDR++;
    __DSB();
    M0_HB_MAGIC_ADDR = M0_HB_MAGIC_VAL;
}

void SysTick_Handler(void)
{
    g_system_tick_ms++;
    HAL_IncTick();

    if (g_ext_wdt_armed && (g_system_tick_ms % EXT_WDT_KICK_MS) == 0U)
    {
        HAL_GPIO_TogglePin(EXT_WDT_WDI_PORT, EXT_WDT_WDI_PIN);
    }
}

void SysTick_Init_CPU2(uint32_t sys_freq_hz)
{
    if (sys_freq_hz == 0) sys_freq_hz = 48000000UL;
    /* Configure SysTick to generate 1ms interrupt */
    SysTick->LOAD = (sys_freq_hz / 1000UL) - 1UL;
    SysTick->VAL  = 0UL;
    SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk |
                    SysTick_CTRL_TICKINT_Msk   |
                    SysTick_CTRL_ENABLE_Msk;
    __enable_irq();
}

void CPU2_Poll_IPC(void)
{
    CPU2_Heartbeat();
    if (ipcc_m0_received(IPCC_CH_HANDSHAKE))
    {
        ipcc_m0_clear(IPCC_CH_HANDSHAKE);
        ipcc_m0_send(IPCC_CH_HANDSHAKE);
    }
}

void CPU2_Delay_Ms(uint32_t ms)
{
    if ((SysTick->CTRL & SysTick_CTRL_ENABLE_Msk) == 0)
    {
        while (ms--)
        {
            for (volatile uint32_t i = 0; i < 6000; i++)
            {
                __NOP();
            }
        }
        return;
    }

    uint32_t start = g_system_tick_ms;
    uint32_t last_tick = g_system_tick_ms;
    volatile uint32_t stuck_count = 0;
    while ((g_system_tick_ms - start) < ms)
    {
        CPU2_Poll_IPC();
        if (g_system_tick_ms != last_tick) {
            last_tick = g_system_tick_ms;
            stuck_count = 0;
        } else {
            stuck_count++;
            if (stuck_count > 50000) {
                /* If tick hasn't moved after iterations, manually increment so we never freeze */
                g_system_tick_ms++;
                if (g_ext_wdt_armed && (g_system_tick_ms % EXT_WDT_KICK_MS) == 0U) {
                    HAL_GPIO_TogglePin(EXT_WDT_WDI_PORT, EXT_WDT_WDI_PIN);
                }
                last_tick = g_system_tick_ms;
                stuck_count = 0;
            }
        }
        __NOP();
    }
}

static void uart1_direct_puts(const char *s)
{
    while (*s)
    {
        uint32_t guard = 50000UL;
        while (!((*(volatile uint32_t *)0x4001381CUL) & (1UL << 7)) && guard--);
        (*(volatile uint32_t *)0x40013828UL) = (uint8_t)(*s++);
    }
}

static void uart1_direct_hex32(uint32_t val)
{
    const char hex[] = "0123456789ABCDEF";
    for (int i = 28; i >= 0; i -= 4)
    {
        uint32_t guard = 50000UL;
        while (!((*(volatile uint32_t *)0x4001381CUL) & (1UL << 7)) && guard--);
        (*(volatile uint32_t *)0x40013828UL) = hex[(val >> i) & 0x0F];
    }
}

void cpu2_uart_panic(const char *tag)
{
    (*(volatile uint32_t *)0x58000160UL) |= (1UL << 14); /* RCC_C2APB2ENR USART1 */
    (*(volatile uint32_t *)0x40013820UL) = 0xFFFFFFFFUL; /* USART1_ICR */
    (*(volatile uint32_t *)0x40013800UL) |= (1UL << 0) | (1UL << 3); /* UE | TE */
    uart1_direct_puts("\r\n[CPU2 TRAP] ");
    uart1_direct_puts(tag);
    uart1_direct_puts(" IPSR=0x");
    uart1_direct_hex32(__get_IPSR());
    uart1_direct_puts("\r\n");
}

void NMI_Handler(void)
{
    uint32_t cifr = RCC->CIFR & (RCC_CIFR_CSSF | RCC_CIFR_LSECSSF);
    uint32_t eccd = FLASH->ECCR & FLASH_ECCR_ECCD;

    if (cifr)
    {
        RCC->CICR = cifr;
        return;
    }
    if (eccd)
    {
        FLASH->ECCR = eccd;
        return;
    }

    NVIC_SystemReset();
}

void Default_Handler_C(void)
{
    cpu2_uart_panic("UNHANDLED_IRQ");
    while (1)
    {
        __NOP();
    }
}

void HardFault_Handler_C(uint32_t *stack_frame)
{
    (*(volatile uint32_t *)0x58000160UL) |= (1UL << 14); /* RCC_C2APB2ENR USART1 */
    (*(volatile uint32_t *)0x40013820UL) = 0xFFFFFFFFUL; /* USART1_ICR */
    (*(volatile uint32_t *)0x40013800UL) |= (1UL << 0) | (1UL << 3); /* UE | TE */

    uart1_direct_puts("\r\n\r\n[CPU2 HARDFAULT TRAPPED!]\r\n");
    if (stack_frame != NULL)
    {
        uart1_direct_puts("  PC  : 0x"); uart1_direct_hex32(stack_frame[6]); uart1_direct_puts("\r\n");
        uart1_direct_puts("  LR  : 0x"); uart1_direct_hex32(stack_frame[5]); uart1_direct_puts("\r\n");
        uart1_direct_puts("  PSR : 0x"); uart1_direct_hex32(stack_frame[7]); uart1_direct_puts("\r\n");
        uart1_direct_puts("  R0  : 0x"); uart1_direct_hex32(stack_frame[0]); uart1_direct_puts("\r\n");
        uart1_direct_puts("  R1  : 0x"); uart1_direct_hex32(stack_frame[1]); uart1_direct_puts("\r\n");
        uart1_direct_puts("  R2  : 0x"); uart1_direct_hex32(stack_frame[2]); uart1_direct_puts("\r\n");
        uart1_direct_puts("  R3  : 0x"); uart1_direct_hex32(stack_frame[3]); uart1_direct_puts("\r\n");
        uart1_direct_puts("  R12 : 0x"); uart1_direct_hex32(stack_frame[4]); uart1_direct_puts("\r\n");
    }
    while (1)
    {
        __NOP();
    }
}

__attribute__((naked)) void HardFault_Handler(void)
{
    __asm volatile(
        "movs r0, #4\n"
        "mov  r1, lr\n"
        "tst  r0, r1\n"
        "beq  1f\n"
        "mrs  r0, psp\n"
        "b    2f\n"
        "1:\n"
        "mrs  r0, msp\n"
        "2:\n"
        "b    HardFault_Handler_C\n"
    );
}

void SVC_Handler(void)
{
}

void PendSV_Handler(void)
{
}

extern RTC_HandleTypeDef hrtc;
void RTC_LSECSS_IRQHandler(void)
{
    HAL_RTC_AlarmIRQHandler(&hrtc);
    HAL_RTCEx_SSRUIRQHandler(&hrtc);
}

void IPCC_C2_RX_IRQHandler(void)
{
    /* Clear and acknowledge any CPU2 IPCC channel flags via IPCC_C2SCR */
    (*(volatile uint32_t *)0x58000C18UL) = 0x003F003FUL;
}

__attribute__((weak)) void IPCC_C2_RX_C2_TX_IRQHandler(void)
{
    IPCC_C2_RX_IRQHandler();
}

extern SUBGHZ_HandleTypeDef hsubghz;
void SUBGHZ_Radio_IRQHandler(void)
{
    HAL_SUBGHZ_IRQHandler(&hsubghz);
}
