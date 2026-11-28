/*
 * main.c — STM32F103VET6：72MHz + 流水灯 + BeeS 电机状态机
 *
 * 上电先扫描 485 总线上的电机（ID 0..63）：
 *   - 找到：进入 READY，运行灯闪，错误灯灭；
 *   - 没找到：错误灯常亮，每 2 秒重扫一次；
 *   - READY 后每 2 秒探活一次，掉线自动回到扫描。
 *
 * 硬件
 *   X0..X3 = PB5 / PB4 / PC9 / PB3      输入
 *   Y0..Y3 = PC6 / PE9 / PE13 / PE14    输出（流水灯）
 *   PD3    停止开关，高 = 停止
 *   PD0 运行灯、PD1 错误灯（低电平亮）
 *   USART3 PD8/PD9 + PA8(DE)：BeeS 电机总线，默认 500kbps
 *   USART1 PA9/PA10：USB 控制台 115200（可选，不接也能跑）
 */
#include "board.h"
#include "serial.h"
#include "timebase.h"
#include "motor.h"
#include "traj.h"

#define CONSOLE_BAUD     115200u
#define SCAN_TIMEOUT_MS  3u
#define RESCAN_MS        2000u
#define HEALTH_MS        2000u

static uint32_t g_hclk  = 8000000u;
static uint32_t g_pclk1 = 8000000u;
static uint32_t g_pclk2 = 8000000u;

/* ============================ 时钟 ============================ */

static void clock_init(void)
{
    RCC_CR |= BIT(16);
    int hse_ok = 0;
    for (volatile uint32_t i = 0; i < 0x40000u; i++) {
        if (RCC_CR & BIT(17)) { hse_ok = 1; break; }
    }
    if (!hse_ok) {
        return;
    }

    FLASH_ACR = BIT(4) | 2u;
    RCC_CFGR = (RCC_CFGR & ~((0xFu << 4) | (0x7u << 8) | (0x7u << 11)))
             | (0x4u << 8);
    g_pclk1 = 4000000u;

    RCC_CFGR = (RCC_CFGR & ~(BIT(16) | (0xFu << 18))) | BIT(16) | (7u << 18);
    RCC_CR |= BIT(24);

    int pll_ok = 0;
    for (volatile uint32_t i = 0; i < 0x40000u; i++) {
        if (RCC_CR & BIT(25)) { pll_ok = 1; break; }
    }
    if (!pll_ok) {
        return;
    }

    RCC_CFGR = (RCC_CFGR & ~0x3u) | 0x2u;
    for (volatile uint32_t i = 0; i < 0x4000u; i++) {
        if (((RCC_CFGR >> 2) & 0x3u) == 0x2u) {
            g_hclk  = 72000000u;
            g_pclk1 = 36000000u;
            g_pclk2 = 72000000u;
            return;
        }
    }
    RCC_CFGR &= ~0x3u;
}

/* ============================ 应用状态 ============================ */

typedef enum {
    ST_SCAN = 0,
    ST_NO_MOTOR,
    ST_READY,
} app_state_t;

#define MODE_AUTO    0
#define MODE_MANUAL  1
#define MODE_FLOW    2
#define FLOW_STEP_MS 300u

typedef struct {
    uint8_t stable;
    uint8_t cnt;
} din_t;

static din_t      g_x[4];
static uint8_t    g_y[4];
static uint8_t    g_cmd_y[4];
static int        g_run;
static int        g_mode = MODE_FLOW;
static int        g_report;

static unsigned   g_flow_idx;
static unsigned   g_flow_tick;

static app_state_t g_state = ST_SCAN;
static uint32_t    g_state_t;
static uint8_t     g_ids[BEE_ID_MAX];
static int         g_found;
static uint8_t     g_motor_id = 7;

#define LINE_MAX 40
static char    g_line[LINE_MAX];
static uint8_t g_len;

/* ============================ 控制台输出 ============================ */

static void reply(const char *s)
{
    uart_puts(USART1, s);
}

static void reply_i32(int32_t v)
{
    char b[12];
    unsigned n = 0;
    uint32_t m;

    if (v < 0) {
        uart_putc(USART1, '-');
        m = (uint32_t)(-(int64_t)v);
    } else {
        m = (uint32_t)v;
    }
    do {
        b[n++] = (char)('0' + (m % 10u));
        m /= 10u;
    } while (m != 0u && n < sizeof(b));
    while (n != 0u) {
        uart_putc(USART1, b[--n]);
    }
}

