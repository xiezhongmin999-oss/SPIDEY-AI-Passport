#include "spidey_tracker.h"

#include <limits.h>
#include <stddef.h>
#include <string.h>

static int16_t median_rssi(const spidey_tracker_t *tracker)
{
    int8_t sorted[SPIDEY_RSSI_WINDOW];
    size_t count = tracker->sample_count;

    memcpy(sorted, tracker->samples, count * sizeof(sorted[0]));
    for (size_t i = 1; i < count; ++i) {
        int8_t value = sorted[i];
        size_t j = i;
        while (j > 0 && sorted[j - 1] > value) {
            sorted[j] = sorted[j - 1];
            --j;
        }
        sorted[j] = value;
    }
    return sorted[count / 2U];
}

static int16_t rounded_divide_by_four(int32_t value)
{
    return (int16_t)(value >= 0 ? (value + 2) / 4 : (value - 2) / 4);
}

static spidey_zone_t classify_rssi(int16_t rssi)
{
    if (rssi >= -55) return SPIDEY_ZONE_CAPTURE;
    if (rssi >= -67) return SPIDEY_ZONE_NEAR;
    if (rssi >= -77) return SPIDEY_ZONE_CLOSING;
    return SPIDEY_ZONE_FAR;
}

/*
 * Each boundary has a few dB of hysteresis. BLE RSSI commonly jitters even
 * while both devices are still, so UI zones must not follow every packet.
 */
static spidey_zone_t classify_with_hysteresis(spidey_zone_t current, int16_t rssi)
{
    switch (current) {
    case SPIDEY_ZONE_CAPTURE:
        return rssi >= -58 ? SPIDEY_ZONE_CAPTURE : classify_rssi(rssi);
    case SPIDEY_ZONE_NEAR:
        if (rssi >= -53) return SPIDEY_ZONE_CAPTURE;
        return rssi >= -70 ? SPIDEY_ZONE_NEAR : classify_rssi(rssi);
    case SPIDEY_ZONE_CLOSING:
        if (rssi >= -65) return classify_rssi(rssi);
        return rssi >= -80 ? SPIDEY_ZONE_CLOSING : SPIDEY_ZONE_FAR;
    case SPIDEY_ZONE_FAR:
        return rssi < -75 ? SPIDEY_ZONE_FAR : classify_rssi(rssi);
    case SPIDEY_ZONE_LOST:
    default:
        return classify_rssi(rssi);
    }
}

void spidey_tracker_init(spidey_tracker_t *tracker)
{
    if (tracker == NULL) return;
    memset(tracker, 0, sizeof(*tracker));
    tracker->filtered_rssi = INT16_MIN;
    tracker->zone = SPIDEY_ZONE_LOST;
    tracker->candidate_zone = SPIDEY_ZONE_LOST;
    tracker->trend = SPIDEY_TREND_STEADY;
}

void spidey_tracker_ingest(spidey_tracker_t *tracker, int8_t rssi, uint32_t now_ms)
{
    int16_t previous_rssi;
    spidey_zone_t candidate;

    if (tracker == NULL || rssi > 0) return;

    if (tracker->has_peer && (uint32_t)(now_ms - tracker->last_seen_ms) >
                                 SPIDEY_PEER_TIMEOUT_MS) {
        tracker->sample_count = 0;
        tracker->sample_cursor = 0;
        tracker->filter_valid = false;
        tracker->zone = SPIDEY_ZONE_LOST;
    }

    tracker->samples[tracker->sample_cursor] = rssi;
    tracker->sample_cursor = (uint8_t)((tracker->sample_cursor + 1U) % SPIDEY_RSSI_WINDOW);
    if (tracker->sample_count < SPIDEY_RSSI_WINDOW) ++tracker->sample_count;

    previous_rssi = tracker->filtered_rssi;
    if (!tracker->filter_valid) {
        tracker->filtered_rssi = median_rssi(tracker);
        tracker->filter_valid = true;
    } else {
        int32_t combined = (int32_t)tracker->filtered_rssi * 3 + median_rssi(tracker);
        tracker->filtered_rssi = rounded_divide_by_four(combined);
    }

    if (previous_rssi != INT16_MIN) {
        int16_t delta = tracker->filtered_rssi - previous_rssi;
        tracker->trend = delta >= 2 ? SPIDEY_TREND_STRONGER
                                   : (delta <= -2 ? SPIDEY_TREND_WEAKER
                                                  : SPIDEY_TREND_STEADY);
    }

    tracker->has_peer = true;
    tracker->last_seen_ms = now_ms;
    ++tracker->total_samples;

    candidate = classify_with_hysteresis(tracker->zone, tracker->filtered_rssi);
    if (tracker->zone == SPIDEY_ZONE_LOST) {
        tracker->zone = candidate;
        tracker->candidate_zone = candidate;
        tracker->candidate_count = 0;
    } else if (candidate == tracker->zone) {
        tracker->candidate_zone = tracker->zone;
        tracker->candidate_count = 0;
    } else {
        if (candidate != tracker->candidate_zone) {
            tracker->candidate_zone = candidate;
            tracker->candidate_count = 1;
        } else if (tracker->candidate_count < UINT8_MAX) {
            ++tracker->candidate_count;
        }
        if (tracker->candidate_count >= 2U) {
            tracker->zone = candidate;
            tracker->candidate_count = 0;
        }
    }
}

void spidey_tracker_tick(spidey_tracker_t *tracker, uint32_t now_ms)
{
    if (tracker == NULL || !tracker->has_peer) return;
    if ((uint32_t)(now_ms - tracker->last_seen_ms) <= SPIDEY_PEER_TIMEOUT_MS) return;

    tracker->zone = SPIDEY_ZONE_LOST;
    tracker->candidate_zone = SPIDEY_ZONE_LOST;
    tracker->candidate_count = 0;
    tracker->trend = SPIDEY_TREND_STEADY;
    tracker->sample_count = 0;
    tracker->sample_cursor = 0;
    tracker->filter_valid = false;
    tracker->filtered_rssi = INT16_MIN;
}

void spidey_tracker_snapshot(const spidey_tracker_t *tracker, uint32_t now_ms,
                             spidey_tracker_snapshot_t *snapshot)
{
    if (tracker == NULL || snapshot == NULL) return;
    snapshot->zone = tracker->zone;
    snapshot->trend = tracker->trend;
    snapshot->filtered_rssi = tracker->filtered_rssi;
    snapshot->total_samples = tracker->total_samples;
    snapshot->has_peer = tracker->has_peer;
    snapshot->age_ms = tracker->has_peer ? (uint32_t)(now_ms - tracker->last_seen_ms)
                                         : UINT32_MAX;
    snapshot->capture_ready = tracker->zone == SPIDEY_ZONE_CAPTURE &&
                              snapshot->age_ms <= SPIDEY_PEER_TIMEOUT_MS;
}

const char *spidey_tracker_zone_name(spidey_zone_t zone)
{
    switch (zone) {
    case SPIDEY_ZONE_FAR: return "FAR";
    case SPIDEY_ZONE_CLOSING: return "CLOSING";
    case SPIDEY_ZONE_NEAR: return "NEAR";
    case SPIDEY_ZONE_CAPTURE: return "CAPTURE";
    case SPIDEY_ZONE_LOST:
    default: return "LOST";
    }
}

