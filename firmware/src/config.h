#pragma once
// ============================================================================
//  Blütenwerk Münster e.V. – Growzelt-Panel · zentrale Konfiguration
//  Board: Guition ESP32-S3-4848S040
// ============================================================================
#include <stdint.h>

// ---------------- Display (ST7701S, 16-bit RGB) -----------------------------
#define LCD_W 480
#define LCD_H 480
#define LCD_SPI_CS 39
#define LCD_SPI_SCK 48
#define LCD_SPI_MOSI 47
#define LCD_DE 18
#define LCD_VSYNC 17
#define LCD_HSYNC 16
#define LCD_PCLK 21
#define LCD_R0 11
#define LCD_R1 12
#define LCD_R2 13
#define LCD_R3 14
#define LCD_R4 0
#define LCD_G0 8
#define LCD_G1 20
#define LCD_G2 3
#define LCD_G3 46
#define LCD_G4 9
#define LCD_G5 10
#define LCD_B0 4
#define LCD_B1 5
#define LCD_B2 6
#define LCD_B3 7
#define LCD_B4 15
#define LCD_PCLK_HZ 14000000L  // 14 MHz ≈ 48 fps, stabil auch bei WLAN-Last auf dem PSRAM

// ---------------- Touch (GT911) ---------------------------------------------
#define TOUCH_SDA 19
#define TOUCH_SCL 45
#define TOUCH_INT -1  // nicht verbunden
#define TOUCH_RST -1  // nicht verbunden

// ---------------- Backlight -------------------------------------------------
#define BL_PIN 38
#define BL_PWM_HZ 150
#define BL_PWM_BITS 10
#define BL_LEDC_CH 0
#define BL_DAY_PCT 100        // Lichtphase: volle Helligkeit
#define BL_NIGHT_WAKE_PCT 15  // Dunkelphase: sanft aufwecken
#define BL_NIGHT_TIMEOUT_MS 20000UL
#define BL_FADE_STEP_MS 8

// ---------------- Netzwerk --------------------------------------------------
#define AP_SSID "Bluetenwerk-Panel"
#define AP_PASS "bluetenwerk"  // min. 8 Zeichen (WPA2)
#define MDNS_HOST "grow-panel"
#define WIFI_CONNECT_TIMEOUT_MS 20000UL
#define WIFI_RETRY_MS 60000UL
#define MQTT_RETRY_MS 5000UL
#define MQTT_CLIENT_PREFIX "grow-panel-"
#define TZ_INFO "CET-1CEST,M3.5.0,M10.5.0/3"

// ---------------- MQTT Topics -----------------------------------------------
#define T_BASE "growzelt"
#define T_STATE T_BASE "/state/"
#define T_CMD T_BASE "/cmd/"
#define T_AVAIL T_BASE "/panel/status"

// ---------------- Grow-Logik ------------------------------------------------
#define POTS 6
#define TARGET_PH 5.8f
#define PH_ALARM_LOW 5.5f
#define PH_ALARM_HIGH 6.5f
#define SALT_ON_DELTA 1.0f   // Salzstau ab Δ EC ≥ +1,0
#define SALT_OFF_DELTA 0.3f  // ... bis Δ EC ≤ +0,3
#define CANISTER_HOURS 72
#define PH_PEN_DAYS 14
#define EC_PEN_DAYS 30
#define SAUCER_MIN 30

// ---------------- Farben (Blütenwerk CI) ------------------------------------
#define C_BASE 0x033028
#define C_CARD 0x063D33
#define C_CARD_HI 0x0B4A3F
#define C_LINE 0x0F5446
#define C_GREEN 0xBBFF00
#define C_VIOLET 0xAF81C2
#define C_TEXT 0xF8F7F4
#define C_MUTED 0x8FB3A9
#define C_ALARM 0xFB923C
#define C_NIGHT 0x01211B
