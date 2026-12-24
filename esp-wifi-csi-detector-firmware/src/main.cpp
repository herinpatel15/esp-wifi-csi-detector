#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_timer.h>
#include "csi_features.h" /* before config.h: defines CSI_MAX_SUB */
#include "config.h"
#include "logger.h"
#include "presence.h"
#include <math.h>
#include <string.h>
#include "lwip/ip_addr.h"
#include "ping/ping_sock.h"

/**
 * ==============================================================================
 *  ESP32 WiFi CSI Detector - Log Formatter
 * ==============================================================================
 *  Provides clean, colored, structured serial logging with timestamps and tags.
 *  Levels supported:
 *    - DEBUG   (Gray)
 *    - INFO    (Cyan)
 *    - SUCCESS (Bright Green)
 *    - WARN    (Bright Yellow)
 *    - ERROR   (Bright Red)
 *
 *  Usage:
 *    LOG_INFO("WIFI", "Connecting to SSID: %s", CSI_WIFI_SSID);
 *    LOG_SUCCESS("WIFI", "Connected! IP: %s", WiFi.localIP().toString().c_str());
 *    LOG_DEBUG("CSI", "Packet received, RSSI: %d dBm", -55);
 *    LOG_WARN("CSI", "Packet rate dropped below %d Hz", 40);
 *    LOG_ERROR("WIFI", "Connection lost! Reason: %d", info.wifi_sta_disconnected.reason);
 *
 *  Short aliases also available:
 *    LOGD, LOGI, LOGS, LOGW, LOGE
 * ==============================================================================
 */

static esp_ping_handle_t s_ping = NULL;

// static void csi_cb(void *ctx, wifi_csi_info_t *info)
// {
//   if (!info || !info->buf || info->len < 2)
//     return;
//   if (!s_have_bssid || memcmp(info->mac, s_bssid, 6) != 0)
//     return; /* only packets from the router */

//   int n = info->len / 2; /* 2 bytes per subcarrier */
//   if (n > CSI_MAX_SUB)
//     n = CSI_MAX_SUB;

//   uint8_t amp[CSI_MAX_SUB];
//   const int8_t *b = (const int8_t *)info->buf; /* pairs of (imaginary, real) */
//   for (int i = 0; i < n; i++)
//   {
//     int im = b[2 * i];
//     int re = b[2 * i + 1];
//     if (info->first_word_invalid && i < 2)
//     {
//       im = 0;
//       re = 0;
//     } /* first 4 bytes are junk on some chips */
//     int q = (int)(sqrtf((float)(im * im + re * re)) + 0.5f);
//     amp[i] = (uint8_t)(q > 255 ? 255 : q);
//   }

//   /* temporary debug: print one packet per second */
//   static int count = 0;
//   if (++count % 50 == 0)
//   {
//     LOG_DEBUG("CSI", "len=%d n=%d rssi=%d amp[10..13]=%u,%u,%u,%u\n", info->len, n, info->rx_ctrl.rssi, amp[10], amp[11], amp[12], amp[13]);
//     // Serial.printf("DBG,len=%d n=%d rssi=%d amp[10..13]=%u,%u,%u,%u\n",
//     //               info->len, n, info->rx_ctrl.rssi, amp[10], amp[11], amp[12], amp[13]);
//   }
// }

static void csi_start()
{
  wifi_csi_config_t cfg = {};
  cfg.lltf_en = true; /* use the legacy long training field */
  cfg.htltf_en = false;
  cfg.stbc_htltf2_en = false;
  cfg.ltf_merge_en = true;
  cfg.channel_filter_en = true; /* smooth neighbouring subcarriers */
  cfg.manu_scale = true;
  cfg.shift = true;
  ESP_ERROR_CHECK(esp_wifi_set_csi_config(&cfg));
  ESP_ERROR_CHECK(esp_wifi_set_csi_rx_cb(csi_cb, NULL)); /* set the callback BEFORE enabling */
  ESP_ERROR_CHECK(esp_wifi_set_csi(true));
}

static void stop_ping()
{
  if (s_ping)
  {
    esp_ping_stop(s_ping);
    esp_ping_delete_session(s_ping);
    s_ping = NULL;
  }
}

