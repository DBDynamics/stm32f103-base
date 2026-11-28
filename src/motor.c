/*
 * motor.c — BeeS 协议实现（485 半双工，DMA + IDLE 收帧）
 *
 * 收：DMA1_Channel3 循环搬 USART3_RX，IDLE 中断里算这帧长度；
 *     正好 8 字节才当一帧，且校验 func / index / id / subid。
 * 发：一帧 8 字节，TXE + TC 都等到才释放 DE；每帧之间至少空 1ms。
 */
#include "motor.h"
#include "board.h"
#include "serial.h"
#include "timebase.h"

/* ---- DMA1 Channel3（USART3_RX） ---- */
#define DMA1_CCR3     REG(0x40020030u)
#define DMA1_CNDTR3   REG(0x40020034u)
#define DMA1_CPAR3    REG(0x40020038u)
#define DMA1_CMAR3    REG(0x4002003Cu)

#define MOTOR_DMA_SIZE 64u

static uint8_t  g_dma_buf[MOTOR_DMA_SIZE];
static uint32_t g_dma_pos;

static volatile uint8_t g_rx_frame[8];
static volatile int     g_rx_ready;

static uint32_t g_pclk;
static uint32_t g_baud = BEE_BAUD_DEFAULT;
static uint32_t g_timeout = BEE_TIMEOUT_DEFAULT;

static inline void irq_disable(void) { __asm volatile("cpsid i" ::: "memory"); }
static inline void irq_enable(void)  { __asm volatile("cpsie i" ::: "memory"); }

void bee_setTimeout(uint32_t ms) { g_timeout = ms; }
uint32_t bee_getTimeout(void) { return g_timeout; }

/* ---------------- 初始化 ---------------- */

static void dma_reset(void)
{
    DMA1_CCR3 &= ~BIT(0);
    DMA1_CNDTR3 = MOTOR_DMA_SIZE;
    DMA1_CCR3 |= BIT(0);
    g_dma_pos = 0;
}

void bee_setBaud(uint32_t baud)
{
    g_baud = baud;
    uart_init(USART3, g_pclk, baud);

    USART_CR3(USART3) |= BIT(6);    /* DMAR */
    USART_CR1(USART3) |= BIT(4);    /* IDLEIE */

    irq_disable();
    dma_reset();
    g_rx_ready = 0;
    irq_enable();
}

void bee_init(uint32_t pclk, uint32_t baud)
{
    g_pclk = pclk;

    RCC_AHBENR |= BIT(0);                   /* DMA1 时钟 */
    DMA1_CCR3 = 0;
    DMA1_CPAR3 = USART3 + 0x04u;
    DMA1_CMAR3 = (uint32_t)g_dma_buf;
    DMA1_CNDTR3 = MOTOR_DMA_SIZE;
    DMA1_CCR3 = BIT(7) | BIT(5) | BIT(0);   /* MINC | CIRC | EN */

    REG(0xE000E104u) |= BIT(7);             /* NVIC IRQ39 (USART3) */

    bee_setBaud(baud);
}

/* ---------------- 收帧 ---------------- */

static void motor_on_idle(void)
{
    uint32_t cndtr = DMA1_CNDTR3 & 0xFFFFu;
    uint32_t pos = (MOTOR_DMA_SIZE - cndtr) % MOTOR_DMA_SIZE;
    uint32_t n = (pos + MOTOR_DMA_SIZE - g_dma_pos) % MOTOR_DMA_SIZE;

    g_dma_pos = pos;
    if (n != 8u) {
        return;
    }

    uint32_t start = (pos + MOTOR_DMA_SIZE - 8u) % MOTOR_DMA_SIZE;
    for (unsigned i = 0; i < 8u; i++) {
        g_rx_frame[i] = g_dma_buf[(start + i) % MOTOR_DMA_SIZE];
    }
    g_rx_ready = 1;
}

void USART3_IRQHandler(void)
{
    if (USART_SR(USART3) & BIT(4)) {        /* IDLE */
        (void)USART_SR(USART3);
        (void)USART_DR(USART3);
        motor_on_idle();
    }
}

/* ---------------- 发帧 ---------------- */

static void rs485_send(const uint8_t *p, unsigned n)
{
    uart_flush_rx(USART3);

    pin_write(&PIN_485_DE, 1);
    for (volatile uint32_t i = 0; i < 600u; i++) { }

    for (unsigned i = 0; i < n; i++) {
        uart_putc(USART3, (char)p[i]);
    }
    uart_wait_idle(USART3);

    /* 电机收满 8 字节后立刻回帧，TC 一到马上放手，避免抢总线 */
    pin_write(&PIN_485_DE, 0);
}

