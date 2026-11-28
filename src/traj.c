/*
 * traj.c — smoothstep 轨迹
 */
#include "traj.h"

void traj_init(traj_t *t, int32_t start, int32_t delta, uint32_t dur_ms)
{
    t->start = start;
    t->delta = delta;
    t->dur_ms = (dur_ms == 0u) ? 1u : dur_ms;
}

uint32_t traj_duration_for(int32_t delta, uint32_t vmax, uint32_t min_ms)
{
    uint32_t d = (delta < 0) ? (uint32_t)(-delta) : (uint32_t)delta;
    if (vmax == 0u) {
        return min_ms;
    }
    /* T = 1.5 * d / vmax */
    uint32_t t = (d * 3u) / (2u * vmax);
    if (t < min_ms) {
        t = min_ms;
    }
    return t;
}

int32_t traj_pos(const traj_t *t, uint32_t t_ms)
{
    if (t_ms >= t->dur_ms) {
        return t->start + t->delta;
    }

    float u = (float)t_ms / (float)t->dur_ms;
    float s = u * u * (3.0f - 2.0f * u);      /* 3u² - 2u³ */
    float p = (float)t->delta * s;

    return t->start + (int32_t)(p >= 0.0f ? (p + 0.5f) : (p - 0.5f));
}

int32_t traj_smooth(int32_t delta, uint32_t t_ms, uint32_t dur_ms)
{
    if (dur_ms == 0u || t_ms >= dur_ms) {
        return delta;
    }
    traj_t t = { 0, delta, dur_ms };
    return traj_pos(&t, t_ms) - t.start;
}