static void build_status(char *b)
{
    unsigned n = 0;

    b[n++] = 'X'; b[n++] = '=';
    for (unsigned i = 0; i < 4u; i++) { b[n++] = (char)('0' + g_x[i].stable); }
    b[n++] = ' ';
    b[n++] = 'Y'; b[n++] = '=';
    for (unsigned i = 0; i < 4u; i++) { b[n++] = (char)('0' + g_y[i]); }
    b[n++] = ' ';
    if (g_run) { b[n++] = 'R'; b[n++] = 'U'; b[n++] = 'N'; }
    else       { b[n++] = 'S'; b[n++] = 'T'; b[n++] = 'O'; b[n++] = 'P'; }
    b[n++] = ' ';
    if (g_mode == MODE_AUTO)      { b[n++] = 'A'; b[n++] = 'U'; b[n++] = 'T'; b[n++] = 'O'; }
    else if (g_mode == MODE_FLOW) { b[n++] = 'F'; b[n++] = 'L'; b[n++] = 'O'; b[n++] = 'W'; }
    else                          { b[n++] = 'M'; b[n++] = 'A'; b[n++] = 'N'; }

    b[n++] = ' ';
    if (g_state == ST_READY) {
        b[n++] = 'M';
        b[n++] = (char)('0' + (g_motor_id / 10u));
        b[n++] = (char)('0' + (g_motor_id % 10u));
    } else if (g_state == ST_SCAN) {
        b[n++] = 'S'; b[n++] = 'C'; b[n++] = 'A';
    } else {
        b[n++] = 'N'; b[n++] = 'O'; b[n++] = 'M';
    }

    b[n++] = '\r'; b[n++] = '\n';
    b[n] = '\0';
}

static void reply_status(void)
{
    char b[48];
    build_status(b);
    reply(b);
}

static void reply_help(void)
{
    reply("cmds: ? h scan on off vel pos acc stop read id baud raw\r\n");
    reply("      flow auto manual y0=1 y=1010\r\n");
    reply("      traj <delta> [ms]  sip <pos>\r\n");
    reply("      demo [sync|wave|fan|sin|chase|seq|show] [n] [move_ms] [amp]\r\n");
}

/* ============================ 命令解析 ============================ */

static char lower_ch(char c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}

static int str_eq(const char *a, const char *b)
{
    while (*a != '\0' && *b != '\0') {
        if (lower_ch(*a) != lower_ch(*b)) { return 0; }
        a++;
        b++;
    }
    return (*a == '\0' && *b == '\0');
}

static int parse_i32(const char **p, int32_t *out)
{
    while (**p == ' ') { (*p)++; }
    int neg = 0;
    if (**p == '-') { neg = 1; (*p)++; }
    if (**p < '0' || **p > '9') { return 0; }

    int32_t v = 0;
    while (**p >= '0' && **p <= '9') {
        v = v * 10 + (**p - '0');
        (*p)++;
    }
    *out = neg ? -v : v;
    return 1;
}

static void enter_manual(void)
{
    if (g_mode != MODE_MANUAL) {
        for (unsigned i = 0; i < 4u; i++) { g_cmd_y[i] = g_y[i]; }
        g_mode = MODE_MANUAL;
    }
}

#define TRAJ_PERIOD_MS 10u