static void start_ping(uint32_t gw_addr)
{
  if (s_ping)
    return;

  ip_addr_t target;
  memset(&target, 0, sizeof(target));
  ip_addr_set_ip4_u32(&target, gw_addr);

  esp_ping_config_t cfg = ESP_PING_DEFAULT_CONFIG();
  cfg.target_addr = target;
  cfg.count = ESP_PING_COUNT_INFINITE;  /* never stop */
  cfg.interval_ms = 1000 / CSI_PING_HZ; /* 50 Hz -> one ping every 20 ms */
  cfg.timeout_ms = 500;
  cfg.data_size = 8; /* tiny payload */
  cfg.task_stack_size = 3072;

  esp_ping_callbacks_t cbs;
  memset(&cbs, 0, sizeof(cbs));

  if (esp_ping_new_session(&cfg, &cbs, &s_ping) == ESP_OK)
  {
    esp_ping_start(s_ping);
    LOG_INFO("Ping", "pinging router at %d Hz\n", CSI_PING_HZ);
  }
  else
  {
    LOG_WARN("Ping", "failed to start ping");
  }
}

static void on_wifi_event(arduino_event_id_t event, arduino_event_info_t info)
{
  if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED)
  {
    stop_ping();
    s_have_bssid = false;
    LOG_ERROR("WIFI", "STA Disconnected! retrying");
  }
  else if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP)
  {
    LOG_INFO("WIFI", "Got ip, router is %s\n", WiFi.gatewayIP().toString().c_str());
    /* STEP 4: start pinging here */
    delay(500);
    start_ping((uint32_t)WiFi.gatewayIP());
    /* STEP 5: remember the router address here */
    wifi_ap_record_t ap; /* <-- replaces the STEP 5 comment */
    if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK)
    {
      memcpy(s_bssid, ap.bssid, 6);
      s_have_bssid = true;
      Serial.printf("INFO,connected channel=%d rssi=%d\n", ap.primary, ap.rssi);
    }
  }
}

static void wifi_start()
{
  WiFi.onEvent(on_wifi_event);
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  esp_wifi_set_protocol(WIFI_IF_STA, WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N);
  esp_wifi_set_bandwidth(WIFI_IF_STA, WIFI_BW_HT20);
  WiFi.setSleep(false);
  WiFi.begin(CSI_WIFI_SSID, CSI_WIFI_PASSWORD);
}

void setup()
{
  Serial.begin(CSI_BAUD);
#if CSI_LED_GPIO >= 0
  pinMode(CSI_LED_GPIO, OUTPUT);
  digitalWrite(CSI_LED_GPIO, LOW);
#endif
  s_q = xQueueCreate(64, sizeof(csi_item_t));
  wifi_start();
  csi_start();
}

