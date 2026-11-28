/*
 * traj.h — 轨迹规划（smoothstep：起止速度为 0，加速度连续）
 *
 *   s(u) = 3u² - 2u³,  u = t / T
 *   p(t) = start + delta · s(u)
 *
 * 峰值速度 = 1.5 · delta / T，峰值加速度 = 6 · delta / T²。
 * 给定最大速度 vmax 时取 T = 1.5 · |delta| / vmax。
 */
#ifndef TRAJ_H
#define TRAJ_H

#include <stdint.h>

typedef struct {
    int32_t  start;
    int32_t  delta;
    uint32_t dur_ms;
} traj_t;

/* delta：相对起点的位移（pulse）；dur_ms：总时长 */
void    traj_init(traj_t *t, int32_t start, int32_t delta, uint32_t dur_ms);

/* 按最大速度反推时长；vmax 单位 pulse/ms */
uint32_t traj_duration_for(int32_t delta, uint32_t vmax, uint32_t min_ms);

int32_t traj_pos(const traj_t *t, uint32_t t_ms);

/* 0 → delta 的平滑插值（起止速度为 0），dur_ms 内走完 */
int32_t traj_smooth(int32_t delta, uint32_t t_ms, uint32_t dur_ms);

#endif