/* 同步插补帧：128 字节 = 32 个 int32，直接给整张表；电机取 Data[DeviceID]。
 * 没参与的电机必须填它当前的位置（保持不动），不能填 0。 */
int bee_sendSipFrame(const int32_t pos[32])
{
    uint8_t buf[128];

    for (unsigned i = 0; i < 32u; i++) {
        uint32_t u = (uint32_t)pos[i];
        buf[i * 4u + 0u] = (uint8_t)u;
        buf[i * 4u + 1u] = (uint8_t)(u >> 8);
        buf[i * 4u + 2u] = (uint8_t)(u >> 16);
        buf[i * 4u + 3u] = (uint8_t)(u >> 24);
    }

    rs485_send(buf, sizeof(buf));
    return 1;
}

static uint8_t reply_func_for(uint8_t func)
{
    switch (func) {
    case BEE_FUNC_READ:      return BEE_FUNC_READ_OK;
    case BEE_FUNC_WRITE:     return BEE_FUNC_WRITE_OK;
    case BEE_FUNC_OPERATION: return BEE_FUNC_OPERATION_OK;
    default:                 return (uint8_t)(func + 2u);
    }
}

int bee_xfer(uint8_t func, uint8_t index, uint8_t id, int32_t data,
             int32_t *out, uint32_t timeout_ms)
{
    uint8_t tx[8];
    uint32_t u = (uint32_t)data;

    tx[0] = func;
    tx[1] = index;
    tx[2] = id;
    tx[3] = 0;
    tx[4] = (uint8_t)u;
    tx[5] = (uint8_t)(u >> 8);
    tx[6] = (uint8_t)(u >> 16);
    tx[7] = (uint8_t)(u >> 24);

    irq_disable();
    g_rx_ready = 0;
    irq_enable();

    rs485_send(tx, 8u);

    const uint8_t want = reply_func_for(func);
    uint32_t t0 = millis();
    int32_t val = 0;
    int ok = 0;

    while ((uint32_t)(millis() - t0) < timeout_ms) {
        if (!g_rx_ready) {
            continue;
        }

        uint8_t f[8];
        irq_disable();
        for (unsigned i = 0; i < 8u; i++) { f[i] = g_rx_frame[i]; }
        g_rx_ready = 0;
        irq_enable();

        if (f[0] == want && f[1] == index && f[2] == id && f[3] == 0u) {
            val = (int32_t)((uint32_t)f[4] | ((uint32_t)f[5] << 8) |
                            ((uint32_t)f[6] << 16) | ((uint32_t)f[7] << 24));
            ok = 1;
            break;
        }
    }

    delay_ms(1);        /* 一帧结束后至少空 1ms */

    if (!ok) {
        return 0;
    }
    if (out != 0) {
        *out = val;
    }
    return 1;
}

int bee_readIndex(uint8_t index, uint8_t id, int32_t *out)
{
    return bee_xfer(BEE_FUNC_READ, index, id, 0, out, g_timeout);
}

int bee_writeIndex(uint8_t index, uint8_t id, int32_t data)
{
    int32_t v;
    return bee_xfer(BEE_FUNC_WRITE, index, id, data, &v, g_timeout);
}

/* ---------------- 与 SDK 同名的高层接口 ---------------- */

int bee_isOnline(uint8_t id, uint32_t timeout_ms)
{
    int32_t type = 0;
    if (!bee_xfer(BEE_FUNC_READ, BEE_IDX_BOARD_TYPE, id, 0, &type, timeout_ms)) {
        return 0;
    }
    return type != 0;
}

int bee_scanDevices(uint8_t *ids, int max_ids, uint32_t probe_timeout_ms)
{
    int n = 0;
    for (int id = 0; id < BEE_ID_MAX && n < max_ids; id++) {
        if (bee_isOnline((uint8_t)id, probe_timeout_ms)) {
            ids[n++] = (uint8_t)id;
        }
    }
    return n;
}

int bee_getDeviceType(uint8_t id, int32_t *type)
{
    return bee_readIndex(BEE_IDX_BOARD_TYPE, id, type);
}

int bee_setPowerOn(uint8_t id)
{
    return bee_writeIndex(BEE_IDX_CTRL, id, BEE_CTRL_ENABLE);
}

