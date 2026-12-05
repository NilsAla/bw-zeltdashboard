#include "hal.h"

#include <Arduino_GFX_Library.h>
#include <TAMC_GT911.h>
#include <Wire.h>
#include <lvgl.h>

#include "config.h"

// ---------------------------------------------------------------------------
//  ST7701S Init (Guition 4848S040) – basiert auf st7701_type1, angepasst:
//    0xCD = 0x00  → kein Rotstich (RGB-Datenreihenfolge korrekt)
//    0x20         → Display NICHT invertiert
// ---------------------------------------------------------------------------
static const uint8_t st7701_bw_init[] = {
    BEGIN_WRITE,
    WRITE_COMMAND_8, 0xFF, WRITE_BYTES, 5, 0x77, 0x01, 0x00, 0x00, 0x10,  // Page 0
    WRITE_C8_D16, 0xC0, 0x3B, 0x00,
    WRITE_C8_D16, 0xC1, 0x0D, 0x02,
    WRITE_C8_D16, 0xC2, 0x31, 0x05,
    WRITE_C8_D8, 0xCD, 0x00,  // <- kein Rotstich
    WRITE_COMMAND_8, 0xB0, WRITE_BYTES, 16,  // Gamma +
    0x00, 0x11, 0x18, 0x0E, 0x11, 0x06, 0x07, 0x08, 0x07, 0x22, 0x04, 0x12, 0x0F, 0xAA, 0x31, 0x18,
    WRITE_COMMAND_8, 0xB1, WRITE_BYTES, 16,  // Gamma -
    0x00, 0x11, 0x19, 0x0E, 0x12, 0x07, 0x08, 0x08, 0x08, 0x22, 0x04, 0x11, 0x11, 0xA9, 0x32, 0x18,

    WRITE_COMMAND_8, 0xFF, WRITE_BYTES, 5, 0x77, 0x01, 0x00, 0x00, 0x11,  // Page 1
    WRITE_C8_D8, 0xB0, 0x60,  // Vop 4.7375 V
    WRITE_C8_D8, 0xB1, 0x32,  // VCOM
    WRITE_C8_D8, 0xB2, 0x07,  // VGH 15 V
    WRITE_C8_D8, 0xB3, 0x80,
    WRITE_C8_D8, 0xB5, 0x49,  // VGL -10.17 V
    WRITE_C8_D8, 0xB7, 0x85,
    WRITE_C8_D8, 0xB8, 0x21,  // AVDD 6.6 / AVCL -4.6
    WRITE_C8_D8, 0xC1, 0x78,
    WRITE_C8_D8, 0xC2, 0x78,
    WRITE_COMMAND_8, 0xE0, WRITE_BYTES, 3, 0x00, 0x1B, 0x02,
    WRITE_COMMAND_8, 0xE1, WRITE_BYTES, 11, 0x08, 0xA0, 0x00, 0x00, 0x07, 0xA0, 0x00, 0x00, 0x00, 0x44, 0x44,
    WRITE_COMMAND_8, 0xE2, WRITE_BYTES, 12, 0x11, 0x11, 0x44, 0x44, 0xED, 0xA0, 0x00, 0x00, 0xEC, 0xA0, 0x00, 0x00,
    WRITE_COMMAND_8, 0xE3, WRITE_BYTES, 4, 0x00, 0x00, 0x11, 0x11,
    WRITE_C8_D16, 0xE4, 0x44, 0x44,
    WRITE_COMMAND_8, 0xE5, WRITE_BYTES, 16,
    0x0A, 0xE9, 0xD8, 0xA0, 0x0C, 0xEB, 0xD8, 0xA0, 0x0E, 0xED, 0xD8, 0xA0, 0x10, 0xEF, 0xD8, 0xA0,
    WRITE_COMMAND_8, 0xE6, WRITE_BYTES, 4, 0x00, 0x00, 0x11, 0x11,
    WRITE_C8_D16, 0xE7, 0x44, 0x44,
    WRITE_COMMAND_8, 0xE8, WRITE_BYTES, 16,
    0x09, 0xE8, 0xD8, 0xA0, 0x0B, 0xEA, 0xD8, 0xA0, 0x0D, 0xEC, 0xD8, 0xA0, 0x0F, 0xEE, 0xD8, 0xA0,
    WRITE_COMMAND_8, 0xEB, WRITE_BYTES, 7, 0x02, 0x00, 0xE4, 0xE4, 0x88, 0x00, 0x40,
    WRITE_C8_D16, 0xEC, 0x3C, 0x00,
    WRITE_COMMAND_8, 0xED, WRITE_BYTES, 16,
    0xAB, 0x89, 0x76, 0x54, 0x02, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x20, 0x45, 0x67, 0x98, 0xBA,

    WRITE_COMMAND_8, 0xFF, WRITE_BYTES, 5, 0x77, 0x01, 0x00, 0x00, 0x13,  // VAP & VAN
    WRITE_C8_D8, 0xE5, 0xE4,
    WRITE_COMMAND_8, 0xFF, WRITE_BYTES, 5, 0x77, 0x01, 0x00, 0x00, 0x00,  // zurück auf Page 0

    WRITE_COMMAND_8, 0x20,    // <- Display Inversion OFF
    WRITE_C8_D8, 0x3A, 0x60,  // RGB666-Interface (16-bit Bus verdrahtet)
    WRITE_COMMAND_8, 0x11,    // Sleep Out
    END_WRITE,
    DELAY, 120,
    BEGIN_WRITE,
    WRITE_COMMAND_8, 0x29,  // Display On
    END_WRITE};