/* 同步插补轨迹：把 smoothstep 轨迹每 5ms 一帧推给电机 */
static void run_trajectory(int32_t delta, uint32_t dur_ms)
{
    if (g_state != ST_READY) { reply("ERR NOMOTOR\r\n"); return; }
    if (!g_run) { reply("ERR STOP\r\n"); return; }

    int32_t pos0 = 0;
    if (!bee_getActualPosition(g_motor_id, &pos0)) { reply("TIMEOUT\r\n"); return; }
    if (!bee_setPowerOn(g_motor_id)) { reply("TIMEOUT\r\n"); return; }
    delay_ms(50);

    if (!bee_setInterpolationPositionMode(g_motor_id)) { reply("TIMEOUT\r\n"); return; }
    if (!bee_writeIndex(BEE_IDX_INTERP_TARGET, g_motor_id, pos0)) { reply("TIMEOUT\r\n"); return; }

    /* 同步帧是 32 轴广播：在线电机先填它自己的当前位置，避免被拉回 0 */
    static int32_t slots[32];
    for (unsigned i = 0; i < 32u; i++) { slots[i] = 0; }
    for (int k = 0; k < g_found; k++) {
        uint8_t id = g_ids[k];
        if (id < 32u) {
            int32_t p = 0;
            if (bee_getActualPosition(id, &p)) { slots[id] = p; }
        }
    }
    slots[g_motor_id] = pos0;

    traj_t tr;
    traj_init(&tr, pos0, delta, dur_ms);

    uint32_t t0 = millis();
    uint32_t next = 0;
    uint32_t sent = 0;

    for (;;) {
        uint32_t el = millis() - t0;

        if (!g_run) {
            (void)bee_setPowerOff(g_motor_id);
            reply("ABORT\r\n");
            return;
        }
        if (el >= dur_ms) {
            break;
        }
        if (el >= next) {
            slots[g_motor_id] = traj_pos(&tr, el);
            bee_sendSipFrame(slots);
            sent++;
            next = el + TRAJ_PERIOD_MS;
        }
    }

    slots[g_motor_id] = pos0 + delta;        /* 终点帧 */
    bee_sendSipFrame(slots);
    reply("DONE ");
    reply_i32((int32_t)sent);
    reply("\r\n");
}

/* 8 轴演示：所有在线轴同一帧广播，10ms 一帧
 *   mode 0 sync  同步往返（一起走一圈再回来）
 *   mode 1 wave  波浪（每台错开 100ms）
 *   mode 2 fan   扇形（每台行程递增，0 号不动）
 *   mode 3 sin   正弦行波（绕起点来回摆，相位依次错开）
 *   mode 4 chase 接力（依次走一圈，再一起回来）
 */
static const int16_t kSinQ[64] = {
    0, 25, 49, 74, 98, 122, 147, 171, 195, 219, 243, 267, 290, 314, 337, 360,
    383, 405, 428, 450, 471, 493, 514, 535, 556, 576, 596, 615, 634, 653, 672, 690,
    707, 724, 741, 757, 773, 788, 803, 818, 831, 845, 858, 870, 882, 893, 904, 914,
    924, 933, 942, 950, 957, 964, 970, 976, 981, 985, 989, 992, 995, 997, 999, 1000
};

/* 16 位相位 → -1000..1000 */
static int32_t isin(uint16_t ph)
{
    unsigned q = (unsigned)(ph >> 14);
    unsigned idx = (unsigned)(ph & 0x3FFFu) >> 8;

    int32_t v;
    switch (q) {
    case 0:  v = kSinQ[idx];        break;
    case 1:  v = kSinQ[63u - idx];  break;
    case 2:  v = -kSinQ[idx];       break;
    default: v = -kSinQ[63u - idx]; break;
    }
    return v;
}

/* 0 → 1000 → 0 的平滑来回，周期 2*move_ms */
static uint32_t prof01(uint32_t el, uint32_t cycles, uint32_t move_ms)
{
    uint32_t cyc = move_ms * 2u;
    if (el >= cycles * cyc) {
        return 0u;
    }
    uint32_t tc = el % cyc;
    if (tc < move_ms) {
        return (uint32_t)traj_smooth(1000, tc, move_ms);
    }
    return 1000u - (uint32_t)traj_smooth(1000, tc - move_ms, move_ms);
}

