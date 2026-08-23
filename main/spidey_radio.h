#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "spidey_tracker.h"

typedef enum {
    SPIDEY_ROLE_RED = 0,
    SPIDEY_ROLE_BLUE = 1,
} spidey_role_t;

typedef struct {
    spidey_tracker_snapshot_t tracker;
    uint32_t local_id;
    uint32_t peer_id;
    uint32_t local_ping_age_ms;
    uint32_t peer_ping_age_ms;
    uint16_t local_ping_sequence;
    uint16_t peer_ping_sequence;
    spidey_role_t local_role;
    spidey_role_t peer_role;
    bool initialized;
    bool host_synced;
    bool active;
    bool peer_selected;
} spidey_radio_snapshot_t;

/* Initializes NimBLE once. The host remains alive when the page is closed. */
esp_err_t spidey_radio_init(void);
esp_err_t spidey_radio_start(void);
void spidey_radio_stop(void);
esp_err_t spidey_radio_set_role(spidey_role_t role);
esp_err_t spidey_radio_ping(void);
void spidey_radio_get_snapshot(spidey_radio_snapshot_t *snapshot);
const char *spidey_radio_role_name(spidey_role_t role);

