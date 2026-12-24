#include "presence.h"

#include <math.h>
#include <string.h>

void presence_init(presence_t *p, float enter_p, float exit_p, int enter_n, int exit_n)
{
    memset(p, 0, sizeof(*p));
    p->enter_p = enter_p;
    p->exit_p = exit_p;
    p->enter_n = enter_n < 1 ? 1 : enter_n;
    p->exit_n = exit_n < 1 ? 1 : exit_n;
}

void presence_calib_start(presence_t *p, int windows)
{
    p->calib_target = windows > 1 ? windows : 2;
    p->calib_left = p->calib_target;
    p->calibrated = false;
    p->sum = 0.0;
    p->sumsq = 0.0;
    p->occupied = false;
    p->run = 0;
}

bool presence_calibrating(const presence_t *p)
{
    return p->calib_left > 0;
}

float presence_motion_z(const presence_t *p, float motion)
{
    if (!p->calibrated)
        return 0.f;
    return (motion - p->mu) / p->sd;
}

static void calib_add(presence_t *p, float motion)
{
    p->sum += motion;
    p->sumsq += (double)motion * motion;
    if (--p->calib_left > 0)
        return;

    double n = (double)p->calib_target;
    double mean = p->sum / n;
    double var = p->sumsq / n - mean * mean;
    float sd = var > 0.0 ? (float)sqrt(var) : 0.f;
    float floor_sd = 0.05f * (float)fabs(mean); /* a very quiet room must not give a huge z */
    if (floor_sd < 1e-3f)
        floor_sd = 1e-3f;
    p->mu = (float)mean;
    p->sd = sd > floor_sd ? sd : floor_sd;
    p->calibrated = true;
}

bool presence_update(presence_t *p, float p_occupied, float motion)
{
    if (p->calib_left > 0)
    {
        calib_add(p, motion);
        return false;
    }

    bool wants_on = p_occupied >= p->enter_p;
    bool wants_off = p_occupied <= p->exit_p;

    if (!p->occupied)
    {
        p->run = wants_on ? p->run + 1 : 0;
        if (p->run >= p->enter_n)
        {
            p->occupied = true;
            p->run = 0;
        }
    }
    else
    {
        p->run = wants_off ? p->run + 1 : 0;
        if (p->run >= p->exit_n)
        {
            p->occupied = false;
            p->run = 0;
        }
    }
    return p->occupied;
}
