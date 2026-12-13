#include "led_core.h"

#include <string.h>

bool led_core_init(led_core_t *core, const led_core_config_t *cfg) {
  if (core == NULL || cfg == NULL || cfg->now_us == NULL || cfg->blink_ms < 50)
    return false;
  memset(core, 0, sizeof(*core));
  core->cfg = *cfg;
  atomic_init(&core->state, LED_STATE_NO_WIFI);
  return true;
}

bool led_core_set_state(led_core_t *core, led_state_t state) {
  if ((unsigned)state > LED_STATE_PLAYING)
    return false;
  atomic_store_explicit(&core->state, (int)state, memory_order_relaxed);
  return true;
}

led_rgb_t led_core_state_color(const led_core_config_t *cfg,
                               led_state_t state) {
  uint8_t on = cfg->brightness;
  switch (state) {
  case LED_STATE_PLAYING: /* cyan */
    return (led_rgb_t){0, on, on};
  case LED_STATE_STOPPED: /* magenta */
    return (led_rgb_t){on, 0, on};
  case LED_STATE_NO_WIFI: /* red */
  default:
    return (led_rgb_t){on, 0, 0};
  }
}

int64_t led_core_step(led_core_t *core, led_rgb_t *out, bool *changed) {
  const led_core_config_t *cfg = &core->cfg;
  int64_t now = cfg->now_us(cfg->arg);
  int64_t half_us = (int64_t)cfg->blink_ms * 1000;
  int64_t phase = now / half_us;
  led_state_t state =
      (led_state_t)atomic_load_explicit(&core->state, memory_order_relaxed);

  led_rgb_t color = {0, 0, 0};
  if (phase % 2 == 0)
    color = led_core_state_color(cfg, state);

  *changed = !core->last_valid || memcmp(&color, &core->last, sizeof(color));
  core->last = color;
  core->last_valid = true;
  *out = color;
  return (phase + 1) * half_us - now;
}
