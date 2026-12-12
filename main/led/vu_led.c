#include "vu_led.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "led_strip.h"
#include "sdkconfig.h"

#define NO_AUDIO_US   500000 /* no feed for this long => connecting colour */
#define FULL_SCALE_SQ 1073741824.0 /* 32768^2 */

static const char *TAG = "vu_led";

static led_strip_handle_t s_strip;
static vu_led_config_t s_cfg;
static uint16_t s_n;
static uint8_t *s_frame, *s_last; /* n * 3 bytes, R G B */
static bool s_last_valid;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static volatile vu_led_state_t s_state = VU_LED_IDLE;
static uint64_t s_sum_sq, s_samples;
static int64_t s_last_feed_us;

/* ---------- config ---------- */
vu_led_config_t vu_led_config_from_kconfig(void) {
  vu_led_config_t c = {
      .gpio = CONFIG_VU_LED_GPIO,
      .num_leds = CONFIG_VU_LED_NUM_LEDS,
#ifdef CONFIG_VU_LED_MODEL_SK6812
      .model = VU_LED_MODEL_SK6812,
#else
      .model = VU_LED_MODEL_WS2812,
#endif
#ifdef CONFIG_VU_LED_ORDER_RGB
      .order = VU_LED_ORDER_RGB,
#else
      .order = VU_LED_ORDER_GRB,
#endif
#ifdef CONFIG_VU_LED_BOOT_TEST
      .boot_test = true,
#else
      .boot_test = false,
#endif
      .brightness = CONFIG_VU_LED_BRIGHTNESS,
      .update_hz = CONFIG_VU_LED_UPDATE_HZ,
      .floor_db = (float)CONFIG_VU_LED_FLOOR_DB,
      .ceil_db = (float)CONFIG_VU_LED_CEIL_DB,
      .fall_db = CONFIG_VU_LED_FALL_DB_X10 / 10.0f,
#if defined(CONFIG_VU_LED_MODE_BAR)
      .mode = VU_LED_MODE_BAR,
#elif defined(CONFIG_VU_LED_MODE_STEADY)
      .mode = VU_LED_MODE_STEADY,
#elif defined(CONFIG_VU_LED_MODE_OFF)
      .mode = VU_LED_MODE_OFF,
#else
      .mode = VU_LED_MODE_GRADIENT,
#endif
#if defined(CONFIG_VU_LED_PALETTE_TWO_COLOR)
      .palette = VU_LED_PALETTE_TWO_COLOR,
#elif defined(CONFIG_VU_LED_PALETTE_RAINBOW)
      .palette = VU_LED_PALETTE_RAINBOW,
#else
      .palette = VU_LED_PALETTE_COOL,
#endif
#ifdef CONFIG_VU_LED_AUTO_RANGE
      .auto_range = true,
#else
      .auto_range = false,
#endif
      .span_db = (float)CONFIG_VU_LED_AUTO_SPAN_DB,
#ifdef CONFIG_VU_LED_REVERSE
      .reverse = true,
#else
      .reverse = false,
#endif
      .color_idle = CONFIG_VU_LED_COLOR_IDLE,
      .blink_ms = CONFIG_VU_LED_BLINK_MS,
      .color_wifi = CONFIG_VU_LED_COLOR_WIFI,
      .color_connecting = CONFIG_VU_LED_COLOR_CONNECTING,
      .color_paused = CONFIG_VU_LED_COLOR_PAUSED,
      .color_playing = CONFIG_VU_LED_COLOR_PLAYING,
      .color_low = CONFIG_VU_LED_COLOR_LOW,
      .color_high = CONFIG_VU_LED_COLOR_HIGH,
  };
  return c;
}

static bool valid(const vu_led_config_t *c) {
  return c && c->update_hz >= 5 && c->update_hz <= 50 && c->span_db >= 3 &&
         c->ceil_db > c->floor_db && c->ceil_db <= 0 && c->fall_db > 0 &&
         c->blink_ms >= 50;
}