static void run_demo(int mode, uint32_t cycles, uint32_t move_ms, int32_t delta)
{
    if (g_state != ST_READY) { reply("ERR NOMOTOR\r\n"); return; }
    if (!g_run) { reply("ERR STOP\r\n"); return; }

    /* 速度上限 800 pulse/ms（= 8000 pulse / 10ms）。
     * smoothstep 峰值速度 = 1.5·|delta| / T，超了就自动把时长拉长。 */
    {
        uint64_t ad = (delta < 0) ? (uint64_t)(-(int64_t)delta) : (uint64_t)delta;
        uint32_t min_move = (uint32_t)((ad * 3u) / (2u * 800u));
        if (min_move > move_ms) {
            move_ms = min_move;
        }
        if (mode != 3 && mode != 6) {          /* 正弦/呼吸波不是梯形规划，不打这行 */
            uint32_t peak = (uint32_t)((ad * 3u) / (2u * (uint64_t)move_ms));
            reply("SPEED ");
            reply_i32((int32_t)move_ms);
            reply("ms/leg, peak ");
            reply_i32((int32_t)peak);
            reply(" p/ms\r\n");
        }
    }

    const uint32_t phase_ms   = 100u;
    const uint32_t period_ms  = move_ms;          /* 正弦周期跟单程时长走 */
    const uint32_t chase_step = move_ms / 10u;
    const int32_t  sin_amp    = delta / 4;        /* 正弦幅度 = 1/4 行程 */

    static int32_t slots[32];
    static int32_t startp[32];
    uint8_t ids[32];
    int n = 0;

    for (unsigned i = 0; i < 32u; i++) { slots[i] = 0; }

    for (int k = 0; k < g_found && n < 32; k++) {
        uint8_t id = g_ids[k];
        if (id >= 32u) { continue; }
        if (!g_run) { reply("ABORT\r\n"); return; }
        if (!bee_getActualPosition(id, &startp[id])) { continue; }
        if (!bee_setPowerOn(id)) { continue; }
        if (!bee_setInterpolationPositionMode(id)) { continue; }
        (void)bee_writeIndex(BEE_IDX_INTERP_TARGET, id, startp[id]);
        slots[id] = startp[id];
        ids[n++] = id;
    }
    if (n == 0) {
        reply("ERR NOMOTOR\r\n");
        return;
    }
    delay_ms(50);

    uint32_t total;
    switch (mode) {
    case 3:  total = cycles * period_ms; break;
    case 4:  total = (n > 1 ? (uint32_t)(n - 1) * chase_step : 0u) + 2u * move_ms; break;
    case 5:  total = 2u * ((n > 1 ? (uint32_t)(n - 1) : 0u) * (move_ms / 2u) + move_ms); break;
    case 6:  total = 16000u; break;                     /* 呼吸波固定 16s */
    case 1:  total = cycles * 2u * move_ms + (n > 1 ? (uint32_t)(n - 1) * phase_ms : 0u); break;
    default: total = cycles * 2u * move_ms; break;
    }

    uint32_t t0 = millis();
    uint32_t next = 0;
    uint32_t sent = 0;

    for (;;) {
        uint32_t el = millis() - t0;

        if (!g_run) {
            for (int k = 0; k < n; k++) { (void)bee_setPowerOff(ids[k]); }
            reply("ABORT\r\n");
            return;
        }
        if (el >= total) { break; }

        if (el >= next) {
            for (int k = 0; k < n; k++) {
                int32_t s = 0;

                switch (mode) {
                case 1: {   /* 波浪 */
                    uint32_t d = (uint32_t)k * phase_ms;
                    uint32_t tau = (el > d) ? (el - d) : 0u;
                    s = (int32_t)((int64_t)delta * (int32_t)prof01(tau, cycles, move_ms) / 1000);
                    break;
                }
                case 2: {   /* 扇形：0 号不动，最后一路走满一圈 */
                    int32_t amp = (int32_t)((int64_t)delta * (int64_t)(k + 1) / (int64_t)n);
                    s = (int32_t)((int64_t)amp * (int32_t)prof01(el, cycles, move_ms) / 1000);
                    break;
                }
                case 3: {   /* 正弦行波 */
                    uint16_t ph = (uint16_t)(((uint64_t)el * 65536u / period_ms) +
                                             ((uint32_t)k * 8192u));
                    s = (int32_t)((int64_t)sin_amp * isin(ph) / 1000);
                    break;
                }
                case 4: {   /* 接力 */
                    uint32_t start = (uint32_t)k * chase_step;
                    uint32_t done = start + move_ms;
                    uint32_t tf = (n > 1 ? (uint32_t)(n - 1) * chase_step : 0u) + move_ms;

                    if (el < start) {
                        s = 0;
                    } else if (el < done) {
                        s = traj_smooth(delta, el - start, move_ms);
                    } else if (el < tf) {
                        s = delta;
                    } else {
                        s = delta - traj_smooth(delta, el - tf, move_ms);
                    }
                    break;
                }
                case 5: {   /* 流动：前一台走到一半，下一台就起步；再倒序回来 */
                    uint32_t step = move_ms / 2u;
                    uint32_t half = (n > 1 ? (uint32_t)(n - 1) * step : 0u) + move_ms;
                    uint32_t st;

                    if (el < half) {
                        st = (uint32_t)k * step;
                        if (el < st) {
                            s = 0;
                        } else if (el < st + move_ms) {
                            s = traj_smooth(delta, el - st, move_ms);
                        } else {
                            s = delta;
                        }
                    } else {
                        uint32_t el2 = el - half;
                        st = (uint32_t)(n - 1 - k) * step;
                        if (el2 < st) {
                            s = delta;
                        } else if (el2 < st + move_ms) {
                            s = delta - traj_smooth(delta, el2 - st, move_ms);
                        } else {
                            s = 0;
                        }
                    }
                    break;
                }
                case 6: {   /* 呼吸波：幅度逐轴递增，整体包络先涨后落，行波相位错开 45° */
                    uint32_t env;
                    if (el < 3000u) {
                        env = (uint32_t)traj_smooth(1000, el, 3000u);
                    } else if (el < 12000u) {
                        env = 1000u;
                    } else if (el < 16000u) {
                        env = 1000u - (uint32_t)traj_smooth(1000, el - 12000u, 4000u);
                    } else {
                        env = 0u;
                    }

                    int32_t amp = (int32_t)((int64_t)delta * (int64_t)(k + 1) / (int64_t)n);
                    uint16_t ph = (uint16_t)(((uint64_t)el * 65536u / 2000u) +
                                             ((uint32_t)k * 8192u));
                    int32_t v = (int32_t)((int64_t)amp * isin(ph) / 1000);
                    s = (int32_t)((int64_t)v * (int64_t)env / 1000);
                    break;
                }
                default: {  /* 同步 */
                    s = (int32_t)((int64_t)delta * (int32_t)prof01(el, cycles, move_ms) / 1000);
                    break;
                }
                }

                slots[ids[k]] = startp[ids[k]] + s;
            }
            bee_sendSipFrame(slots);
            sent++;
            next = el + 10u;
        }
    }

    for (int k = 0; k < n; k++) { slots[ids[k]] = startp[ids[k]]; }
    bee_sendSipFrame(slots);

    reply("DONE ");
    reply_i32((int32_t)n);
    reply(" axes, ");
    reply_i32((int32_t)sent);
    reply(" frames\r\n");
}

