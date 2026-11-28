/*
 * clock_check.c — 时钟分级自检固件
 *
 * 复位后默认 HSI 8MHz，按阶段推进，用 PD0 的「一组闪几下」报当前阶段：
 *   1 闪 / 组 → HSE 起振 OK，但 PLL 没锁定
 *   2 闪 / 组 → PLL 锁定 OK，但切 SYSCLK 没成功（已退回 HSI）
 *   3 闪 / 组 → 72MHz 切换成功，CPU 在这个频率上活着
 *   PD1 常亮、PD0 灭 → HSE 根本没起振
 *   灯定住不动 → 就在那一步挂了（CPU 停了）
 */
#include "../src/regs.h"
#include "../src/board.h"

void SysTick_Handler(void) { }

static uint32_t g_scale = 1;   /* 切到 72MHz 后按 9 倍补偿延时 */

static void delay_ms(uint32_t ms)
{
    uint32_t n = 1600u * ms * g_scale;
    for (volatile uint32_t i = 0; i < n; i++) { }
}

static void blink_group(unsigned n)
{
    for (unsigned k = 0; k < n; k++) {
        pin_write(&PIN_RUN_LED, 0);
        delay_ms(200);
        pin_write(&PIN_RUN_LED, 1);
        delay_ms(200);
    }
    delay_ms(1200);
}

int main(void)
{
    RCC_APB2ENR |= BIT(5);          /* GPIOD */

    pin_write(&PIN_RUN_LED, 1);
    pin_write(&PIN_ERR_LED, 1);
    pin_cfg(GPIOD, 0, PIN_OUT_PP_2M);
    pin_cfg(GPIOD, 1, PIN_OUT_PP_2M);

    /* ---- 阶段 0：HSE ---- */
    RCC_CR |= BIT(16);
    int ok = 0;
    for (volatile uint32_t i = 0; i < 0x40000u; i++) {
        if ((RCC_CR & BIT(17)) != 0u) { ok = 1; break; }
    }
    if (!ok) {
        pin_write(&PIN_RUN_LED, 1);
        pin_write(&PIN_ERR_LED, 0);    /* PD1 常亮 = HSE 失败 */
        for (;;) { }
    }

    /* ---- 阶段 1：PLL ×9 ---- */
    FLASH_ACR = BIT(4) | BIT(3) | 2u;
    RCC_CFGR = (RCC_CFGR & ~((0xFu << 4) | (0x7u << 8) | (0x7u << 11))) | (0x4u << 8);
    RCC_CFGR = (RCC_CFGR & ~(BIT(16) | (0xFu << 18))) | BIT(16) | (7u << 18);
    RCC_CR |= BIT(24);

    ok = 0;
    for (volatile uint32_t i = 0; i < 0x40000u; i++) {
        if ((RCC_CR & BIT(25)) != 0u) { ok = 1; break; }
    }
    if (!ok) {
        for (;;) { blink_group(1); }
    }

    /* ---- 阶段 2：切换 SYSCLK ---- */
    RCC_CFGR = (RCC_CFGR & ~0x3u) | 0x2u;
    ok = 0;
    for (volatile uint32_t i = 0; i < 0x4000u; i++) {
        if (((RCC_CFGR >> 2) & 0x3u) == 0x2u) { ok = 1; break; }
    }
    if (!ok) {
        RCC_CFGR &= ~0x3u;
        for (;;) { blink_group(2); }
    }

    g_scale = 9;
    for (;;) { blink_group(3); }
}
