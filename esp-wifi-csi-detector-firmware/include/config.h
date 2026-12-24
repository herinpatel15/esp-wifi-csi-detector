#pragma once
#include "secrets.h" /* CSI_WIFI_SSID, CSI_WIFI_PASSWORD (copy secrets.example.h to secrets.h) */
#define CSI_BAUD 921600
#define CSI_PING_HZ 50
#define CSI_FILTER_BSSID 1
#define CSI_MODE_INFER 1 /* 0 = stream raw CSI (for collect.py), 1 = run the model on the board */
#define CSI_LED_GPIO 2
#define CSI_SMOOTH 0.8f /* weight of the previous answer: higher = steadier count, slower to react */

/* Presence state (hysteresis) on top of the model. P = probability that the room is not empty. */
#define CSI_PRES_ENTER_P 0.60f /* occupied starts when P stays >= this ...        */
#define CSI_PRES_ENTER_N 2     /* ... for this many windows in a row              */
#define CSI_PRES_EXIT_P 0.40f  /* occupied ends when P stays <= this ...          */
#define CSI_PRES_EXIT_N 5      /* ... for this many windows in a row (about 5 s)  */

/* Empty-room calibration: learn the room's normal motion level. Needs the room EMPTY while it runs. */
#define CSI_CALIB_ON_BOOT 0 /* 1 = calibrate right after boot; 0 = only when you send 'c' on the serial port */
#define CSI_CALIB_WINDOWS 15 /* windows to average (about 15 s)                                              */
#define CSI_MOTION_Z 3.0f    /* motion_z above this prints MOTION=1                                          */

static uint8_t s_bssid[6]; /* hardware address of the router */
static volatile bool s_have_bssid = false;

typedef struct
{
    int64_t ts_ms; /* milliseconds since boot */
    int8_t rssi;
    uint8_t n; /* number of subcarriers */
    uint8_t amp[CSI_MAX_SUB];
} csi_item_t;

static QueueHandle_t s_q;
static volatile uint32_t s_q_drops = 0;

static void csi_cb(void *ctx, wifi_csi_info_t *info)
{
    if (!info || !info->buf || info->len < 2)
        return;

#if CSI_FILTER_BSSID
    if (!s_have_bssid || memcmp(info->mac, s_bssid, 6) != 0)
        return;
#endif

    csi_item_t it;
    int n = info->len / 2;
    if (n > CSI_MAX_SUB)
        n = CSI_MAX_SUB;
    it.n = (uint8_t)n;
    it.rssi = info->rx_ctrl.rssi;
    it.ts_ms = esp_timer_get_time() / 1000;

    const int8_t *b = (const int8_t *)info->buf;
    for (int i = 0; i < n; i++)
    {
        int im = b[2 * i];
        int re = b[2 * i + 1];
        if (info->first_word_invalid && i < 2)
        {
            im = 0;
            re = 0;
        }
        int q = (int)(sqrtf((float)(im * im + re * re)) + 0.5f);
        it.amp[i] = (uint8_t)(q > 255 ? 255 : q);
    }

    if (xQueueSend(s_q, &it, 0) != pdTRUE)
        s_q_drops = s_q_drops + 1; /* never wait: count the drop instead */
}