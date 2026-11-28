/*
 * pll_ladder.c — PLL 倍频阶梯测试
 *
 * 从 ×2 一路试到 ×9，每成功一档就用 PD0 闪「该档倍数」下，然后继续。
 *   1 下            → HSE 起振 OK（还没开 PLL）
 *   2 下 … 9 下     → 对应 ×2 … ×9 切换成功
 *   某档重复闪      → 那一档切换失败，已退回 HSI
 *   闪到一半不亮了  → 就在那一档切换时挂死
 *   PD1 常亮        → HSE 没起振
 *
 * 8MHz 晶振的话 ×9 才是 72MHz；如果某个更低倍数就挂，说明晶振不是 8MHz。
 */
#include "../src/regs.h"
#include "../src/board.h"

void SysTick_Handler(void) { }

static uint32_t g_mul = 1;    /* 当前主频 = g_mul × 8MHz，用来校准延时 */

static void delay_ms(uint32_t ms)
{
    uint32_t n = 1600u * ms * g_mul;
    for (volatile uint32_t i = 0; i < n; i++) { }
}

static void blink(unsigned n)
{
    for (unsigned k = 0; k < n; k++) {
        pin_write(&PIN_RUN_LED, 0);
        delay_ms(250);
        pin_write(&PIN_RUN_LED, 1);
        delay_ms(250);
    }
    delay_ms(1500);
}

int main(void)
{
    RCC_APB2ENR |= BIT(5);

    pin_write(&PIN_RUN_LED, 1);
    pin_write(&PIN_ERR_LED, 1);
    pin_cfg(GPIOD, 0, PIN_OUT_PP_2M);
    pin_cfg(GPIOD, 1, PIN_OUT_PP_2M);

    /* ---- HSE ---- */
    RCC_CR |= BIT(16);
    int hse = 0;
    for (volatile uint32_t i = 0; i < 0x40000u; i++) {
        if (RCC_CR & BIT(17)) { hse = 1; break; }
    }
    if (!hse) {
        pin_write(&PIN_RUN_LED, 1);
        pin_write(&PIN_ERR_LED, 0);
        for (;;) { }
    }

    FLASH_ACR = BIT(4) | BIT(3) | 2u;
    RCC_CFGR = (RCC_CFGR & ~((0xFu << 4) | (0x7u << 8) | (0x7u << 11))) | (0x4u << 8);

    blink(1);   /* HSE OK */

    for (uint32_t mul = 2; mul <= 9u; mul++) {
        /* 先回 HSI，才能安全改 PLL 倍频 */
        RCC_CFGR &= ~0x3u;
        for (volatile uint32_t i = 0; i < 0x4000u; i++) {
            if (((RCC_CFGR >> 2) & 0x3u) == 0u) { break; }
        }
        g_mul = 1;

        RCC_CR &= ~BIT(24);
        for (volatile uint32_t i = 0; i < 0x4000u; i++) {
            if ((RCC_CR & BIT(25)) == 0u) { break; }
        }

        RCC_CFGR = (RCC_CFGR & ~(0xFu << 18)) | ((mul - 2u) << 18);
        RCC_CR |= BIT(24);

        int locked = 0;
        for (volatile uint32_t i = 0; i < 0x40000u; i++) {
            if (RCC_CR & BIT(25)) { locked = 1; break; }
        }
        if (!locked) {
            for (;;) { blink(mul - 1u); }    /* 锁定失败：重复上一档 */
        }

        RCC_CFGR = (RCC_CFGR & ~0x3u) | 0x2u;
        int sw = 0;
        for (volatile uint32_t i = 0; i < 0x4000u; i++) {
            if (((RCC_CFGR >> 2) & 0x3u) == 2u) { sw = 1; break; }
        }
        if (!sw) {
            RCC_CFGR &= ~0x3u;
            for (;;) { blink(mul - 1u); }    /* 切换失败：重复上一档 */
        }

        g_mul = mul;
        blink(mul);
    }

    for (;;) { blink(9); }   /* 全部通过，72MHz 正常 */
}