int bee_setPowerOnPro(uint8_t id, int limit_soft, int limit_off, int auto_recovery)
{
    int32_t v = BEE_CTRL_ENABLE;
    if (limit_soft)   { v |= BEE_CTRL_LIMIT_SOFT; }
    if (limit_off)    { v |= BEE_CTRL_LIMIT_OFF; }
    if (auto_recovery){ v |= BEE_CTRL_AUTO_RECOV; }
    return bee_writeIndex(BEE_IDX_CTRL, id, v);
}

int bee_setPowerOff(uint8_t id)
{
    return bee_writeIndex(BEE_IDX_CTRL, id, 0);
}

int bee_setPowerOffPro(uint8_t id, int limit_soft, int open_loop, int with_break, int limit_off)
{
    int32_t v = 0;
    if (limit_soft) { v |= BEE_CTRL_LIMIT_SOFT; }
    if (open_loop)  { v |= 0x10; }
    if (with_break) { v |= 0x20; }
    if (limit_off)  { v |= BEE_CTRL_LIMIT_OFF; }
    return bee_writeIndex(BEE_IDX_CTRL, id, v);
}

int bee_setVelocityMode(uint8_t id)
{
    return bee_writeIndex(BEE_IDX_MODE, id, BEE_MODE_VELOCITY);
}

int bee_setPositionMode(uint8_t id)
{
    return bee_writeIndex(BEE_IDX_MODE, id, BEE_MODE_POSITION);
}

int bee_setHomingMode(uint8_t id)
{
    return bee_writeIndex(BEE_IDX_MODE, id, BEE_MODE_HOMING);
}

int bee_setInterpolationPositionMode(uint8_t id)
{
    return bee_writeIndex(BEE_IDX_MODE, id, 34);
}

int bee_setEStopMode(uint8_t id)
{
    return bee_writeIndex(BEE_IDX_MODE, id, BEE_MODE_ESTOP);
}

int bee_setEStopDec(uint8_t id, int32_t dec)
{
    return bee_writeIndex(BEE_IDX_ESTOP_DEC, id, dec);
}

int bee_setTargetVelocity(uint8_t id, int32_t value)
{
    return bee_writeIndex(BEE_IDX_TARGET_VEL, id, value);
}

int bee_setTargetPosition(uint8_t id, int32_t value)
{
    return bee_writeIndex(BEE_IDX_TARGET_POS, id, value);
}

int bee_setAccTime(uint8_t id, int32_t ms)
{
    return bee_writeIndex(BEE_IDX_ACC_TIME, id, ms);
}

int bee_setRunningCurrent(uint8_t id, int32_t value)
{
    return bee_writeIndex(BEE_IDX_CURRENT_P, id, value);
}

int bee_setKeepingCurrent(uint8_t id, int32_t value)
{
    return bee_writeIndex(BEE_IDX_CURRENT_N, id, value);
}

int bee_setLED(uint8_t id, int32_t r, int32_t g, int32_t b)
{
    return bee_writeIndex(BEE_IDX_LED_R, id, r) &&
           bee_writeIndex(BEE_IDX_LED_G, id, g) &&
           bee_writeIndex(BEE_IDX_LED_B, id, b);
}

int bee_getStatus(uint8_t id, int32_t *status)
{
    return bee_readIndex(BEE_IDX_STATUS, id, status);
}

int bee_getActualPosition(uint8_t id, int32_t *pos)
{
    return bee_readIndex(BEE_IDX_ACTUAL_POS, id, pos);
}

int bee_getActualVelocity(uint8_t id, int32_t *vel)
{
    return bee_readIndex(BEE_IDX_ACTUAL_VEL, id, vel);
}

int bee_getTargetPosition(uint8_t id, int32_t *pos)
{
    return bee_readIndex(BEE_IDX_TARGET_POS, id, pos);
}

int bee_getTargetVelocity(uint8_t id, int32_t *vel)
{
    return bee_readIndex(BEE_IDX_TARGET_VEL, id, vel);
}

int bee_waitTargetPositionReached(uint8_t id, uint32_t timeout_ms)
{
    uint32_t t0 = millis();
    while ((uint32_t)(millis() - t0) < timeout_ms) {
        int32_t st = 0;
        if (bee_getStatus(id, &st) && (st & BEE_STATUS_REACHED)) {
            return 1;
        }
        delay_ms(2);
    }
    return 0;
}

int bee_saveParameters(uint8_t id)
{
    int32_t v;
    return bee_xfer(BEE_FUNC_OPERATION, 1, id, 1, &v, g_timeout);
}
