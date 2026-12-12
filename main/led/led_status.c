#include "led_status.h"

#if CONFIG_VU_LED_ENABLE

#include "radio_player.h"
#include "wifi_manager.h"
#include "vu_led.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define TAG         "led_status"
#define POLL_MS     100
#define FEED_STEREO 2

/* Map the player state onto the LED state.  While "playing" the meter shows
 * the connecting colour until the first audio arrives (and again if the audio
 * stops for 500 ms), so a stream that is still buffering looks like
 * "connecting", not like silence. */
static vu_led_state_t wanted_state(void) {
  if (wifi_manager_get_state() != WIFI_MANAGER_CONNECTED) {
    return VU_LED_WIFI_SETUP; /* setup portal or no connection: cyan blink */
  }
  if (radio_player_is_paused()) {
    return VU_LED_PAUSED;
  }
  radio_player_stats_t st;
  radio_player_get_stats(&st);
  return st.streaming ? VU_LED_PLAYING : VU_LED_CONNECTING;
}

static const char *state_name(vu_led_state_t s) {
  switch (s) {
  case VU_LED_IDLE:
    return "idle";
  case VU_LED_WIFI_SETUP:
    return "wifi (cyan blink)";
  case VU_LED_CONNECTING:
    return "connecting (amber)";
  case VU_LED_PAUSED:
    return "paused (red)";
  case VU_LED_PLAYING:
    return "playing (meter)";
  }
  return "?";
}

static void led_task(void *arg) {
  (void)arg;
  vu_led_state_t last = VU_LED_IDLE;
  while (true) {
    vu_led_state_t want = wanted_state();
    if (want != last) {
      ESP_LOGI(TAG, "LED state: %s", state_name(want));
      last = want;
    }
    vu_led_set_state(want);
    vTaskDelay(pdMS_TO_TICKS(POLL_MS));
  }
}

esp_err_t led_status_start(void) {
  vu_led_config_t cfg = vu_led_config_from_kconfig();
  esp_err_t err = vu_led_init(&cfg);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "LED init failed: %s", esp_err_to_name(err));
    return err;
  }
  vu_led_set_state(VU_LED_WIFI_SETUP); /* nothing is connected yet */
  if (xTaskCreate(led_task, "led_status", 3072, NULL, 2, NULL) != pdPASS) {
    return ESP_ERR_NO_MEM;
  }
  return ESP_OK;
}

void led_status_feed(const int16_t *pcm, size_t frames) {
  vu_led_feed_s16(pcm, frames * FEED_STEREO);
}

#else

esp_err_t led_status_start(void) {
  return ESP_OK;
}

#endif