/* ---------- colour helpers ---------- */
static uint32_t hue_rgb(float h) { /* h 0..360, full sat/value */
  float x = h / 60.0f;
  int i = (int)x;
  float f = x - (float)i;
  uint8_t q = (uint8_t)(255.0f * (1.0f - f) + 0.5f);
  uint8_t t = (uint8_t)(255.0f * f + 0.5f);
  switch (i % 6) {
  case 0:
    return (255u << 16) | (t << 8);
  case 1:
    return ((uint32_t)q << 16) | (255u << 8);
  case 2:
    return (255u << 8) | t;
  case 3:
    return ((uint32_t)q << 8) | 255u;
  case 4:
    return ((uint32_t)t << 16) | 255u;
  default:
    return (255u << 16) | q;
  }
}

static uint32_t lerp_rgb(uint32_t a, uint32_t b, float t) {
  uint32_t out = 0;
  for (int sh = 16; sh >= 0; sh -= 8) {
    float ca = (float)((a >> sh) & 255), cb = (float)((b >> sh) & 255);
    out |= (uint32_t)(ca + (cb - ca) * t + 0.5f) << sh;
  }
  return out;
}

static uint32_t palette(const vu_led_config_t *c, float t) {
  if (c->palette == VU_LED_PALETTE_TWO_COLOR)
    return lerp_rgb(c->color_low, c->color_high, t);
  if (c->palette == VU_LED_PALETTE_COOL)
    return hue_rgb(260.0f - 160.0f * t); /* violet .. blue .. cyan .. green */
  return hue_rgb(240.0f * (1.0f - t));
}

/* set LED i to colour * k (0..1) * brightness */
static void put(const vu_led_config_t *c, int i, uint32_t rgb, float k) {
  float s = k * (float)c->brightness / 255.0f;
  s_frame[i * 3 + 0] = (uint8_t)(((rgb >> 16) & 255) * s + 0.5f);
  s_frame[i * 3 + 1] = (uint8_t)(((rgb >> 8) & 255) * s + 0.5f);
  s_frame[i * 3 + 2] = (uint8_t)((rgb & 255) * s + 0.5f);
}

static void fill(const vu_led_config_t *c, uint32_t rgb, float k) {
  for (int i = 0; i < s_n; i++)
    put(c, i, rgb, k);
}

static void flush(void) { /* writes only if the frame changed */
  if (s_last_valid && memcmp(s_frame, s_last, (size_t)s_n * 3) == 0)
    return;
  memcpy(s_last, s_frame, (size_t)s_n * 3);
  s_last_valid = true;
  for (int i = 0; i < s_n; i++)
    led_strip_set_pixel(s_strip, i, s_frame[i * 3], s_frame[i * 3 + 1],
                        s_frame[i * 3 + 2]);
  led_strip_refresh(s_strip);
}

static void draw_meter(const vu_led_config_t *c, float t) {
  if (c->mode == VU_LED_MODE_BAR && s_n > 1) {
    for (int i = 0; i < s_n; i++) {
      int pos = c->reverse ? s_n - 1 - i : i;
      float f = t * (float)s_n - (float)pos;
      f = f < 0 ? 0 : (f > 1 ? 1 : f);
      put(c, i, palette(c, ((float)pos + 0.5f) / (float)s_n), f);
    }
  } else { /* gradient (also bar with 1 LED) */
    /* A little glow at the bottom so a quiet passage is not "off". */
    fill(c, palette(c, t), 0.05f + 0.95f * t * t);
  }
}

/* Red, green, blue for 250 ms each: proves the data pin, the colour order and
 * that the LED follows the frames.  Runs once in vu_led_init(). */
static void boot_test(const vu_led_config_t *c) {
  static const uint32_t colors[] = {0xFF0000, 0x00FF00, 0x0000FF};
  static const char *const names[] = {"red", "green", "blue"};
  for (int i = 0; i < 3; i++) {
    ESP_LOGI(TAG, "LED boot test: %s", names[i]);
    fill(c, colors[i], 1.0f);
    flush();
    vTaskDelay(pdMS_TO_TICKS(250));
  }
  fill(c, 0, 0.0f);
  flush();
  s_last_valid = false;
}