static int handle_motor_cmd(char *cmd, const char *arg)
{
    int32_t v;
    const char *p = arg;

    if (str_eq(cmd, "demo")) {
        char mode[8];
        unsigned mn = 0;
        while (*p != '\0' && *p != ' ' && mn < 7u) { mode[mn++] = *p++; }
        mode[mn] = '\0';
        while (*p == ' ') { p++; }

        int m = 1;                                  /* 默认 wave */
        if (str_eq(mode, "sync"))  { m = 0; }
        if (str_eq(mode, "wave"))  { m = 1; }
        if (str_eq(mode, "fan"))   { m = 2; }
        if (str_eq(mode, "sin"))   { m = 3; }
        if (str_eq(mode, "chase")) { m = 4; }
        if (str_eq(mode, "seq"))   { m = 5; }
        if (str_eq(mode, "flow"))  { m = 5; }
        if (str_eq(mode, "show") || str_eq(mode, "breathe")) { m = 6; }

        int32_t cyc = 3;
        if (!parse_i32(&p, &cyc)) { cyc = 3; }
        if (cyc < 1) { cyc = 1; }
        if (cyc > 10) { cyc = 10; }

        int32_t mv = 0;
        if (!parse_i32(&p, &mv)) { mv = (m == 5) ? 1000 : 600; }
        if (mv < 100) { mv = 100; }
        if (mv > 10000) { mv = 10000; }

        int32_t amp = 0;
        if (!parse_i32(&p, &amp)) { amp = (m == 5) ? 512000 : (m == 6 ? 25600 : 51200); }
        if (amp == 0) { amp = 51200; }

        run_demo(m, (uint32_t)cyc, (uint32_t)mv, amp);
        return 1;
    }

    if (str_eq(cmd, "traj")) {
        int32_t delta, dur;
        if (!parse_i32(&p, &delta)) { reply("ERR ARG\r\n"); return 1; }
        if (!parse_i32(&p, &dur)) {
            dur = (int32_t)traj_duration_for(delta, 2000u, 300u);
        }
        if (dur < 20) { dur = 20; }
        run_trajectory(delta, (uint32_t)dur);
        return 1;
    }

    if (str_eq(cmd, "sip")) {
        if (!parse_i32(&p, &v)) { reply("ERR ARG\r\n"); return 1; }
        if (g_state != ST_READY) { reply("ERR NOMOTOR\r\n"); return 1; }
        int32_t slots[32];
        for (unsigned i = 0; i < 32u; i++) { slots[i] = 0; }
        slots[g_motor_id] = v;
        reply(bee_sendSipFrame(slots) ? "OK\r\n" : "ERR\r\n");
        return 1;
    }

    if (str_eq(cmd, "scan")) {
        g_found = bee_scanDevices(g_ids, BEE_ID_MAX, SCAN_TIMEOUT_MS);
        if (g_found > 0) {
            g_motor_id = g_ids[0];
            g_state = ST_READY;
        } else {
            g_state = ST_NO_MOTOR;
        }
        g_state_t = millis();
        reply("FOUND ");
        reply_i32(g_found);
        for (int i = 0; i < g_found && i < 8; i++) {
            reply(" ");
            reply_i32(g_ids[i]);
        }
        reply("\r\n");
        return 1;
    }

    if (g_state != ST_READY) {
        if (str_eq(cmd, "on") || str_eq(cmd, "off") || str_eq(cmd, "vel") ||
            str_eq(cmd, "pos") || str_eq(cmd, "acc") || str_eq(cmd, "stop") ||
            str_eq(cmd, "read") || str_eq(cmd, "raw")) {
            reply("ERR NOMOTOR\r\n");
            return 1;
        }
    }

    if (str_eq(cmd, "on") || str_eq(cmd, "off")) {
        if (parse_i32(&p, &v)) { g_motor_id = (uint8_t)v; }
        int ok = str_eq(cmd, "on") ? bee_setPowerOn(g_motor_id)
                                   : bee_setPowerOff(g_motor_id);
        reply(ok ? "OK\r\n" : "TIMEOUT\r\n");
        return 1;
    }

    if (str_eq(cmd, "vel")) {
        if (!parse_i32(&p, &v)) { reply("ERR ARG\r\n"); return 1; }
        if (!g_run) { reply("ERR STOP\r\n"); return 1; }
        if ((bee_setVelocityMode(g_motor_id) && bee_setTargetVelocity(g_motor_id, v))) {
            reply("OK VEL "); reply_i32(v); reply("\r\n");
        } else {
            reply("TIMEOUT\r\n");
        }
        return 1;
    }

    if (str_eq(cmd, "pos")) {
        if (!parse_i32(&p, &v)) { reply("ERR ARG\r\n"); return 1; }
        if (!g_run) { reply("ERR STOP\r\n"); return 1; }
        if ((bee_setPositionMode(g_motor_id) && bee_setTargetPosition(g_motor_id, v))) {
            reply("OK POS "); reply_i32(v); reply("\r\n");
        } else {
            reply("TIMEOUT\r\n");
        }
        return 1;
    }

    if (str_eq(cmd, "acc")) {
        if (!parse_i32(&p, &v)) { reply("ERR ARG\r\n"); return 1; }
        reply(bee_setAccTime(g_motor_id, v) ? "OK\r\n" : "TIMEOUT\r\n");
        return 1;
    }

    if (str_eq(cmd, "stop")) {
        if (!g_run) { reply("ERR STOP\r\n"); return 1; }
        reply(bee_setEStopMode(g_motor_id) ? "OK\r\n" : "TIMEOUT\r\n");
        return 1;
    }

    if (str_eq(cmd, "read")) {
        int32_t pos, vel, st;
        if (!(bee_getActualPosition(g_motor_id, &pos) && bee_getActualVelocity(g_motor_id, &vel) && bee_getStatus(g_motor_id, &st))) {
            reply("TIMEOUT\r\n");
            return 1;
        }
        reply("POS "); reply_i32(pos);
        reply(" VEL "); reply_i32(vel);
        reply(" ST 0x");
        for (int sh = 28; sh >= 0; sh -= 4) {
            unsigned d = ((uint32_t)st >> (unsigned)sh) & 0xFu;
            uart_putc(USART1, (char)(d < 10u ? '0' + d : 'A' + d - 10u));
        }
        reply("\r\n");
        return 1;
    }

    if (str_eq(cmd, "id")) {
        if (!parse_i32(&p, &v) || v < 0 || v >= BEE_ID_MAX) {
            reply("ERR ARG\r\n");
            return 1;
        }
        g_motor_id = (uint8_t)v;
        reply("OK ID "); reply_i32(g_motor_id); reply("\r\n");
        return 1;
    }

    if (str_eq(cmd, "baud")) {
        if (!parse_i32(&p, &v) || v < 1200 || v > 3000000) {
            reply("ERR ARG\r\n");
            return 1;
        }
        bee_setBaud((uint32_t)v);
        reply("OK BAUD "); reply_i32(v); reply("\r\n");
        return 1;
    }

    if (str_eq(cmd, "raw")) {
        int32_t func, index, id, data, out;
        if (!parse_i32(&p, &func) || !parse_i32(&p, &index) ||
            !parse_i32(&p, &id) || !parse_i32(&p, &data)) {
            reply("ERR ARG\r\n");
            return 1;
        }
        if (bee_xfer((uint8_t)func, (uint8_t)index, (uint8_t)id, data,
                       &out, 30u)) {
            reply("RX "); reply_i32(out); reply("\r\n");
        } else {
            reply("TIMEOUT\r\n");
        }
        return 1;
    }

    return 0;
}

