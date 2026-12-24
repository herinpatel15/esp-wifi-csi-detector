#pragma once

#include <Arduino.h>
#include <stdarg.h>

/**
 * ==============================================================================
 *  ESP32 WiFi CSI Detector - Log Formatter
 * ==============================================================================
 *  Provides clean, structured serial logging with timestamps and tags
 *  (plain text by default, optional colors via LOG_USE_COLOR).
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

// Available Log Levels
#define LOG_LEVEL_NONE 0
#define LOG_LEVEL_ERROR 1
#define LOG_LEVEL_WARN 2
#define LOG_LEVEL_SUCCESS 3
#define LOG_LEVEL_INFO 4
#define LOG_LEVEL_DEBUG 5

// Active log level threshold (Default: LOG_LEVEL_DEBUG)
#ifndef LOG_LEVEL
#define LOG_LEVEL LOG_LEVEL_DEBUG
#endif

// 0 = plain text (PlatformIO serial monitor shows ANSI codes as "␛[0m" garbage)
// Set to 1 only for terminals that render colors (PuTTY, Tabby, miniterm --raw)
#ifndef LOG_USE_COLOR
#define LOG_USE_COLOR 0
#endif

// ANSI Escape Codes for Colors
#if LOG_USE_COLOR
#define LOG_COLOR_RESET "\033[0m"
#define LOG_COLOR_TIME "\033[0;90m"    // Dark Gray (Timestamp)
#define LOG_COLOR_DEBUG "\033[0;90m"   // Gray
#define LOG_COLOR_INFO "\033[0;36m"    // Cyan
#define LOG_COLOR_SUCCESS "\033[1;32m" // Bright Green
#define LOG_COLOR_WARN "\033[1;33m"    // Bright Yellow
#define LOG_COLOR_ERROR "\033[1;31m"   // Bright Red
#else
#define LOG_COLOR_RESET ""
#define LOG_COLOR_TIME ""
#define LOG_COLOR_DEBUG ""
#define LOG_COLOR_INFO ""
#define LOG_COLOR_SUCCESS ""
#define LOG_COLOR_WARN ""
#define LOG_COLOR_ERROR ""
#endif

namespace Logger
{

  /**
   * Formats and prints the log atomically into Serial to prevent interleaving
   * across different FreeRTOS tasks / dual cores.
   */
  inline void printLog(const char *levelStr, const char *levelColor, const char *tag, const char *format, va_list args)
  {
    char msgBuffer[384];
    vsnprintf(msgBuffer, sizeof(msgBuffer), format, args);

    unsigned long ms = millis();
    unsigned long sec = ms / 1000;
    unsigned long rem_ms = ms % 1000;

    char finalBuffer[512];

    if (tag && tag[0] != '\0')
    {

      snprintf(
          finalBuffer,
          sizeof(finalBuffer),

          "%s[%5lu.%03lu]%s "
          "%s[%-7s]%s "
          "%s[%s]%s "
          "%s\r\n",

          LOG_COLOR_TIME,
          sec,
          rem_ms,
          LOG_COLOR_RESET,

          levelColor,
          levelStr,
          LOG_COLOR_RESET,

          levelColor,
          tag,
          LOG_COLOR_RESET,

          msgBuffer);
    }
    else
    {

      snprintf(
          finalBuffer,
          sizeof(finalBuffer),

          "%s[%5lu.%03lu]%s "
          "%s[%-7s]%s "
          "%s\r\n",

          LOG_COLOR_TIME,
          sec,
          rem_ms,
          LOG_COLOR_RESET,

          levelColor,
          levelStr,
          LOG_COLOR_RESET,

          msgBuffer);
    }

    // char finalBuffer[512];
    // if (tag && tag[0] != '\0') {
    //     snprintf(finalBuffer, sizeof(finalBuffer),
    //              "%s[%4lu.%03lu]%s %s[%-7s]%s %s[%-6s]%s %s\r\n",
    //              LOG_COLOR_TIME, sec, rem_ms, LOG_COLOR_RESET,
    //              levelColor, levelStr, LOG_COLOR_RESET,
    //              levelColor, tag, LOG_COLOR_RESET,
    //              msgBuffer);
    // } else {
    //     snprintf(finalBuffer, sizeof(finalBuffer),
    //              "%s[%4lu.%03lu]%s %s[%-7s]%s %s\r\n",
    //              LOG_COLOR_TIME, sec, rem_ms, LOG_COLOR_RESET,
    //              levelColor, levelStr, LOG_COLOR_RESET,
    //              msgBuffer);
    // }

    Serial.print(finalBuffer);
  }

  inline void debug(const char *tag, const char *format, ...)
  {
    va_list args;
    va_start(args, format);
    printLog("DEBUG", LOG_COLOR_DEBUG, tag, format, args);
    va_end(args);
  }

  inline void info(const char *tag, const char *format, ...)
  {
    va_list args;
    va_start(args, format);
    printLog("INFO", LOG_COLOR_INFO, tag, format, args);
    va_end(args);
  }

  inline void success(const char *tag, const char *format, ...)
  {
    va_list args;
    va_start(args, format);
    printLog("SUCCESS", LOG_COLOR_SUCCESS, tag, format, args);
    va_end(args);
  }

  inline void warn(const char *tag, const char *format, ...)
  {
    va_list args;
    va_start(args, format);
    printLog("WARN", LOG_COLOR_WARN, tag, format, args);
    va_end(args);
  }

  inline void error(const char *tag, const char *format, ...)
  {
    va_list args;
    va_start(args, format);
    printLog("ERROR", LOG_COLOR_ERROR, tag, format, args);
    va_end(args);
  }

  /**
   * Helper to log MAC / BSSID addresses cleanly
   */
  inline void mac(const char *tag, const char *label, const uint8_t *macAddr)
  {
    if (!macAddr)
      return;
    char macStr[18];
    snprintf(macStr, sizeof(macStr), "%02X:%02X:%02X:%02X:%02X:%02X",
             macAddr[0], macAddr[1], macAddr[2], macAddr[3], macAddr[4], macAddr[5]);
    info(tag, "%s: %s", label, macStr);
  }
}

