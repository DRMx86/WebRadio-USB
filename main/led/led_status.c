#include "led_status.h"

#if CONFIG_VU_LED_ENABLE

#include "radio_player.h"
#include "vu_led.h"
#include "wifi_manager.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define TAG "led_status"
/* The LED shows a new state within one blink step of the change. */
#define POLL_MS 50

/* Map the Wi-Fi manager and player state onto the LED state.  Anything that is
 * not a playing stream while Wi-Fi is connected (paused, connecting,
 * buffering, dropped) counts as stopped. */
static vu_led_state_t wanted_state(void) {
  if (wifi_manager_get_state() != WIFI_MANAGER_CONNECTED) {
    return VU_LED_NO_WIFI; /* setup portal or no connection */
  }
  if (radio_player_is_paused()) {
    return VU_LED_STOPPED;
  }
  radio_player_stats_t st;
  radio_player_get_stats(&st);
  return st.streaming ? VU_LED_PLAYING : VU_LED_STOPPED;
}

static const char *state_name(vu_led_state_t s) {
  switch (s) {
  case VU_LED_NO_WIFI:
    return "no Wi-Fi / setup portal (red blink)";
  case VU_LED_STOPPED:
    return "paused/stopped (magenta blink)";
  case VU_LED_PLAYING:
    return "playing (cyan blink)";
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

#else

esp_err_t led_status_start(void) { return ESP_OK; }

#endif