static void handle_line(char *s)
{
    while (*s == ' ') { s++; }
    if (*s == '\0') { reply_status(); return; }

    if (str_eq(s, "?")) { reply_status(); return; }
    if (str_eq(s, "h") || str_eq(s, "help")) { reply_help(); return; }

    if (str_eq(s, "flow")) {
        g_mode = MODE_FLOW;
        g_flow_idx = 0;
        g_flow_tick = 0;
        g_report = 1;
        reply_status();
        return;
    }
    if (str_eq(s, "auto")) {
        g_mode = MODE_AUTO;
        g_report = 1;
        reply_status();
        return;
    }
    if (str_eq(s, "manual") || str_eq(s, "man")) {
        enter_manual();
        g_report = 1;
        reply_status();
        return;
    }

    if (lower_ch(s[0]) == 'y' && s[1] == '=') {
        uint8_t bits[4];
        int okb = 1;
        for (unsigned i = 0; i < 4u; i++) {
            if (s[2 + i] != '0' && s[2 + i] != '1') { okb = 0; break; }
            bits[i] = (uint8_t)(s[2 + i] - '0');
        }
        if (okb && s[6] == '\0') {
            enter_manual();
            for (unsigned i = 0; i < 4u; i++) { g_cmd_y[i] = bits[i]; }
            g_report = 1;
            reply_status();
        } else {
            reply("ERR\r\n");
        }
        return;
    }

    if (lower_ch(s[0]) == 'y' && s[1] >= '0' && s[1] <= '3' && s[2] == '=') {
        unsigned idx = (unsigned)(s[1] - '0');
        if ((s[3] == '0' || s[3] == '1') && s[4] == '\0') {
            enter_manual();
            g_cmd_y[idx] = (uint8_t)(s[3] - '0');
            g_report = 1;
            reply_status();
        } else {
            reply("ERR\r\n");
        }
        return;
    }

    char cmd[8];
    unsigned n = 0;
    while (*s != '\0' && *s != ' ' && n < (unsigned)(sizeof(cmd) - 1u)) {
        cmd[n++] = *s++;
    }
    cmd[n] = '\0';
    while (*s == ' ') { s++; }

    if (handle_motor_cmd(cmd, s)) {
        g_report = 1;
        return;
    }

    reply("ERR\r\n");
}

