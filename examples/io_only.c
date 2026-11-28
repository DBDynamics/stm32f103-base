/*
 * io_only.c — 第 2 步：72MHz + 全部 GPIO + X→Y 跟随 + 停止开关 + 状态灯
 * 暂时不开串口，用来确认 AFIO / 引脚配置这一层没有问题。
 *
 *   PD0 运行灯：运行中 1Hz 闪（0.5s 亮 / 0.5s 灭）
 *   PD1 错误灯：运行中灭，停止时常亮
 *   PD3 高电平 = 停止，Y 全部拉低
 *   X0..X3（PB5/PB4/PC9/PB3）5ms 消抖后镜像到 Y0..Y3（PC6/PE9/PE13/PE14）
 */
#include "../src/regs.h"
#include "../src/board.h"

static volatile uint32_t g_ms;

void SysTick_Handler(void)
{
    g_ms++;
}

static uint32_t clock_72(void)
{
    RCC_CR |= BIT(16);
    int hse_ok = 0;
    for (volatile uint32_t i = 0; i < 0x40000u; i++) {
        if (RCC_CR & BIT(17)) { hse_ok = 1; break; }
    }
    if (!hse_ok) {
        return 8000000u;
    }

    FLASH_ACR = BIT(4) | 2u;
    RCC_CFGR = (RCC_CFGR & ~((0xFu << 4) | (0x7u << 8) | (0x7u << 11))) | (0x4u << 8);
    RCC_CFGR = (RCC_CFGR & ~(BIT(16) | (0xFu << 18))) | BIT(16) | (7u << 18);
    RCC_CR |= BIT(24);

    int pll_ok = 0;
    for (volatile uint32_t i = 0; i < 0x40000u; i++) {
        if (RCC_CR & BIT(25)) { pll_ok = 1; break; }
    }
    if (!pll_ok) {
        return 8000000u;
    }

    RCC_CFGR = (RCC_CFGR & ~0x3u) | 0x2u;
    for (volatile uint32_t i = 0; i < 0x4000u; i++) {
        if (((RCC_CFGR >> 2) & 0x3u) == 0x2u) { return 72000000u; }
    }
    return 8000000u;
}

typedef struct {
    uint8_t stable;
    uint8_t cnt;
} din_t;

static din_t   g_x[4];
static uint8_t g_y[4];
static int     g_run;

int main(void)
{
    uint32_t hclk = clock_72();

    SYST_RVR = (hclk / 1000u) - 1u;
    SYST_CVR = 0;
    SYST_CSR = BIT(2) | BIT(1) | BIT(0);

    board_init();

    for (unsigned i = 0; i < 4u; i++) {
        g_x[i].stable = (uint8_t)pin_read(&X_PINS[i]);
        g_x[i].cnt = 0;
        g_y[i] = 0;
    }
    g_run = !pin_read(&PIN_SWITCH);

    uint32_t last_tick = 0;

    for (;;) {
        uint32_t now = g_ms;

        if (now != last_tick) {
            last_tick = now;

            for (unsigned i = 0; i < 4u; i++) {
                uint8_t raw = (uint8_t)pin_read(&X_PINS[i]);
                if (raw != g_x[i].stable) {
                    if (++g_x[i].cnt >= 5u) {
                        g_x[i].stable = raw;
                        g_x[i].cnt = 0;
                    }
                } else {
                    g_x[i].cnt = 0;
                }
            }

            g_run = !pin_read(&PIN_SWITCH);

            for (unsigned i = 0; i < 4u; i++) {
                uint8_t v = g_run ? g_x[i].stable : 0u;
                if (v != g_y[i]) {
                    g_y[i] = v;
                    pin_write(&Y_PINS[i], v);
                }
            }
        }

        pin_write(&PIN_RUN_LED, ((now / 500u) & 1u) ? 1 : 0);
        pin_write(&PIN_ERR_LED, g_run ? 1 : 0);
    }
}