static Arduino_DataBus* s_bus = nullptr;
static Arduino_ESP32RGBPanel* s_panel = nullptr;
static Arduino_RGB_Display* s_gfx = nullptr;
static TAMC_GT911* s_tp = nullptr;

static lv_disp_draw_buf_t s_drawBuf;
static lv_disp_drv_t s_dispDrv;
static lv_indev_drv_t s_indevDrv;

#define DRAW_BUF_LINES 60

// ---------------------------------------------------------------------------
//  Backlight-State
// ---------------------------------------------------------------------------
static bool s_day = true;
static uint32_t s_lastTouch = 0;
static float s_blCur = 0;     // aktueller Wert (0..100)
static float s_blTarget = 0;  // Zielwert
static uint32_t s_lastFade = 0;
static bool s_swallow = false;  // Weck-Berührung nicht als Klick werten

static void bl_write(float pct) {
  const uint32_t maxDuty = (1u << BL_PWM_BITS) - 1;
  // leicht gammakorrigiert → sanfter Fade im unteren Bereich
  float x = pct / 100.0f;
  uint32_t duty = (uint32_t)(x * x * maxDuty + 0.5f);
  if (pct > 0 && duty == 0) duty = 1;
  ledcWrite(BL_LEDC_CH, duty);
}

static float bl_wanted() {
  if (s_day) return BL_DAY_PCT;
  return (millis() - s_lastTouch < BL_NIGHT_TIMEOUT_MS) ? BL_NIGHT_WAKE_PCT : 0;
}

void hal_set_daylight(bool day) {
  if (day != s_day) {
    s_day = day;
    s_lastTouch = millis();  // nach Umschalten noch 20 s sichtbar, dann aus
  }
}

void hal_wake() { s_lastTouch = millis(); }

void hal_loop() {
  s_blTarget = bl_wanted();
  uint32_t now = millis();
  if (now - s_lastFade < BL_FADE_STEP_MS) return;
  s_lastFade = now;
  if (fabsf(s_blCur - s_blTarget) < 0.01f) return;
  // Aufwecken flott, Abdunkeln weich
  float step = (s_blTarget > s_blCur) ? 4.0f : 1.0f;
  if (s_blTarget > s_blCur) s_blCur = min(s_blTarget, s_blCur + step);
  else s_blCur = max(s_blTarget, s_blCur - step);
  bl_write(s_blCur);
}

// ---------------------------------------------------------------------------
//  LVGL Callbacks
// ---------------------------------------------------------------------------
static void disp_flush(lv_disp_drv_t* drv, const lv_area_t* a, lv_color_t* px) {
  s_gfx->draw16bitRGBBitmap(a->x1, a->y1, (uint16_t*)px, a->x2 - a->x1 + 1, a->y2 - a->y1 + 1);
  lv_disp_flush_ready(drv);
}