static void feed(char c)
{
    if (c == '\r' || c == '\n') {
        if (g_len > 0u) {
            g_line[g_len] = '\0';
            handle_line(g_line);
            g_len = 0;
        }
        return;
    }
    if (c == '\b' || c == 0x7F) {
        if (g_len > 0u) { g_len--; }
        return;
    }
    if ((unsigned char)c < 0x20u || (unsigned char)c > 0x7Eu) {
        g_len = 0;
        return;
    }
    if (g_len < (uint8_t)(LINE_MAX - 1)) {
        g_line[g_len++] = c;
    }
}

/* ============================ 1ms 任务 ============================ */

static void scan_bus(void)
{
    g_found = bee_scanDevices(g_ids, BEE_ID_MAX, SCAN_TIMEOUT_MS);
    g_state_t = millis();
    if (g_found > 0) {
        g_motor_id = g_ids[0];
        g_state = ST_READY;
        if (g_run) {
            (void)bee_setPowerOn(g_motor_id);
        }
    } else {
        g_state = ST_NO_MOTOR;
    }
    g_report = 1;
}

static void app_tick_1ms(void)
{
    int changed = 0;

    for (unsigned i = 0; i < 4u; i++) {
        uint8_t raw = (uint8_t)pin_read(&X_PINS[i]);
        if (raw != g_x[i].stable) {
            if (++g_x[i].cnt >= 5u) {
                g_x[i].stable = raw;
                g_x[i].cnt = 0;
                changed = 1;
            }
        } else {
            g_x[i].cnt = 0;
        }
    }

    int run = !pin_read(&PIN_SWITCH);
    if (run != g_run) {
        g_run = run;
        changed = 1;
        if (g_state == ST_READY) {
            if (!g_run) {
                (void)bee_setPowerOff(g_motor_id);   /* STOP：断使能，电机可自由转动 */
            } else {
                (void)bee_setPowerOn(g_motor_id);    /* RUN：只使能，不自动动作 */
            }
        }
    }

    if (g_mode == MODE_FLOW) {
        if (g_run && g_state == ST_READY) {
            if (++g_flow_tick >= FLOW_STEP_MS) {
                g_flow_tick = 0;
                g_flow_idx = (g_flow_idx + 1u) & 3u;
            }
        } else {
            g_flow_tick = 0;
            g_flow_idx = 0;
        }
    }

    for (unsigned i = 0; i < 4u; i++) {
        uint8_t want;
        if (g_state != ST_READY) {
            want = 0u;
        } else if (g_mode == MODE_FLOW) {
            want = (g_run && i == g_flow_idx) ? 1u : 0u;
        } else if (!g_run) {
            want = 0u;
        } else if (g_mode == MODE_AUTO) {
            want = g_x[i].stable;
        } else {
            want = g_cmd_y[i];
        }
        if (want != g_y[i]) {
            g_y[i] = want;
            pin_write(&Y_PINS[i], want);
        }
    }

    if (changed) {
        g_report = 1;
    }
}


