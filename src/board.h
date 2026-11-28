/*
 * board.h — 板级引脚表（STM32F103VET6 / LQFP100）
 *
 *   X0 PB5   X1 PB4   X2 PC9   X3 PB3     数字输入
 *   Y0 PC6   Y1 PE9   Y2 PE13 Y3 PE14    数字输出
 *   485 TX PD8 / RX PD9（USART3 完全重映射），方向脚 DE = PA8
 *   USB 串口 TX PA9 / RX PA10（USART1）
 *   停止开关 PD3：高 = 停止
 *   指示灯 PD0 = 运行、PD1 = 错误，低电平点亮
 */
#ifndef BOARD_H
#define BOARD_H

#include "regs.h"

/* GPIO 配置字：CRL/CRH 里的 4 bit，CNF[1:0] << 2 | MODE[1:0] */
#define PIN_IN_FLOAT   0x4u   /* 浮空输入            */
#define PIN_IN_PULL    0x8u   /* 上拉/下拉输入（由 ODR 决定） */
#define PIN_OUT_PP_2M  0x2u   /* 推挽输出 2MHz       */
#define PIN_OUT_PP_50M 0x3u   /* 推挽输出 50MHz      */
#define PIN_AF_PP_50M  0xBu   /* 复用推挽 50MHz      */

typedef struct {
    uint32_t port;   /* GPIOA ... GPIOE */
    uint8_t  pin;    /* 0..15 */
} board_pin_t;

static inline void pin_cfg(uint32_t port, unsigned pin, uint32_t cfg)
{
    volatile uint32_t *cr =
        (volatile uint32_t *)(uintptr_t)(port + (pin < 8u ? 0x00u : 0x04u));
    unsigned sh = (pin & 7u) * 4u;
    *cr = (*cr & ~(0xFu << sh)) | ((cfg & 0xFu) << sh);
}

static inline void pin_write(const board_pin_t *p, int level)
{
    if (level)
        GPIO_BSRR(p->port) = BIT(p->pin);
    else
        GPIO_BSRR(p->port) = BIT(p->pin + 16u);
}

static inline int pin_read(const board_pin_t *p)
{
    return (int)((GPIO_IDR(p->port) >> p->pin) & 1u);
}

/* ---- 引脚表 ---- */
static const board_pin_t X_PINS[4] = {
    { GPIOB, 5 },   /* X0 */
    { GPIOB, 4 },   /* X1 */
    { GPIOC, 9 },   /* X2 */
    { GPIOB, 3 },   /* X3 */
};

static const board_pin_t Y_PINS[4] = {
    { GPIOC, 6  },  /* Y0 */
    { GPIOE, 9  },  /* Y1 */
    { GPIOE, 13 },  /* Y2 */
    { GPIOE, 14 },  /* Y3 */
};

static const board_pin_t PIN_RUN_LED = { GPIOD, 0 };   /* 低电平亮 */
static const board_pin_t PIN_ERR_LED = { GPIOD, 1 };   /* 低电平亮 */
static const board_pin_t PIN_SWITCH  = { GPIOD, 3 };   /* 高电平 = 停止 */
static const board_pin_t PIN_485_DE  = { GPIOA, 8 };   /* 高电平 = 发送 */

/* 板级初始化：开时钟、关 JTAG（保留 SWD）、USART3 重映射、配好全部引脚 */
static inline void board_init(void)
{
    /* AFIO + GPIOA..E + USART1 在 APB2；USART3 在 APB1 */
    RCC_APB2ENR |= BIT(0) | BIT(2) | BIT(3) | BIT(4) | BIT(5) | BIT(6) | BIT(14);
    RCC_APB1ENR |= BIT(18);

    /* SWJ_CFG 是只写位（读回 0），必须和处理 USART3 重映射一起写成一次，
     * 否则第二次读改写会把 SWJ_CFG 写回 0b000，JTAG 又被打开，PB3/PB4 读不到输入。
     *   SWJ_CFG=0b010 关 JTAG、留 SWD；USART3_REMAP=0b11 完全重映射到 PD8/PD9 */
    AFIO_MAPR = (0x2u << 24) | (0x3u << 4);

    /* 输入：X0..X3 下拉，悬空读到低电平 */
    for (unsigned i = 0; i < 4u; i++) {
        GPIO_ODR(X_PINS[i].port) &= ~BIT(X_PINS[i].pin);
        pin_cfg(X_PINS[i].port, X_PINS[i].pin, PIN_IN_PULL);
    }

    /* 停止开关 PD3：下拉，悬空 = 运行；接 3.3V = 停止
     * 需要开路即停（失效安全）时，把下面两行改成 ODR 置 1（上拉）、高电平=停止不变 */
    GPIO_ODR(GPIOD) &= ~BIT(3);
    pin_cfg(GPIOD, 3, PIN_IN_PULL);

    /* 输出：Y0..Y3 推挽，默认低 */
    for (unsigned i = 0; i < 4u; i++) {
        pin_write(&Y_PINS[i], 0);
        pin_cfg(Y_PINS[i].port, Y_PINS[i].pin, PIN_OUT_PP_50M);
    }

    /* 指示灯：低电平亮，先写高（熄灭）再配推挽 */
    pin_write(&PIN_RUN_LED, 1);
    pin_write(&PIN_ERR_LED, 1);
    pin_cfg(PIN_RUN_LED.port, PIN_RUN_LED.pin, PIN_OUT_PP_2M);
    pin_cfg(PIN_ERR_LED.port, PIN_ERR_LED.pin, PIN_OUT_PP_2M);

    /* 485 方向脚：默认接收 */
    pin_write(&PIN_485_DE, 0);
    pin_cfg(PIN_485_DE.port, PIN_485_DE.pin, PIN_OUT_PP_2M);

    /* USART1：PA9 复用推挽，PA10 浮空输入 */
    pin_cfg(GPIOA, 9,  PIN_AF_PP_50M);
    pin_cfg(GPIOA, 10, PIN_IN_FLOAT);

    /* USART3（重映射后）：PD8 复用推挽，PD9 浮空输入 */
    pin_cfg(GPIOD, 8, PIN_AF_PP_50M);
    pin_cfg(GPIOD, 9, PIN_IN_FLOAT);
}

#endif /* BOARD_H */