static void touch_read(lv_indev_drv_t*, lv_indev_data_t* data) {
  s_tp->read();
  if (!(s_tp->isTouched && s_tp->touches > 0)) {
    s_swallow = false;
    data->state = LV_INDEV_STATE_REL;
    return;
  }
  // Bildschirm war (fast) dunkel → nur aufwecken, Berührung schlucken
  bool wasDark = s_blCur < 1.0f && s_blTarget < 1.0f;
  s_lastTouch = millis();
  if (wasDark) s_swallow = true;
  if (s_swallow) {
    data->state = LV_INDEV_STATE_REL;
    return;
  }
  int x = s_tp->points[0].x, y = s_tp->points[0].y;
  data->point.x = constrain(x, 0, LCD_W - 1);
  data->point.y = constrain(y, 0, LCD_H - 1);
  data->state = LV_INDEV_STATE_PR;
}

// ---------------------------------------------------------------------------
void hal_begin() {
  // Backlight zuerst aus – kein Flackern beim Init
  ledcSetup(BL_LEDC_CH, BL_PWM_HZ, BL_PWM_BITS);
  ledcAttachPin(BL_PIN, BL_LEDC_CH);
  ledcWrite(BL_LEDC_CH, 0);

  s_bus = new Arduino_SWSPI(GFX_NOT_DEFINED /*DC*/, LCD_SPI_CS, LCD_SPI_SCK, LCD_SPI_MOSI, GFX_NOT_DEFINED /*MISO*/);
  s_panel = new Arduino_ESP32RGBPanel(
      LCD_DE, LCD_VSYNC, LCD_HSYNC, LCD_PCLK,
      LCD_R0, LCD_R1, LCD_R2, LCD_R3, LCD_R4,
      LCD_G0, LCD_G1, LCD_G2, LCD_G3, LCD_G4, LCD_G5,
      LCD_B0, LCD_B1, LCD_B2, LCD_B3, LCD_B4,
      1 /*hsync_pol*/, 10 /*hsync_fp*/, 8 /*hsync_pw*/, 50 /*hsync_bp*/,
      1 /*vsync_pol*/, 10 /*vsync_fp*/, 8 /*vsync_pw*/, 20 /*vsync_bp*/,
      0 /*pclk_active_neg*/, LCD_PCLK_HZ /*prefer_speed*/);
  s_gfx = new Arduino_RGB_Display(LCD_W, LCD_H, s_panel, 0 /*rot*/, true /*auto_flush*/,
                                  s_bus, GFX_NOT_DEFINED /*RST*/, st7701_bw_init, sizeof(st7701_bw_init));
  if (!s_gfx->begin()) Serial.println("[hal] Display-Init fehlgeschlagen!");
  s_gfx->fillScreen(0x0185);  // ≈ #033028 in RGB565

  // Touch: GT911 hängt je nach Charge auf 0x5D oder 0x14
  Wire.begin(TOUCH_SDA, TOUCH_SCL, 400000);
  uint8_t addr = GT911_ADDR1;
  Wire.beginTransmission(GT911_ADDR1);
  if (Wire.endTransmission() != 0) addr = GT911_ADDR2;
  s_tp = new TAMC_GT911(TOUCH_SDA, TOUCH_SCL, (uint8_t)TOUCH_INT, (uint8_t)TOUCH_RST, LCD_W, LCD_H);
  s_tp->begin(addr);
  s_tp->setRotation(ROTATION_INVERTED);  // = Rohkoordinaten, passt beim 4848S040 1:1
  Serial.printf("[hal] GT911 @0x%02X\n", addr);

  // LVGL
  lv_init();
  size_t bufPx = LCD_W * DRAW_BUF_LINES;
  lv_color_t* buf = (lv_color_t*)heap_caps_malloc(bufPx * sizeof(lv_color_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (!buf) buf = (lv_color_t*)ps_malloc(bufPx * sizeof(lv_color_t));
  lv_disp_draw_buf_init(&s_drawBuf, buf, nullptr, bufPx);

  lv_disp_drv_init(&s_dispDrv);
  s_dispDrv.hor_res = LCD_W;
  s_dispDrv.ver_res = LCD_H;
  s_dispDrv.flush_cb = disp_flush;
  s_dispDrv.draw_buf = &s_drawBuf;
  lv_disp_drv_register(&s_dispDrv);

  lv_indev_drv_init(&s_indevDrv);
  s_indevDrv.type = LV_INDEV_TYPE_POINTER;
  s_indevDrv.read_cb = touch_read;
  lv_indev_drv_register(&s_indevDrv);

  s_lastTouch = millis();
}
