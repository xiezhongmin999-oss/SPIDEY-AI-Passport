idf_component_register(
    SRCS "main.c"
         "ui_pixel.c"
         "ui_pixel_math.c"
         "spidey_tracker.c"
         "spidey_radio.c"
         "spidey_adpcm.c"
         "spidey_audio.c"
         "spidey_assets.c"
         "spidey_audio_assets.c"
         "demo_spidey.c"
         "demo_display.c"
         "demo_button.c"
         "demo_audio.c"
         "demo_battery.c"
    INCLUDE_DIRS "."
    REQUIRES bsp bt esp_event esp_hw_support esp_netif esp_timer esp_wifi nvs_flash
)
