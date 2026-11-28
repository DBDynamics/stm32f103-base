/*
 * clk_split.c — 把「晶振」和「PLL/Flash」分开验证
 *
 *   闪 1 下    → HSE 直通 8MHz 能跑（晶振本身没问题）
 *   闪 2 下    → HSI/2 ×16 = 64MHz 能跑（PLL 和 64MHz Flash 时序没问题）
 *   闪 3 下    → HSE ×9 = 72MHz 也能跑（全好了）
 *   PD1 常亮   → 上一步切换失败（已安全停在 HSI）
 *   停住不亮   → 就在上一步挂死了
 *
 * 每一步的顺序与 STM32 标准外设库 SetSysClockTo72() 一致：
 * 先 PRFTBE + 2 等待周期，再 HPRE/PPRE2/PPRE1，再 PLLSRC/PLLMUL，再 PLLON，
 * 最后 SW=PLL 并等 SWS。
 */
#include "../src/regs.h"
#include "../src/board.h"

void SysTick_Handler(void) { }

static uint32_t g_scale = 1;

static void delay_ms(uint32_t ms)
{
    uint32_t n = 1600u * ms * g_scale;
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

static int wait_sws(uint32_t v)
{
    for (volatile uint32_t i = 0; i < 0x4000u; i++) {
        if (((RCC_CFGR >> 2) & 0x3u) == v) { return 1; }
    }
    return 0;
}

static void stop_error(void)
{
    pin_write(&PIN_RUN_LED, 1);
    pin_write(&PIN_ERR_LED, 0);      /* PD1 常亮 */
    for (;;) { }
}

/* 关 PLL 并等它真的关掉 */
static void pll_off(void)
{
    RCC_CR &= ~BIT(24);
    for (volatile uint32_t i = 0; i < 0x4000u; i++) {
        if ((RCC_CR & BIT(25)) == 0u) { break; }
    }
}

int main(void)
{
    RCC_APB2ENR |= BIT(5);

    pin_write(&PIN_RUN_LED, 1);
    pin_write(&PIN_ERR_LED, 1);
    pin_cfg(GPIOD, 0, PIN_OUT_PP_2M);
    pin_cfg(GPIOD, 1, PIN_OUT_PP_2M);

    /* HSE 起振 */
    RCC_CR |= BIT(16);
    int ok = 0;
    for (volatile uint32_t i = 0; i < 0x40000u; i++) {
        if (RCC_CR & BIT(17)) { ok = 1; break; }
    }
    if (!ok) { stop_error(); }

    /* ---- 第 1 步：HSE 直通 8MHz ---- */
    RCC_CFGR = (RCC_CFGR & ~0x3u) | 0x1u;      /* SW = HSE */
    if (!wait_sws(1)) { stop_error(); }
    g_scale = 1;
    blink(1);

    /* 回 HSI */
    RCC_CFGR &= ~0x3u;
    (void)wait_sws(0);
    g_scale = 1;

    /* ---- 第 2 步：HSI/2 ×16 = 64MHz（完全不碰晶振） ---- */
    FLASH_ACR = BIT(4) | 2u;
    RCC_CFGR = (RCC_CFGR & ~((0xFu << 18) | BIT(16) | (0xFu << 4) | (0x7u << 8) | (0x7u << 11)))
             | (0x4u << 8) | (14u << 18);      /* PLLSRC=0 → HSI/2，×16 */
    RCC_CR |= BIT(24);
    ok = 0;
    for (volatile uint32_t i = 0; i < 0x40000u; i++) {
        if (RCC_CR & BIT(25)) { ok = 1; break; }
    }
    if (!ok) { stop_error(); }

    RCC_CFGR = (RCC_CFGR & ~0x3u) | 0x2u;      /* SW = PLL */
    if (!wait_sws(2)) { RCC_CFGR &= ~0x3u; stop_error(); }
    g_scale = 8;
    blink(2);

    /* 回 HSI，准备试 HSE ×9 */
    RCC_CFGR &= ~0x3u;
    (void)wait_sws(0);
    pll_off();
    g_scale = 1;

    /* ---- 第 3 步：HSE ×9 = 72MHz ---- */
    FLASH_ACR = BIT(4) | 2u;
    RCC_CFGR = (RCC_CFGR & ~((0xFu << 18) | BIT(16))) | BIT(16) | (7u << 18);
    RCC_CR |= BIT(24);
    ok = 0;
    for (volatile uint32_t i = 0; i < 0x40000u; i++) {
        if (RCC_CR & BIT(25)) { ok = 1; break; }
    }
    if (!ok) { stop_error(); }

    RCC_CFGR = (RCC_CFGR & ~0x3u) | 0x2u;
    if (!wait_sws(2)) { RCC_CFGR &= ~0x3u; stop_error(); }
    g_scale = 9;

    for (;;) { blink(3); }
}