/* ---------- task ---------- */
static void vu_task(void *arg) {
  (void)arg;
  double shown = -INFINITY;
  double ref = -INFINITY; /* auto range: recent peak level */
  for (;;) {
    vu_led_config_t c;
    portENTER_CRITICAL(&s_mux);
    c = s_cfg;
    portEXIT_CRITICAL(&s_mux);

    TickType_t period = pdMS_TO_TICKS(1000 / c.update_hz);
    vTaskDelay(period ? period : 1);

    vu_led_state_t st = s_state;
    if (st != VU_LED_PLAYING) {
      ref = -INFINITY;
    }
    if (st == VU_LED_IDLE) {
      shown = -INFINITY;
      fill(&c, c.color_idle, 1.0f);
      flush();
      continue;
    }
    if (st == VU_LED_WIFI_SETUP) { /* blink like Bluetooth pairing */
      shown = -INFINITY;
      bool on = (esp_timer_get_time() / 1000 / c.blink_ms) % 2 == 0;
      fill(&c, c.color_wifi, on ? 1.0f : 0.0f);
      flush();
      continue;
    }
    if (st == VU_LED_CONNECTING) {
      shown = -INFINITY;
      fill(&c, c.color_connecting, 1.0f);
      flush();
      continue;
    }
    if (st == VU_LED_PAUSED) {
      shown = -INFINITY;
      fill(&c, c.color_paused, 1.0f);
      flush();
      continue;
    }
    /* PLAYING */
    if (c.mode == VU_LED_MODE_OFF) {
      fill(&c, 0, 0);
      flush();
      continue;
    }
    if (c.mode == VU_LED_MODE_STEADY) {
      fill(&c, c.color_playing, 1.0f);
      flush();
      continue;
    }

    uint64_t sum, n;
    int64_t last;
    portENTER_CRITICAL(&s_mux);
    sum = s_sum_sq;
    n = s_samples;
    last = s_last_feed_us;
    s_sum_sq = 0;
    s_samples = 0;
    portEXIT_CRITICAL(&s_mux);

    int64_t now = esp_timer_get_time();
    if (last == 0 || now - last > NO_AUDIO_US) {
      shown = -INFINITY;
      fill(&c, c.color_connecting, 1.0f);
      flush();
      continue;
    }
    if (n == 0)
      continue; /* no new data this tick: keep what is shown */

    double level = sum ? 10.0 * log10(((double)sum / (double)n) / FULL_SCALE_SQ)
                       : -INFINITY;
    double held = shown - c.fall_db;
    shown = level > held ? level : held;

    double lo = c.floor_db;
    double hi = c.ceil_db;
    if (c.auto_range) {
      /* Follow the recent peak: up at once, down about 3 dB per second, so
       * the meter always spans span_db below the peak.  Radio is compressed
       * to a few dB; without this the colour would hardly ever change. */
      double decay = 3.0 / (double)c.update_hz;
      if (!(ref > shown - decay)) {
        ref = shown;
      } else {
        ref -= decay;
      }
      if (ref < c.floor_db + 6.0) {
        ref = c.floor_db + 6.0; /* quiet or silent: do not amplify noise */
      }
      hi = ref;
      lo = ref - c.span_db;
      if (lo < c.floor_db) {
        lo = c.floor_db;
      }
    }
    float t = (float)((shown - lo) / (hi - lo));
    t = !(t > 0.0f) ? 0.0f : (t > 1.0f ? 1.0f : t);
    draw_meter(&c, t);
    flush();
  }
}

