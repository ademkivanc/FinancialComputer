#pragma once

#include <stdint.h>

// OLED SSD1306 128x64 (I2C, 3.3V)
// Avoids ESP32-C3 strapping pins (GPIO 2, 8, 9)
constexpr int8_t PIN_OLED_SDA = 6;
constexpr int8_t PIN_OLED_SCL = 7;
constexpr uint8_t OLED_WIDTH = 128;
constexpr uint8_t OLED_HEIGHT = 64;
constexpr uint8_t OLED_ADDR_PRIMARY = 0x3C;
constexpr uint8_t OLED_ADDR_SECONDARY = 0x3D;
constexpr uint32_t OLED_I2C_FREQ_HZ = 400000;

// MAX98357A I2S Amplifier (8 Ohm 1W mini speaker)
constexpr int8_t PIN_I2S_BCLK = 4;
constexpr int8_t PIN_I2S_LRC = 3;
constexpr int8_t PIN_I2S_DOUT = 1;

// TTP223B Capacitive Touch Button (active HIGH momentary, default A=0/B=0)
constexpr int8_t PIN_TOUCH_BTN = 5;

// Audio parameters (matches VOICE_SAMPLE_RATE in voice_clips_tr.h)
constexpr uint32_t AUDIO_SAMPLE_RATE = 16000;
constexpr uint8_t DEFAULT_SOUND_VOLUME = 85;
constexpr uint8_t MIN_SOUND_VOLUME = 10;
constexpr uint8_t MAX_SOUND_VOLUME = 100;

// Network & Web Portal constants
constexpr const char *AP_SSID = "Mini Finans Kurulum";
constexpr const char *MDNS_HOSTNAME = "finans";
constexpr uint32_t WIFI_CONNECT_TIMEOUT_MS = 15000;
constexpr uint32_t WIFI_RECONNECT_CHECK_MS = 15000;
constexpr uint32_t MDNS_REFRESH_INTERVAL_MS = 60000;
// ESP32-C3 SuperMini ceramic antenna requires reduced TX power (8.5 dBm) for stable RF.
constexpr int8_t WIFI_TX_POWER_LEVEL = 34;  // WIFI_POWER_8_5dBm
constexpr int AP_WIFI_CHANNEL = 1;

// UI & Touch button timing
constexpr uint32_t TOUCH_DEBOUNCE_MS = 40;
constexpr uint32_t TOUCH_COOLDOWN_MS = 350;
constexpr uint32_t TOUCH_RESET_PREVIEW_MS = 2000;
constexpr uint32_t TOUCH_LONG_PRESS_RESET_MS = 10000;
constexpr uint32_t UI_ACTIVE_REFRESH_MS = 500;
constexpr uint32_t UI_IDLE_REFRESH_MS = 10000;
constexpr uint32_t TOAST_DURATION_MS = 2500;

// Watchdog, backoff & heap safety
constexpr uint32_t FINANCE_RETRY_BACKOFF_MS = 15000;
constexpr uint32_t FINANCE_STUCK_TIMEOUT_MS = 45000;
constexpr uint32_t TASK_WDT_TIMEOUT_MS = 30000;
constexpr uint32_t MIN_TLS_CONTIG_HEAP_BYTES = 40960;

// Alarm behavior
constexpr uint32_t ALARM_REPEAT_INTERVAL_MS = 30000;
constexpr uint8_t ALARM_MAX_AUDIO_REPEATS = 1;
constexpr float ALARM_HYSTERESIS_RATIO = 0.002f;

// Finance refresh limits & constants
constexpr uint16_t DEFAULT_REFRESH_INTERVAL_SEC = 120;
constexpr uint16_t MIN_REFRESH_INTERVAL_SEC = 10;
constexpr uint16_t MAX_REFRESH_INTERVAL_SEC = 600;
constexpr float TROY_OUNCE_GRAMS = 31.1034768f;
constexpr const char *SYNTH_GRAM_GOLD_SYMBOL = "GRAM_GOLD_TRY";
