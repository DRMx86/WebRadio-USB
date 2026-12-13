#pragma once
/* vu_led: the one WS2812B status LED on GPIO38.  It only blinks, in a colour
 * that tells the state (see led_core.h):
 *
 *   NO_WIFI  red      no Wi-Fi connection, or the setup portal
 *   STOPPED  magenta  Wi-Fi connected; paused or stopped
 *   PLAYING  cyan     a stream is playing
 */
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  VU_LED_NO_WIFI,
  VU_LED_STOPPED,
  VU_LED_PLAYING,
} vu_led_state_t;

/* Call once at start-up.  Starts blinking red (NO_WIFI) at once.  On an error
 * it logs one line and every later call does nothing. */
esp_err_t vu_led_init(void);

/* Records the state and wakes the LED task; never blocks. */
void vu_led_set_state(vu_led_state_t state);

#ifdef __cplusplus
}
#endif
