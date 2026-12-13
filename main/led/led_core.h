#pragma once

/* The rules of the status LED that need no ESP-IDF: which colour blinks in
 * which state.  vu_led.c wires them to FreeRTOS, esp_timer and led_strip.
 *
 *   NO_WIFI  blinking red      (no Wi-Fi connection, or the setup portal)
 *   STOPPED  blinking magenta  (Wi-Fi connected; paused or stopped)
 *   PLAYING  blinking cyan     (a stream is playing, whichever station)
 *
 * All three blink with the same period, lit for blink_ms and dark for
 * blink_ms, taken from the clock so that the colours change on the beat. */

#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  LED_STATE_NO_WIFI,
  LED_STATE_STOPPED,
  LED_STATE_PLAYING,
} led_state_t;

typedef struct {
  uint8_t r, g, b;
} led_rgb_t;

typedef struct {
  uint8_t brightness; /* 0-255: a lit channel is 255 * brightness / 255 */
  uint16_t blink_ms;  /* half-period, >= 50 */
  int64_t (*now_us)(void *arg);
  void *arg;
} led_core_config_t;

typedef struct {
  led_core_config_t cfg;
  atomic_int state;
  led_rgb_t last;
  bool last_valid;
} led_core_t;

/* False for a config out of range (blink_ms below 50, no clock).  Starts in
 * NO_WIFI. */
bool led_core_init(led_core_t *core, const led_core_config_t *cfg);

/* Records the state.  False for an unknown state (nothing changes). */
bool led_core_set_state(led_core_t *core, led_state_t state);

/* The LED task's part: works out what the LED shows now.  *out is the colour
 * (all zero = dark), *changed tells whether it differs from the last one
 * returned (the only time the LED is written).  Returns the microseconds until
 * the next toggle, always > 0. */
int64_t led_core_step(led_core_t *core, led_rgb_t *out, bool *changed);

/* The lit colour of a state, brightness applied. */
led_rgb_t led_core_state_color(const led_core_config_t *cfg, led_state_t state);

#ifdef __cplusplus
}
#endif