/* ============================ main ============================ */

int main(void)
{
    clock_init();
    timebase_init(g_hclk);
    board_init();

    uart_init(USART1, g_pclk2, CONSOLE_BAUD);
    bee_init(g_pclk1, BEE_BAUD_DEFAULT);

    for (unsigned i = 0; i < 4u; i++) {
        g_x[i].stable = (uint8_t)pin_read(&X_PINS[i]);
        g_x[i].cnt = 0;
        g_y[i] = 0;
        g_cmd_y[i] = 0;
    }
    g_run = !pin_read(&PIN_SWITCH);

    uart_puts(USART1, "\r\nSTM32F103VET6 motor controller (id 7)\r\n");
    uart_puts(USART1, (g_hclk == 72000000u) ? "clock 72MHz\r\n" : "clock 8MHz fallback\r\n");

    scan_bus();                         /* 上电先扫一遍总线 */

    uart_puts(USART1, (g_found > 0) ? "motor found\r\n" : "no motor\r\n");

    uint32_t last_tick = 0;
    uint32_t last_beat = 0;

    for (;;) {
        uint32_t now = millis();

        if (now != last_tick) {
            last_tick = now;
            app_tick_1ms();
        }

        /* ---- 状态机 ---- */
        switch (g_state) {
        case ST_SCAN:
            scan_bus();
            break;
        case ST_NO_MOTOR:
            if ((uint32_t)(now - g_state_t) >= RESCAN_MS) {
                g_state = ST_SCAN;
            }
            break;
        case ST_READY:
            if ((uint32_t)(now - g_state_t) >= HEALTH_MS) {
                g_state_t = now;
                if (!bee_isOnline(g_motor_id, SCAN_TIMEOUT_MS)) {
                    g_state = ST_SCAN;
                    g_report = 1;
                }
            }
            break;
        }

        /* ---- 指示灯 ---- */
        if (g_state == ST_READY) {
            pin_write(&PIN_RUN_LED, ((now / 500u) & 1u) ? 1 : 0);
            pin_write(&PIN_ERR_LED, 1);
        } else {
            /* 没电机（含每次重扫期间）：运行灯灭、错误灯常亮，不再忽明忽暗 */
            pin_write(&PIN_RUN_LED, 1);
            pin_write(&PIN_ERR_LED, 0);
        }

        if (g_report || (uint32_t)(now - last_beat) >= 2000u) {
            g_report = 0;
            last_beat = now;
            reply_status();
        }

        char c;
        if (uart_getc(USART1, &c)) {
            feed(c);
        }
    }
}
