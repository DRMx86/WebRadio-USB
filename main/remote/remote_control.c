#include "remote_control.h"

#include "audio_output.h"
#include "radio_player.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#define TAG "remote"

#define VOLUME_STEP       CONFIG_RADIO_REMOTE_VOLUME_STEP
#define DOUBLE_CLICK_MS   CONFIG_RADIO_REMOTE_DOUBLE_CLICK_MS
#define REPEAT_DELAY_MS   450 /* hold time before the volume starts repeating */
#define REPEAT_PERIOD_MS  150

typedef struct {
  hid_key_t key;
  bool down;
} key_evt_t;

static QueueHandle_t s_q = NULL;
static int s_premute_volume = -1; /* volume to restore on un-mute */

/* Called from the USB HID task: just queue it. */
static void on_key(hid_key_t key, bool down) {
  key_evt_t e = {.key = key, .down = down};
  if (s_q) {
    xQueueSend(s_q, &e, 0);
  }
}

static void volume_step(int delta) {
  int v = audio_output_get_volume_percent() + delta;
  if (v < 0) {
    v = 0;
  } else if (v > 100) {
    v = 100;
  }
  s_premute_volume = -1;
  audio_output_set_volume_percent(v);
  ESP_LOGI(TAG, "Volume %d%%", v);
}

static void toggle_mute(void) {
  int v = audio_output_get_volume_percent();
  if (v > 0) {
    s_premute_volume = v;
    audio_output_set_volume_percent(0);
    ESP_LOGI(TAG, "Muted");
  } else {
    int restore = s_premute_volume > 0 ? s_premute_volume : VOLUME_STEP;
    s_premute_volume = -1;
    audio_output_set_volume_percent(restore);
    ESP_LOGI(TAG, "Volume %d%%", restore);
  }
}

static TickType_t ticks_until(TickType_t deadline, TickType_t now) {
  int32_t d = (int32_t)(deadline - now);
  return d > 0 ? (TickType_t)d : 0;
}

static void remote_task(void *arg) {
  (void)arg;
  bool click_pending = false; /* one play/pause click waiting for a 2nd */
  TickType_t click_deadline = 0;
  int repeat_dir = 0; /* +1 / -1 while a volume key is held, else 0 */
  hid_key_t repeat_key = HID_KEY_VOL_UP;
  TickType_t repeat_at = 0;

  while (true) {
    TickType_t now = xTaskGetTickCount();
    TickType_t wait = portMAX_DELAY;
    if (click_pending) {
      wait = ticks_until(click_deadline, now);
    }
    if (repeat_dir != 0) {
      TickType_t r = ticks_until(repeat_at, now);
      if (r < wait) {
        wait = r;
      }
    }

    key_evt_t e;
    if (xQueueReceive(s_q, &e, wait) == pdTRUE) {
      now = xTaskGetTickCount();
      switch (e.key) {
      case HID_KEY_VOL_UP:
      case HID_KEY_VOL_DOWN: {
        int dir = e.key == HID_KEY_VOL_UP ? 1 : -1;
        if (e.down) {
          volume_step(dir * VOLUME_STEP);
          repeat_dir = dir;
          repeat_key = e.key;
          repeat_at = now + pdMS_TO_TICKS(REPEAT_DELAY_MS);
        } else if (repeat_dir != 0 && repeat_key == e.key) {
          repeat_dir = 0;
        }
        break;
      }
      case HID_KEY_PLAY_PAUSE:
        if (!e.down) {
          break;
        }
        if (click_pending) { /* second click in time: next station */
          click_pending = false;
          ESP_LOGI(TAG, "Double click -> next station");
          radio_player_next();
        } else { /* wait to see whether a second click follows */
          click_pending = true;
          click_deadline = now + pdMS_TO_TICKS(DOUBLE_CLICK_MS);
        }
        break;
      case HID_KEY_PLAY:
        if (e.down) {
          radio_player_set_paused(false);
        }
        break;
      case HID_KEY_PAUSE:
        if (e.down) {
          radio_player_set_paused(true);
        }
        break;
      case HID_KEY_NEXT:
        if (e.down) {
          ESP_LOGI(TAG, "Next key -> next station");
          radio_player_next();
        }
        break;
      case HID_KEY_MUTE:
        if (e.down) {
          toggle_mute();
        }
        break;
      default:
        break; /* PREV etc.: not used */
      }
    }

    now = xTaskGetTickCount();
    if (click_pending && ticks_until(click_deadline, now) == 0) {
      click_pending = false; /* no second click: it was a single click */
      bool pause = !radio_player_is_paused();
      ESP_LOGI(TAG, "Single click -> %s", pause ? "pause" : "play");
      radio_player_set_paused(pause);
    }
    if (repeat_dir != 0 && ticks_until(repeat_at, now) == 0) {
      volume_step(repeat_dir * VOLUME_STEP);
      repeat_at = now + pdMS_TO_TICKS(REPEAT_PERIOD_MS);
    }
  }
}

esp_err_t remote_control_start(void) {
  s_q = xQueueCreate(16, sizeof(key_evt_t));
  if (!s_q) {
    return ESP_ERR_NO_MEM;
  }
  if (xTaskCreate(remote_task, "remote", 4096, NULL, 4, NULL) != pdPASS) {
    return ESP_ERR_NO_MEM;
  }
  audio_output_set_key_callback(on_key);
  return ESP_OK;
}