// ------------------------------------------------------------------------------
// Logging Macros (Compiles to nothing if log level is lower than the threshold)
// ------------------------------------------------------------------------------

#if LOG_LEVEL >= LOG_LEVEL_ERROR
#define LOG_ERROR(tag, fmt, ...) Logger::error(tag, fmt, ##__VA_ARGS__)
#define LOGE(tag, fmt, ...) Logger::error(tag, fmt, ##__VA_ARGS__)
#else
#define LOG_ERROR(tag, fmt, ...) ((void)0)
#define LOGE(tag, fmt, ...) ((void)0)
#endif

#if LOG_LEVEL >= LOG_LEVEL_WARN
#define LOG_WARN(tag, fmt, ...) Logger::warn(tag, fmt, ##__VA_ARGS__)
#define LOGW(tag, fmt, ...) Logger::warn(tag, fmt, ##__VA_ARGS__)
#else
#define LOG_WARN(tag, fmt, ...) ((void)0)
#define LOGW(tag, fmt, ...) ((void)0)
#endif

#if LOG_LEVEL >= LOG_LEVEL_SUCCESS
#define LOG_SUCCESS(tag, fmt, ...) Logger::success(tag, fmt, ##__VA_ARGS__)
#define LOGS(tag, fmt, ...) Logger::success(tag, fmt, ##__VA_ARGS__)
#else
#define LOG_SUCCESS(tag, fmt, ...) ((void)0)
#define LOGS(tag, fmt, ...) ((void)0)
#endif

#if LOG_LEVEL >= LOG_LEVEL_INFO
#define LOG_INFO(tag, fmt, ...) Logger::info(tag, fmt, ##__VA_ARGS__)
#define LOGI(tag, fmt, ...) Logger::info(tag, fmt, ##__VA_ARGS__)
#else
#define LOG_INFO(tag, fmt, ...) ((void)0)
#define LOGI(tag, fmt, ...) ((void)0)
#endif

#if LOG_LEVEL >= LOG_LEVEL_DEBUG
#define LOG_DEBUG(tag, fmt, ...) Logger::debug(tag, fmt, ##__VA_ARGS__)
#define LOGD(tag, fmt, ...) Logger::debug(tag, fmt, ##__VA_ARGS__)
#else
#define LOG_DEBUG(tag, fmt, ...) ((void)0)
#define LOGD(tag, fmt, ...) ((void)0)
#endif
