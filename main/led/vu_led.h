#pragma once
/* vu_led: the one WS2812B status + level (VU) LED.
 * Behaviour is the airplay2-esp32 "led" component's (same colour levels,
 * same level meter, same timing); only the states differ:
 *
 *   NO_WIFI  blinking cyan  (no Wi-Fi, connecting, or the setup portal)
 *   PAUSED   steady red     (paused or stopped; also playing without audio)
 *   PLAYING  level meter    (blue quiet -> green -> red loud)
 */
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  VU_LED_NO_WIFI,
  VU_LED_PAUSED,
  VU_LED_PLAYING,
} vu_led_state_t;

/* Call once at start-up.  Shows NO_WIFI at once.  On an error it logs one
 * line and every later call does nothing. */
esp_err_t vu_led_init(void);

/* Records the state and wakes the LED task; never blocks. */
void vu_led_set_state(vu_led_state_t state);

/* The audio just handed to the USB output: interleaved 16-bit stereo, `frames`
 * frames.  `gain` is the linear gain the volume puts on it afterwards (1.0 =
 * none), so the meter shows the level the speaker gets, like the AirPlay LED
 * that meters the audio after its volume.  Returns at once: a short spinlock
 * at most, no log, no LED driver call, no allocation. */
void vu_led_feed(const int16_t *pcm, size_t frames, float gain);

#ifdef __cplusplus
}
#endif