/* ---------- public API ---------- */
esp_err_t vu_led_init(const vu_led_config_t *cfg) {
  if (!valid(cfg) || cfg->num_leds < 1 || cfg->num_leds > 256)
    return ESP_ERR_INVALID_ARG;
  if (s_strip)
    return ESP_ERR_INVALID_STATE;
  s_cfg = *cfg;
  s_n = cfg->num_leds;

  s_frame = calloc(s_n, 3);
  s_last = calloc(s_n, 3);
  if (!s_frame || !s_last)
    return ESP_ERR_NO_MEM;

  led_strip_config_t strip_cfg = {
      .strip_gpio_num = cfg->gpio,
      .max_leds = s_n,
      .led_model = cfg->model == VU_LED_MODEL_SK6812 ? LED_MODEL_SK6812
                                                     : LED_MODEL_WS2812,
      .color_component_format = cfg->order == VU_LED_ORDER_RGB
                                    ? LED_STRIP_COLOR_COMPONENT_FMT_RGB
                                    : LED_STRIP_COLOR_COMPONENT_FMT_GRB,
      .flags = {.invert_out = false},
  };
  led_strip_rmt_config_t rmt_cfg = {
      .clk_src = RMT_CLK_SRC_DEFAULT,
      .resolution_hz = 10 * 1000 * 1000,
      .flags = {.with_dma = false},
  };
  esp_err_t err = led_strip_new_rmt_device(&strip_cfg, &rmt_cfg, &s_strip);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "LED init on GPIO %d failed: %s", cfg->gpio,
             esp_err_to_name(err));
    s_strip = NULL;
    return err;
  }
  led_strip_clear(s_strip);
  if (cfg->boot_test) {
    boot_test(&s_cfg);
  }
  if (xTaskCreate(vu_task, "vu_led", 4096, NULL, 1, NULL) != pdPASS)
    return ESP_ERR_NO_MEM;
  ESP_LOGI(TAG, "%d LED(s) on GPIO %d, brightness %d, %d Hz", s_n, cfg->gpio,
           cfg->brightness, cfg->update_hz);
  return ESP_OK;
}

esp_err_t vu_led_apply_config(const vu_led_config_t *cfg) {
  if (!valid(cfg))
    return ESP_ERR_INVALID_ARG;
  vu_led_config_t n = *cfg;
  portENTER_CRITICAL(&s_mux);
  n.gpio = s_cfg.gpio;
  n.num_leds = s_cfg.num_leds;
  n.model = s_cfg.model;
  n.order = s_cfg.order;
  s_cfg = n;
  portEXIT_CRITICAL(&s_mux);
  return ESP_OK;
}

void vu_led_set_brightness(uint8_t b) {
  portENTER_CRITICAL(&s_mux);
  s_cfg.brightness = b;
  portEXIT_CRITICAL(&s_mux);
}

void vu_led_set_state(vu_led_state_t state) {
  if (state == VU_LED_PLAYING && s_state != VU_LED_PLAYING) {
    portENTER_CRITICAL(&s_mux);
    s_sum_sq = 0;
    s_samples = 0;
    s_last_feed_us = 0;
    portEXIT_CRITICAL(&s_mux);
  }
  s_state = state;
}

static inline void accumulate(uint64_t sum, size_t n) {
  int64_t now = esp_timer_get_time();
  portENTER_CRITICAL(&s_mux);
  s_sum_sq += sum;
  s_samples += n;
  s_last_feed_us = now;
  portEXIT_CRITICAL(&s_mux);
}

void vu_led_feed_s16(const int16_t *pcm, size_t samples) {
  if (!pcm || !samples || s_state != VU_LED_PLAYING)
    return;
  uint64_t sum = 0;
  for (size_t i = 0; i < samples; i++)
    sum += (uint32_t)((int32_t)pcm[i] * pcm[i]);
  accumulate(sum, samples);
}

void vu_led_feed_s32(const int32_t *pcm, size_t samples) {
  if (!pcm || !samples || s_state != VU_LED_PLAYING)
    return;
  uint64_t sum = 0;
  for (size_t i = 0; i < samples; i++) {
    int32_t s = (int16_t)(pcm[i] >> 16);
    sum += (uint32_t)(s * s);
  }
  accumulate(sum, samples);
}
