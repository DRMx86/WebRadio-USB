#include "led_status.h"

#if CONFIG_VU_LED_ENABLE

#include "audio_output.h"
#include "radio_player.h"
#include "vu_led.h"
#include "wifi_manager.h"

#include <math.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define TAG "led_status"
/* The LED shows a new state within 50 ms of the change. */
#define POLL_MS 50

/* Map the player and Wi-Fi state onto the LED state.  A stream that is not
 * playing yet (connecting, buffering, dropped) is "stopped", and a playing LED
 * that gets no audio shows the same red, so there is no separate colour for
 * it. */
static vu_led_state_t wanted_state(void) {
  if (wifi_manager_get_state() != WIFI_MANAGER_CONNECTED) {
    return VU_LED_NO_WIFI; /* setup portal or no connection: cyan blink */
  }
  if (radio_player_is_paused()) {
    return VU_LED_PAUSED;
  }
  radio_player_stats_t st;
  radio_player_get_stats(&st);
  return st.streaming ? VU_LED_PLAYING : VU_LED_PAUSED;
}

static const char *state_name(vu_led_state_t s) {
  switch (s) {
  case VU_LED_NO_WIFI:
    return "no Wi-Fi (cyan blink)";
  case VU_LED_PAUSED:
    return "paused/stopped (red)";
  case VU_LED_PLAYING:
    return "playing (meter)";
  }
  return "?";
}

static void led_task(void *arg) {
  (void)arg;
  vu_led_state_t last = VU_LED_NO_WIFI; /* what vu_led_init() shows */
  while (true) {
    vu_led_state_t want = wanted_state();
    if (want != last) {
      ESP_LOGI(TAG, "LED state: %s", state_name(want));
      vu_led_set_state(want);
      last = want;
    }
    vTaskDelay(pdMS_TO_TICKS(POLL_MS));
  }
}

esp_err_t led_status_start(void) {
  esp_err_t err = vu_led_init();
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "LED init failed: %s", esp_err_to_name(err));
    return err;
  }
  if (xTaskCreate(led_task, "led_status", 3072, NULL, 2, NULL) != pdPASS) {
    return ESP_ERR_NO_MEM;
  }
  return ESP_OK;
}

void led_status_feed(const int16_t *pcm, size_t frames) {
  /* The AirPlay LED meters the audio after its volume (what the speaker
   * gets).  Here the volume is applied after this point (the DAC's own volume
   * or a digital gain), so pass its gain along. */
  float db = audio_output_get_gain_db();
  float gain = db <= -120.0f ? 0.0f : powf(10.0f, db / 20.0f);
  vu_led_feed(pcm, frames, gain);
}

#else

esp_err_t led_status_start(void) { return ESP_OK; }

#endif
