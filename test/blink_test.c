/*
 * blink_test.c — 自检固件：不配时钟、不碰 PD3、不开串口
 *
 * 只做一件事：PD0 与 PD1 交替亮（各约 0.5s），跑在复位默认的 HSI 8MHz 上。
 * 用途：确认「CPU 有没有起来」和「两个灯到底是哪个」，
 *      排除 PLL、SysTick、停止开关、串口这些因素。
 */
#include "../src/regs.h"
#include "../src/board.h"

void SysTick_Handler(void) { }   /* 向量表需要，这里不用 */

static void delay_500ms(void)
{
    /* 8MHz 下每圈约 5 个周期，80 万圈 ≈ 0.5s；精度不重要 */
    for (volatile uint32_t i = 0; i < 800000u; i++) { }
}

int main(void)
{
    RCC_APB2ENR |= BIT(5);       /* GPIOD 时钟 */

    pin_write(&PIN_RUN_LED, 1);  /* 先熄灭（高电平） */
    pin_write(&PIN_ERR_LED, 1);
    pin_cfg(GPIOD, 0, PIN_OUT_PP_2M);
    pin_cfg(GPIOD, 1, PIN_OUT_PP_2M);

    for (;;) {
        pin_write(&PIN_RUN_LED, 0);   /* PD0 亮 */
        pin_write(&PIN_ERR_LED, 1);
        delay_500ms();

        pin_write(&PIN_RUN_LED, 1);
        pin_write(&PIN_ERR_LED, 0);   /* PD1 亮 */
        delay_500ms();
    }
}
