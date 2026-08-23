#include "spidey_tracker.h"

#include <assert.h>
#include <limits.h>
#include <stdio.h>

static void feed(spidey_tracker_t *tracker, int8_t rssi, unsigned count, uint32_t *now_ms)
{
    for (unsigned i = 0; i < count; ++i) {
        *now_ms += 100U;
        spidey_tracker_ingest(tracker, rssi, *now_ms);
    }
}

static void test_initial_and_timeout(void)
{
    spidey_tracker_t tracker;
    spidey_tracker_snapshot_t snapshot;

    spidey_tracker_init(&tracker);
    spidey_tracker_snapshot(&tracker, 10U, &snapshot);
    assert(snapshot.zone == SPIDEY_ZONE_LOST);
    assert(snapshot.age_ms == UINT32_MAX);

    spidey_tracker_ingest(&tracker, -82, 100U);
    assert(tracker.zone == SPIDEY_ZONE_FAR);
    spidey_tracker_tick(&tracker, 3100U);
    assert(tracker.zone == SPIDEY_ZONE_FAR);
    spidey_tracker_tick(&tracker, 3101U);
    assert(tracker.zone == SPIDEY_ZONE_LOST);
    assert(!tracker.filter_valid);
}

static void test_median_rejects_single_outlier(void)
{
    spidey_tracker_t tracker;
    uint32_t now_ms = 0;

    spidey_tracker_init(&tracker);
    feed(&tracker, -82, 5, &now_ms);
    spidey_tracker_ingest(&tracker, -30, now_ms + 100U);
    assert(tracker.filtered_rssi <= -80);
    assert(tracker.zone == SPIDEY_ZONE_FAR);
}

static void test_zones_and_hysteresis(void)
{
    spidey_tracker_t tracker;
    uint32_t now_ms = 0;

    spidey_tracker_init(&tracker);
    feed(&tracker, -82, 5, &now_ms);
    assert(tracker.zone == SPIDEY_ZONE_FAR);

    feed(&tracker, -70, 12, &now_ms);
    assert(tracker.zone == SPIDEY_ZONE_CLOSING);
    feed(&tracker, -62, 12, &now_ms);
    assert(tracker.zone == SPIDEY_ZONE_NEAR);
    feed(&tracker, -50, 12, &now_ms);
    assert(tracker.zone == SPIDEY_ZONE_CAPTURE);

    /* Capture is sticky until the smoothed value moves below -58 dBm. */
    feed(&tracker, -57, 6, &now_ms);
    assert(tracker.zone == SPIDEY_ZONE_CAPTURE);
    feed(&tracker, -65, 12, &now_ms);
    assert(tracker.zone == SPIDEY_ZONE_NEAR);
}

static void test_reacquire_drops_stale_filter(void)
{
    spidey_tracker_t tracker;

    spidey_tracker_init(&tracker);
    spidey_tracker_ingest(&tracker, -40, 100U);
    assert(tracker.zone == SPIDEY_ZONE_CAPTURE);
    spidey_tracker_tick(&tracker, 4000U);
    spidey_tracker_ingest(&tracker, -90, 4100U);
    assert(tracker.filtered_rssi == -90);
    assert(tracker.zone == SPIDEY_ZONE_FAR);
}

int main(void)
{
    test_initial_and_timeout();
    test_median_rejects_single_outlier();
    test_zones_and_hysteresis();
    test_reacquire_drops_stale_filter();
    puts("spidey_tracker tests passed");
    return 0;
}