void loop()
{
#if !CSI_MODE_INFER
  static char line[64 + CSI_MAX_SUB * 4];
#else
  static csi_window_t win; /* static memory starts as all zeros, same as csi_window_init */
  static float smooth[MODEL_NCLASS];
  static bool have_smooth = false;
  static int64_t tsr[CSI_WIN]; /* time of each packet in the window, to check the packet rate */
  static int tsh = 0;
  static presence_t pres;
  static bool pres_ready = false;
  if (!pres_ready)
  {
    presence_init(&pres, CSI_PRES_ENTER_P, CSI_PRES_EXIT_P, CSI_PRES_ENTER_N, CSI_PRES_EXIT_N);
#if CSI_CALIB_ON_BOOT
    presence_calib_start(&pres, CSI_CALIB_WINDOWS);
#endif
    pres_ready = true;
  }
  if (Serial.available() && Serial.read() == 'c')
  { /* send 'c' with the room empty to (re)learn the baseline */
    presence_calib_start(&pres, CSI_CALIB_WINDOWS);
    Serial.println("INFO,calibration started: keep the room empty");
  }
#endif
  static int expect_n = 0, mismatch_run = 0;
  static uint32_t pkts = 0, len_drops = 0;
  static int64_t last_stat = esp_timer_get_time() / 1000;

  csi_item_t it;
  if (xQueueReceive(s_q, &it, pdMS_TO_TICKS(1000)) == pdTRUE)
  {
    /* Lock onto the first subcarrier count we see; ignore odd-sized packets. */
    if (expect_n == 0)
      expect_n = it.n;
    if (it.n != expect_n)
    {
      len_drops++;
      if (++mismatch_run >= 20)
      {
        expect_n = it.n;
        mismatch_run = 0;
      }
    }
    else
    {
      mismatch_run = 0;
      pkts++;
#if !CSI_MODE_INFER
      int len = snprintf(line, sizeof(line), "CSI,%lld,%d,%d",
                         (long long)it.ts_ms, it.rssi, it.n);
      for (int i = 0; i < it.n; i++)
        len += snprintf(line + len, sizeof(line) - len, ",%u", it.amp[i]);
      line[len++] = '\n';
      Serial.write((const uint8_t *)line, len); /* one write per packet */
#else
      tsr[tsh] = it.ts_ms;
      tsh = (tsh + 1) % CSI_WIN;
      if (csi_window_push(&win, it.amp, it.n, (float)it.rssi))
      { /* a window is ready; tsr[tsh] is now the oldest packet of it */
        /* Same rule as MIN_SPAN_MS/MAX_SPAN_MS in tools/csi_common.py: 3..5 s for 200 packets.
           Outside it the packet rate was unstable and the features do not match the training data. */
        int64_t span = it.ts_ms - tsr[tsh];
        if (span < CSI_WIN * 15 || span > CSI_WIN * 25)
        {
          Serial.printf("SKIP,%lld,unstable_packet_rate,%lld\n", (long long)it.ts_ms, (long long)span);
        }
        else
        {
        float f[CSI_NFEAT], p[MODEL_NCLASS];
        csi_extract_features(&win, f);
        csi_predict(f, p);

        /* smooth: mix the last answer (weight CSI_SMOOTH) with the new one */
        for (int k = 0; k < MODEL_NCLASS; k++)
          smooth[k] = have_smooth ? CSI_SMOOTH * smooth[k] + (1.0f - CSI_SMOOTH) * p[k] : p[k];
        have_smooth = true;
        int best = 0;
        for (int k = 1; k < MODEL_NCLASS; k++)
          if (smooth[k] > smooth[best])
            best = k;

        Serial.printf("PRED,%lld,%s,%d", (long long)it.ts_ms,
                      MODEL_CLASS_NAMES[best], (int)(100.f * smooth[best]));
        for (int i = 0; i < CSI_NFEAT; i++)
          Serial.printf(",%.3f", f[i]);
        Serial.println();

        /* debounced presence state; if the model has no "empty" class, fall back to the raw answer */
        bool occupied = best != MODEL_EMPTY_CLASS;
        if (MODEL_EMPTY_CLASS >= 0)
        {
          bool was_calibrating = presence_calibrating(&pres);
          occupied = presence_update(&pres, 1.0f - smooth[MODEL_EMPTY_CLASS], f[2]);
          if (was_calibrating && !presence_calibrating(&pres))
            Serial.printf("INFO,calibration done: baseline=%.3f spread=%.3f\n", pres.mu, pres.sd);
        }
        float mz = presence_motion_z(&pres, f[2]);
        if (presence_calibrating(&pres))
          Serial.printf("STATE,%lld,calibrating,0.00,0\n", (long long)it.ts_ms);
        else
          Serial.printf("STATE,%lld,%s,%.2f,%d\n", (long long)it.ts_ms, occupied ? "occupied" : "empty",
                        mz, pres.calibrated && mz > CSI_MOTION_Z);
#if CSI_LED_GPIO >= 0
        digitalWrite(CSI_LED_GPIO, occupied);
#endif
        }
      }
#endif
    }
  }

  int64_t now = esp_timer_get_time() / 1000;
  if (now - last_stat >= 5000)
  { /* health line every 5 s */
    LOG_INFO("STAT", "%u pkts/s,%u queue_drops,%u len_drops\n", (unsigned)(pkts * 1000 / (uint32_t)(now - last_stat)),
             (unsigned)s_q_drops, (unsigned)len_drops);
    // Serial.printf("STAT,%u pkts/s,%u queue_drops,%u len_drops\n",
    //               (unsigned)(pkts * 1000 / (uint32_t)(now - last_stat)),
    //               (unsigned)s_q_drops, (unsigned)len_drops);
    pkts = 0;
    last_stat = now;
  }
}
