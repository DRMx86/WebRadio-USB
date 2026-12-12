#pragma once
/* vu_led: WS2812/SK6812 LED(s) as an audio status + level (VU) indicator.
 * Adapted from the airplay2-esp32 "led" component, without AirPlay deps.
 * Colours are 0xRRGGBB. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  VU_LED_IDLE,       /* off */
  VU_LED_WIFI_SETUP, /* no Wi-Fi / setup portal: blinks colour_wifi */
  VU_LED_CONNECTING, /* connecting / buffering: steady colour_connecting */
  VU_LED_PAUSED,     /* paused or stopped: steady colour_paused */
  VU_LED_PLAYING,    /* level meter */
} vu_led_state_t;

typedef enum {
  VU_LED_MODE_GRADIENT, /* all LEDs one colour following the level */
  VU_LED_MODE_BAR,      /* bar graph across the LEDs */
  VU_LED_MODE_STEADY,   /* fixed colour_playing */
  VU_LED_MODE_OFF,
} vu_led_mode_t;

typedef enum {
  VU_LED_PALETTE_COOL,      /* violet (quiet) -> blue -> cyan -> green (loud);
                               never red/amber, those mean paused/connecting */
  VU_LED_PALETTE_RAINBOW,   /* blue (quiet) -> green -> red (loud) */
  VU_LED_PALETTE_TWO_COLOR, /* colour_low -> colour_high, blended */
} vu_led_palette_t;

typedef enum { VU_LED_MODEL_WS2812, VU_LED_MODEL_SK6812 } vu_led_model_t;
typedef enum { VU_LED_ORDER_GRB, VU_LED_ORDER_RGB } vu_led_order_t;

typedef struct {
  /* hardware: fixed at vu_led_init() */
  int gpio;
  uint16_t num_leds; /* 1..256 */
  vu_led_model_t model;
  vu_led_order_t order;
  bool boot_test; /* flash red, green, blue once at init (wiring check) */
  /* behaviour: can be changed later with vu_led_apply_config() */
  uint8_t brightness; /* 0-255 maximum */
  uint8_t update_hz;  /* 5-60 meter refresh */
  float floor_db;     /* level shown as dark, e.g. -45 */
  float ceil_db;      /* level shown as full scale, e.g. -6 */
  float fall_db;      /* max meter fall per update, e.g. 1.0 */
  bool auto_range;    /* scale to the recent peak: shows the beat on radio */
  float span_db;      /* auto range: dB below the recent peak shown as dark */
  uint16_t blink_ms;  /* VU_LED_WIFI_SETUP blink half-period */
  vu_led_mode_t mode;
  vu_led_palette_t palette;
  bool reverse;              /* bar fills from the other end */
  uint32_t color_idle;       /* 0 = off */
  uint32_t color_wifi;       /* VU_LED_WIFI_SETUP blink colour (cyan) */
  uint32_t color_connecting; /* connecting; also playing but no audio */
  uint32_t color_paused;     /* paused or stopped */
  uint32_t color_playing;    /* used by VU_LED_MODE_STEADY */
  uint32_t color_low;        /* TWO_COLOR palette, quiet */
  uint32_t color_high;       /* TWO_COLOR palette, loud */
} vu_led_config_t;

#define VU_LED_CONFIG_DEFAULT(g)         \
  {                                      \
      .gpio = (g),                       \
      .num_leds = 1,                     \
      .model = VU_LED_MODEL_WS2812,      \
      .order = VU_LED_ORDER_GRB,         \
      .boot_test = true,                 \
      .brightness = 96,                  \
      .update_hz = 50,                   \
      .floor_db = -45.0f,                \
      .ceil_db = -6.0f,                  \
      .fall_db = 1.0f,                   \
      .auto_range = true,                \
      .span_db = 10.0f,                  \
      .blink_ms = 400,                   \
      .mode = VU_LED_MODE_GRADIENT,      \
      .palette = VU_LED_PALETTE_RAINBOW, \
      .reverse = false,                  \
      .color_idle = 0x000000,            \
      .color_wifi = 0x00FFFF,            \
      .color_connecting = 0xFFA000,      \
      .color_paused = 0xFF0000,          \
      .color_playing = 0x006010,         \
      .color_low = 0x00FF00,             \
      .color_high = 0xFF0000,            \
  }

/* A config filled from menuconfig ("VU LED" menu). */
vu_led_config_t vu_led_config_from_kconfig(void);

/* Call once. Creates the driver and a small task (priority 1). */
esp_err_t vu_led_init(const vu_led_config_t *cfg);

/* Change the behaviour fields at runtime (hardware fields are ignored). */
esp_err_t vu_led_apply_config(const vu_led_config_t *cfg);
void vu_led_set_brightness(uint8_t brightness);

void vu_led_set_state(vu_led_state_t state);

/* Call from the audio path after each successful output write.
 * `samples` = frames * channels (interleaved). Returns at once. */
void vu_led_feed_s16(const int16_t *pcm, size_t samples);
/* 32-bit I2S slots with audio in the top bits (uses slot >> 16). */
void vu_led_feed_s32(const int32_t *pcm, size_t samples);

#ifdef __cplusplus
}
#endif
