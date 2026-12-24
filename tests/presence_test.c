/* Host test for the presence logic. Build and run:
 *   gcc -O1 -Wall -I ../esp-wifi-csi-detector-firmware/include presence_test.c \
 *       ../esp-wifi-csi-detector-firmware/src/presence.c -lm -o presence_test && ./presence_test
 */
#include <stdio.h>
#include <math.h>
#include "presence.h"

static int fails = 0;
#define CHECK(c)                                          \
    do                                                    \
    {                                                     \
        if (!(c))                                         \
        {                                                 \
            printf("FAIL line %d: %s\n", __LINE__, #c);   \
            fails++;                                      \
        }                                                 \
    } while (0)

int main(void)
{
    presence_t p;
    presence_init(&p, 0.6f, 0.4f, 2, 5);

    /* one blip is ignored, two in a row switch on */
    CHECK(!presence_update(&p, 0.9f, 0.f));
    CHECK(!presence_update(&p, 0.1f, 0.f));
    CHECK(!presence_update(&p, 0.9f, 0.f));
    CHECK(presence_update(&p, 0.9f, 0.f));

    /* four low windows are not enough to switch off, the fifth is */
    for (int i = 0; i < 4; i++)
        CHECK(presence_update(&p, 0.1f, 0.f));
    CHECK(!presence_update(&p, 0.1f, 0.f));

    /* values between the thresholds never switch anything */
    for (int i = 0; i < 20; i++)
        CHECK(!presence_update(&p, 0.5f, 0.f));

    /* calibration: baseline 1.0 +- ~0.1 */
    presence_calib_start(&p, 10);
    CHECK(presence_calibrating(&p));
    for (int i = 0; i < 10; i++)
        CHECK(!presence_update(&p, 0.9f, 1.0f + (i % 2 ? 0.1f : -0.1f)));
    CHECK(!presence_calibrating(&p));
    CHECK(p.calibrated);
    CHECK(fabsf(presence_motion_z(&p, 1.0f)) < 0.01f);
    CHECK(presence_motion_z(&p, 1.5f) > 4.f);

    if (!fails)
        printf("OK\n");
    return fails ? 1 : 0;
}
