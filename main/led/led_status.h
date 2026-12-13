#pragma once

#include "esp_err.h"
#include "sdkconfig.h"

/**
 * Status LED (one WS2812B on CONFIG_VU_LED_GPIO).  It always blinks; the
 * colour tells the state:
 *
 *   red      no Wi-Fi connection, or the setup access point (portal)
 *   magenta  Wi-Fi connected, the stream is paused or stopped
 *   cyan     a stream is playing (whichever station)
 *
 * Starts the LED driver and a small task that follows the Wi-Fi manager and
 * the radio player.
 */
esp_err_t led_status_start(void);
