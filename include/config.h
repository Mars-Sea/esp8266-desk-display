#pragma once

// Firmware version (shown on the WiFi setup screen)
#define FW_VERSION "0.3.0"

// ---- WiFiManager ----
#define WIFI_PORTAL_AP_NAME "MyClock-Setup"

// Optional WiFi credentials compiled into the firmware. Empty = always use
// the setup portal. To use your own credentials WITHOUT committing them,
// create include/config.local.h (gitignored) with:
//   #pragma once
//   #define DEFAULT_WIFI_SSID "your-ssid"
//   #define DEFAULT_WIFI_PASSWORD "your-password"
#if __has_include("config.local.h")
#include "config.local.h"
#else
#define DEFAULT_WIFI_SSID ""
#define DEFAULT_WIFI_PASSWORD ""
#endif
#define DEFAULT_WIFI_TIMEOUT_MS 15000UL

// ---- Backlight ----
// The panel backlight (TFT_BL, active LOW) is PWM-dimmable. 0 = off, 100 = full.
#define BRIGHTNESS_DEFAULT 100
#define BRIGHTNESS_PWM_FREQ 2000 // Hz; high enough to avoid visible flicker when dim

// ---- Display layout (240x240 ST7789) ----
#define SCREEN_W 240
#define SCREEN_H 240

// ---- Defaults stored in firmware; web settings override these ----
#define DEFAULT_WEATHER_CITY "Shanghai"
#define DEFAULT_OIL_PATH "sichuan/chengdu"
#define DEFAULT_THEME 0

// ---- Night auto-dim (uses NTP time; dims between start and end hour) ----
#define NIGHT_DIM_DEFAULT 1
#define NIGHT_START_HOUR 23
#define NIGHT_END_HOUR 7
#define NIGHT_BRIGHTNESS 10
