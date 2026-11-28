/*
 * motor.h — BeeS 电机协议封装（函数命名对齐 DBDynamics.py 的 BeeS 类）
 *
 * 帧：8 字节 [func][index][id][subid][int32 小端]，无校验
 * 物理：USART3（PD8/PD9）+ PA8 方向脚，默认 500kbps 8N1
 */
#ifndef MOTOR_H
#define MOTOR_H

#include <stdint.h>

/* 物理层 */
#define BEE_BAUD_DEFAULT   500000u
#define BEE_ID_MAX         64
#define BEE_TIMEOUT_DEFAULT 30u

/* 功能码（与固件一致） */
#define BEE_FUNC_READ      0u
#define BEE_FUNC_WRITE     1u
#define BEE_FUNC_READ_OK   2u
#define BEE_FUNC_WRITE_OK  3u
#define BEE_FUNC_OPERATION 4u
#define BEE_FUNC_OPERATION_OK 5u

/* 寄存器索引 */
#define BEE_IDX_BOARD_TYPE 0u
#define BEE_IDX_DEVICE_ID  1u
#define BEE_IDX_CTRL       2u
#define BEE_IDX_MODE       3u
#define BEE_IDX_STATUS     4u
#define BEE_IDX_TARGET_VEL 7u
#define BEE_IDX_ACTUAL_VEL 8u
#define BEE_IDX_TARGET_POS 9u
#define BEE_IDX_ACTUAL_POS 10u
#define BEE_IDX_ACC_TIME   11u
#define BEE_IDX_INTERP_TARGET 12u   /* 同步插补目标位置 */
#define BEE_IDX_CURRENT_BASE 17u
#define BEE_IDX_CURRENT_P  18u
#define BEE_IDX_CURRENT_N  19u
#define BEE_IDX_LED_R      24u
#define BEE_IDX_LED_G      25u
#define BEE_IDX_LED_B      26u
#define BEE_IDX_ESTOP_DEC  40u

/* 控制字位（setPowerOnPro） */
#define BEE_CTRL_ENABLE      0x01
#define BEE_CTRL_LIMIT_SOFT  0x02
#define BEE_CTRL_LIMIT_OFF   0x40
#define BEE_CTRL_AUTO_RECOV  0x80

/* 运行模式 */
#define BEE_MODE_PWM        0
#define BEE_MODE_VELOCITY   21
#define BEE_MODE_POSITION   31
#define BEE_MODE_HOMING     40
#define BEE_MODE_ESTOP_FAST 60
#define BEE_MODE_ESTOP      61

/* 状态字位 */
#define BEE_STATUS_ENABLE   0x01
#define BEE_STATUS_HOMING   0x02
#define BEE_STATUS_REACHED  0x04
#define BEE_STATUS_IO_IN    0x08
#define BEE_STATUS_LIMIT_P  0x10
#define BEE_STATUS_LIMIT_N  0x20
#define BEE_STATUS_ESTOP    0x40

/* ---------------- 初始化 ---------------- */
void     bee_init(uint32_t pclk, uint32_t baud);
void     bee_setBaud(uint32_t baud);
void     bee_setTimeout(uint32_t ms);
uint32_t bee_getTimeout(void);

/* ---------------- 底层 ---------------- */
int bee_xfer(uint8_t func, uint8_t index, uint8_t id, int32_t data,
             int32_t *out, uint32_t timeout_ms);
int bee_readIndex(uint8_t index, uint8_t id, int32_t *out);
int bee_writeIndex(uint8_t index, uint8_t id, int32_t data);

/* ---------------- 与 SDK 同名 ---------------- */
int bee_scanDevices(uint8_t *ids, int max_ids, uint32_t probe_timeout_ms);
int bee_isOnline(uint8_t id, uint32_t timeout_ms);
int bee_getDeviceType(uint8_t id, int32_t *type);

int bee_setPowerOn(uint8_t id);
int bee_setPowerOnPro(uint8_t id, int limit_soft, int limit_off, int auto_recovery);
int bee_setPowerOff(uint8_t id);
int bee_setPowerOffPro(uint8_t id, int limit_soft, int open_loop, int with_break, int limit_off);

int bee_setVelocityMode(uint8_t id);
int bee_setPositionMode(uint8_t id);
int bee_setHomingMode(uint8_t id);
int bee_setInterpolationPositionMode(uint8_t id);
int bee_setEStopMode(uint8_t id);
int bee_setEStopDec(uint8_t id, int32_t dec);

int bee_setTargetVelocity(uint8_t id, int32_t value);
int bee_setTargetPosition(uint8_t id, int32_t value);
int bee_setAccTime(uint8_t id, int32_t ms);

int bee_setRunningCurrent(uint8_t id, int32_t value);
int bee_setKeepingCurrent(uint8_t id, int32_t value);
int bee_setLED(uint8_t id, int32_t r, int32_t g, int32_t b);

int bee_getStatus(uint8_t id, int32_t *status);
int bee_getActualPosition(uint8_t id, int32_t *pos);
int bee_getActualVelocity(uint8_t id, int32_t *vel);
int bee_getTargetPosition(uint8_t id, int32_t *pos);
int bee_getTargetVelocity(uint8_t id, int32_t *vel);

int bee_waitTargetPositionReached(uint8_t id, uint32_t timeout_ms);
int bee_saveParameters(uint8_t id);
int bee_sendSipFrame(const int32_t pos[32]);

#endif
