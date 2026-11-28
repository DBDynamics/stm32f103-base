/*
 * startup_stm32f103.c — 向量表 + 复位入口（不依赖 CMSIS 启动文件）
 * 适用 STM32F103xC/D/E（60 个外设中断）
 */
#include <stdint.h>

extern uint32_t _sidata, _sdata, _edata, _sbss, _ebss, _estack;
extern int main(void);

void Reset_Handler(void);
void Default_Handler(void);
void SysTick_Handler(void);
void USART3_IRQHandler(void);

__attribute__((section(".isr_vector"), used))
void (*const g_vectors[16 + 60])(void) = {
    /* ---- 内核异常 ---- */
    (void (*)(void))((uint32_t)&_estack),   /* 0  初始栈顶 */
    Reset_Handler,                          /* 1  Reset */
    Default_Handler,                        /* 2  NMI */
    Default_Handler,                        /* 3  HardFault */
    Default_Handler,                        /* 4  MemManage */
    Default_Handler,                        /* 5  BusFault */
    Default_Handler,                        /* 6  UsageFault */
    0, 0, 0, 0,                             /* 7..10 保留 */
    Default_Handler,                        /* 11 SVCall */
    Default_Handler,                        /* 12 DebugMon */
    0,                                      /* 13 保留 */
    Default_Handler,                        /* 14 PendSV */
    SysTick_Handler,                        /* 15 SysTick */

    /* ---- 外设中断 ---- */
    Default_Handler,   /* 0  WWDG */
    Default_Handler,   /* 1  PVD */
    Default_Handler,   /* 2  TAMPER */
    Default_Handler,   /* 3  RTC */
    Default_Handler,   /* 4  FLASH */
    Default_Handler,   /* 5  RCC */
    Default_Handler,   /* 6  EXTI0 */
    Default_Handler,   /* 7  EXTI1 */
    Default_Handler,   /* 8  EXTI2 */
    Default_Handler,   /* 9  EXTI3 */
    Default_Handler,   /* 10 EXTI4 */
    Default_Handler,   /* 11 DMA1_Channel1 */
    Default_Handler,   /* 12 DMA1_Channel2 */
    Default_Handler,   /* 13 DMA1_Channel3 */
    Default_Handler,   /* 14 DMA1_Channel4 */
    Default_Handler,   /* 15 DMA1_Channel5 */
    Default_Handler,   /* 16 DMA1_Channel6 */
    Default_Handler,   /* 17 DMA1_Channel7 */
    Default_Handler,   /* 18 ADC1_2 */
    Default_Handler,   /* 19 USB_HP_CAN1_TX */
    Default_Handler,   /* 20 USB_LP_CAN1_RX0 */
    Default_Handler,   /* 21 CAN1_RX1 */
    Default_Handler,   /* 22 CAN1_SCE */
    Default_Handler,   /* 23 EXTI9_5 */
    Default_Handler,   /* 24 TIM1_BRK */
    Default_Handler,   /* 25 TIM1_UP */
    Default_Handler,   /* 26 TIM1_TRG_COM */
    Default_Handler,   /* 27 TIM1_CC */
    Default_Handler,   /* 28 TIM2 */
    Default_Handler,   /* 29 TIM3 */
    Default_Handler,   /* 30 TIM4 */
    Default_Handler,   /* 31 I2C1_EV */
    Default_Handler,   /* 32 I2C1_ER */
    Default_Handler,   /* 33 I2C2_EV */
    Default_Handler,   /* 34 I2C2_ER */
    Default_Handler,   /* 35 SPI1 */
    Default_Handler,   /* 36 SPI2 */
    Default_Handler,   /* 37 USART1 */
    Default_Handler,   /* 38 USART2 */
    USART3_IRQHandler, /* 39 USART3：DMA + IDLE 收帧 */
    Default_Handler,   /* 40 EXTI15_10 */
    Default_Handler,   /* 41 RTCAlarm */
    Default_Handler,   /* 42 USBWakeUp */
    Default_Handler,   /* 43 TIM8_BRK */
    Default_Handler,   /* 44 TIM8_UP */
    Default_Handler,   /* 45 TIM8_TRG_COM */
    Default_Handler,   /* 46 TIM8_CC */
    Default_Handler,   /* 47 ADC3 */
    Default_Handler,   /* 48 FSMC */
    Default_Handler,   /* 49 SDIO */
    Default_Handler,   /* 50 TIM5 */
    Default_Handler,   /* 51 SPI3 */
    Default_Handler,   /* 52 UART4 */
    Default_Handler,   /* 53 UART5 */
    Default_Handler,   /* 54 TIM6 */
    Default_Handler,   /* 55 TIM7 */
    Default_Handler,   /* 56 DMA2_Channel1 */
    Default_Handler,   /* 57 DMA2_Channel2 */
    Default_Handler,   /* 58 DMA2_Channel3 */
    Default_Handler,   /* 59 DMA2_Channel4_5 */
};

void Reset_Handler(void)
{
    uint32_t *src = &_sidata;
    uint32_t *dst = &_sdata;

    while (dst < &_edata) {         /* .data 从 Flash 搬到 RAM */
        *dst++ = *src++;
    }
    for (dst = &_sbss; dst < &_ebss; dst++) {   /* .bss 清零 */
        *dst = 0;
    }

    (void)main();
    for (;;) { }
}

void Default_Handler(void)
{
    for (;;) { }
}
