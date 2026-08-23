#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

typedef struct {
    bool initialized;
    bool active;
    bool radio_ready;
    bool bgm_enabled;
    bool bgm_audible;
    bool transmitting;
    bool receiving;
    bool notification_active;
    uint8_t bgm_volume_percent;
    uint32_t notification_started_ms;
    uint32_t notification_elapsed_ms;
} spidey_audio_snapshot_t;

/* Initializes Wi-Fi/ESP-NOW once; the worker sleeps while SPIDEY is closed. */
esp_err_t spidey_audio_init(void);
void spidey_audio_start(void);
void spidey_audio_stop(void);
void spidey_audio_toggle_bgm(void);
void spidey_audio_set_ptt(bool pressed);
void spidey_audio_get_snapshot(spidey_audio_snapshot_t *snapshot);
