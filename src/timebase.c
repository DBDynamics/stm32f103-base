/*
 * timebase.c — SysTick 1ms 计时
 */
#include "timebase.h"
#include "regs.h"

static volatile uint32_t g_ms;

void SysTick_Handler(void)
{
    g_ms++;
}

void timebase_init(uint32_t hclk)
{
    SYST_RVR = (hclk / 1000u) - 1u;
    SYST_CVR = 0;
    SYST_CSR = BIT(2) | BIT(1) | BIT(0);   /* HCLK 时钟、开中断、启动 */
}

uint32_t millis(void)
{
    return g_ms;
}

void delay_ms(uint32_t ms)
{
    uint32_t t0 = g_ms;
    while ((uint32_t)(g_ms - t0) < ms) { }
}
