set(SRC_FILES
    "main.c"
    "net/wifi_manager.c"
    "net/captive_dns.c"
    "radio/radio_player.c"
    "radio/stations.c"
    "audio/audio_output_usb_host.c"
    "audio/audio_resample.c"
    "audio/hid_media_keys.c"
    "led/led_core.c"
    "led/led_status.c"
    "led/vu_led.c"
    "remote/remote_control.c"
)

set(INC_DIRS
    "."
    "audio"
    "led"
    "net"
    "radio"
    "remote"
)

set(DEPS
    driver
    esp_driver_gpio
    esp_driver_rmt
    esp_timer
    esp_wifi
    esp_netif
    esp_event
    esp_http_client
    esp_http_server
    lwip
    esp-tls
    mbedtls
    nvs_flash
    boards
    audio-resampler
    usb
    espressif__esp_audio_codec
    espressif__led_strip
)

idf_component_register(
    SRCS ${SRC_FILES}
    INCLUDE_DIRS ${INC_DIRS}
    PRIV_REQUIRES ${DEPS}
    EMBED_FILES "net/portal.html"
)
