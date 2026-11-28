/*
 * blink72.c — 最简 72MHz 点灯程序
 *
 * HSE 8MHz → PLL ×9 → SYSCLK 72MHz，Flash 2 等待周期 + 预取。
 * PD0（运行灯，低电平亮）0.5s 亮 / 0.5s 灭，PD1 保持熄灭。
 * HSE 起振失败时自动退回 HSI 8MHz 继续闪，不会变砖。
 */
#include "../src/regs.h"
#include "../src/board.h"

static volatile uint32_t g_ms;

void SysTick_Handler(void)
{
    g_ms++;
}

int main(void)
{
    RCC_APB2ENR |= BIT(5);                 /* GPIOD 时钟 */

    pin_write(&PIN_RUN_LED, 1);            /* 先熄灭 */
    pin_write(&PIN_ERR_LED, 1);
    pin_cfg(GPIOD, 0, PIN_OUT_PP_2M);
    pin_cfg(GPIOD, 1, PIN_OUT_PP_2M);

    uint32_t hclk = 8000000u;

    /* ---- HSE 8MHz ---- */
    RCC_CR |= BIT(16);
    int hse_ok = 0;
    for (volatile uint32_t i = 0; i < 0x40000u; i++) {
        if (RCC_CR & BIT(17)) { hse_ok = 1; break; }
    }

    if (hse_ok) {
        FLASH_ACR = BIT(4) | 2u;           /* 预取 + 2 等待周期 */

        /* HCLK/1，PCLK2/1，PCLK1/2 */
        RCC_CFGR = (RCC_CFGR & ~((0xFu << 4) | (0x7u << 8) | (0x7u << 11)))
                 | (0x4u << 8);

        /* PLL = HSE ×9 = 72MHz */
        RCC_CFGR = (RCC_CFGR & ~(BIT(16) | (0xFu << 18))) | BIT(16) | (7u << 18);
        RCC_CR |= BIT(24);

        int pll_ok = 0;
        for (volatile uint32_t i = 0; i < 0x40000u; i++) {
            if (RCC_CR & BIT(25)) { pll_ok = 1; break; }
        }

        if (pll_ok) {
            RCC_CFGR = (RCC_CFGR & ~0x3u) | 0x2u;      /* SW = PLL */
            for (volatile uint32_t i = 0; i < 0x4000u; i++) {
                if (((RCC_CFGR >> 2) & 0x3u) == 0x2u) { hclk = 72000000u; break; }
            }
        }
    }

    /* ---- 1ms 心跳 ---- */
    SYST_RVR = (hclk / 1000u) - 1u;
    SYST_CVR = 0;
    SYST_CSR = BIT(2) | BIT(1) | BIT(0);

    for (;;) {
        uint32_t now = g_ms;
        pin_write(&PIN_RUN_LED, ((now / 500u) & 1u) ? 1 : 0);   /* 0.5s 亮 / 0.5s 灭 */
        pin_write(&PIN_ERR_LED, 1);
    }
}
