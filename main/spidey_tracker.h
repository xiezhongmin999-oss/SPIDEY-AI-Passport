#pragma once

#include <stdbool.h>
#include <stdint.h>

#define SPIDEY_RSSI_WINDOW 5U
#define SPIDEY_PEER_TIMEOUT_MS 3000U

typedef enum {
    SPIDEY_ZONE_LOST,
    SPIDEY_ZONE_FAR,
    SPIDEY_ZONE_CLOSING,
    SPIDEY_ZONE_NEAR,
    SPIDEY_ZONE_CAPTURE,
} spidey_zone_t;

typedef enum {
    SPIDEY_TREND_WEAKER = -1,
    SPIDEY_TREND_STEADY = 0,
    SPIDEY_TREND_STRONGER = 1,
} spidey_trend_t;

typedef struct {
    int8_t samples[SPIDEY_RSSI_WINDOW];
    uint8_t sample_count;
    uint8_t sample_cursor;
    int16_t filtered_rssi;
    uint32_t last_seen_ms;
    uint32_t total_samples;
    spidey_zone_t zone;
    spidey_zone_t candidate_zone;
    uint8_t candidate_count;
    spidey_trend_t trend;
    bool has_peer;
    bool filter_valid;
} spidey_tracker_t;

typedef struct {
    spidey_zone_t zone;
    spidey_trend_t trend;
    int16_t filtered_rssi;
    uint32_t age_ms;
    uint32_t total_samples;
    bool has_peer;
    bool capture_ready;
} spidey_tracker_snapshot_t;

void spidey_tracker_init(spidey_tracker_t *tracker);
void spidey_tracker_ingest(spidey_tracker_t *tracker, int8_t rssi, uint32_t now_ms);
void spidey_tracker_tick(spidey_tracker_t *tracker, uint32_t now_ms);
void spidey_tracker_snapshot(const spidey_tracker_t *tracker, uint32_t now_ms,
                             spidey_tracker_snapshot_t *snapshot);
const char *spidey_tracker_zone_name(spidey_zone_t zone);

