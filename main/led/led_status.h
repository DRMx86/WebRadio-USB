#pragma once

#include "esp_err.h"
#include "sdkconfig.h"
#include <stddef.h>
#include <stdint.h>

/**
 * Status / level LED(s) (WS2812B on CONFIG_VU_LED_GPIO).
 *
 *   amber   connecting: no stream yet, buffering, or the stream dropped
 *   red     paused or stopped
 *   meter   playing: level meter driven by the decoded audio
 *
 * Starts the LED driver and a small task that follows the radio player.  The
 * player feeds the meter with led_status_feed().
 */
esp_err_t led_status_start(void);

#if CONFIG_VU_LED_ENABLE
/**
 * Feed interleaved stereo 16-bit PCM to the level meter.  Cheap and
 * non-blocking.
 *
 * @param pcm     Interleaved L,R int16 samples
 * @param frames  Number of stereo frames
 */
void led_status_feed(const int16_t *pcm, size_t frames);
#else
static inline void led_status_feed(const int16_t *pcm, size_t frames) {
  (void)pcm;
  (void)frames;
}
#endif
