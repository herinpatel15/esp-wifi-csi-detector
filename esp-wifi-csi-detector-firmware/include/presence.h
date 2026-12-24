#pragma once
#include <stdbool.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /*
     * Presence decision on top of the model output.
     *  - Hysteresis: "occupied" starts only after enter_n windows in a row above enter_p, and ends only after
     *    exit_n windows in a row below exit_p. This stops the label and LED from flickering.
     *  - Calibration: learns the normal motion level of the empty room (mean and spread of one motion feature)
     *    and reports how far the current window is from it, in standard deviations (motion_z).
     * Pure C with no hardware calls, so tests/presence_test.c can run it on a PC.
     */
    typedef struct
    {
        float enter_p, exit_p; /* probability thresholds (enter_p > exit_p)  */
        int enter_n, exit_n;   /* consecutive windows needed to switch       */
        bool occupied;
        int run; /* consecutive windows that disagree with the current state */

        int calib_target; /* windows still to collect, 0 = not calibrating */
        int calib_left;
        bool calibrated;
        double sum, sumsq;
        float mu, sd;
    } presence_t;

    void presence_init(presence_t *p, float enter_p, float exit_p, int enter_n, int exit_n);

    /* Start learning the empty-room baseline from the next `windows` windows. Leave the room first. */
    void presence_calib_start(presence_t *p, int windows);
    bool presence_calibrating(const presence_t *p);

    /* How many standard deviations `motion` is above the empty-room baseline. 0 if not calibrated. */
    float presence_motion_z(const presence_t *p, float motion);

    /* Feed one window: p_occupied = probability the room is not empty, motion = the motion feature.
       Returns the (debounced) occupied state. While calibrating the state is held at "empty". */
    bool presence_update(presence_t *p, float p_occupied, float motion);

#ifdef __cplusplus
}
#endif
