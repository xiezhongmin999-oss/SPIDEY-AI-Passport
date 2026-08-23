#include "demo.h"

#include <inttypes.h>

#include "lvgl.h"
#include "spidey_radio.h"

#define COLOR_BG 0x071113
#define COLOR_PANEL 0x102226
#define COLOR_GRID 0x17363B
#define COLOR_ROAD 0x2D555A
#define COLOR_TEXT 0xE8F5E9
#define COLOR_DIM 0x7DA0A3
#define COLOR_GREEN 0x39FF88
#define COLOR_AMBER 0xFFC247
#define COLOR_RED 0xFF3B46
#define COLOR_BLUE 0x3EA6FF

static lv_obj_t *s_scr;
static lv_obj_t *s_map;
static lv_obj_t *s_uncertainty;
static lv_obj_t *s_peer_marker;
static lv_obj_t *s_zone;
static lv_obj_t *s_rssi;
static lv_obj_t *s_peer;
static lv_obj_t *s_hint;
static lv_obj_t *s_strength;
static lv_timer_t *s_timer;

static lv_obj_t *rect(lv_obj_t *parent, int x, int y, int width, int height,
                      uint32_t color)
{
    lv_obj_t *object = lv_obj_create(parent);
    lv_obj_remove_flag(object, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(object, x, y);
    lv_obj_set_size(object, width, height);
    lv_obj_set_style_radius(object, 0, 0);
    lv_obj_set_style_border_width(object, 0, 0);
    lv_obj_set_style_pad_all(object, 0, 0);
    lv_obj_set_style_bg_color(object, lv_color_hex(color), 0);
    return object;
}

static lv_obj_t *label(lv_obj_t *parent, const char *text, const lv_font_t *font,
                       uint32_t color)
{
    lv_obj_t *object = lv_label_create(parent);
    lv_label_set_text(object, text);
    lv_obj_set_style_text_font(object, font, 0);
    lv_obj_set_style_text_color(object, lv_color_hex(color), 0);
    return object;
}

static void build_map(void)
{
    static const int BUILDINGS[][4] = {
        {8, 9, 43, 25}, {62, 7, 28, 34}, {103, 8, 49, 25}, {168, 7, 48, 37},
        {7, 55, 31, 39}, {52, 48, 54, 24}, {121, 45, 34, 39}, {178, 57, 37, 28},
        {8, 108, 49, 31}, {73, 91, 31, 45}, {126, 101, 42, 27}, {184, 99, 32, 43},
        {9, 158, 34, 35}, {58, 151, 49, 42}, {126, 147, 26, 45}, {169, 158, 47, 34},
    };

    s_map = rect(s_scr, 6, 42, 228, 207, COLOR_PANEL);
    lv_obj_set_style_border_width(s_map, 2, 0);
    lv_obj_set_style_border_color(s_map, lv_color_hex(COLOR_GRID), 0);

    for (size_t i = 0; i < sizeof(BUILDINGS) / sizeof(BUILDINGS[0]); ++i) {
        lv_obj_t *building = rect(s_map, BUILDINGS[i][0], BUILDINGS[i][1],
                                  BUILDINGS[i][2], BUILDINGS[i][3], COLOR_GRID);
        lv_obj_set_style_border_width(building, 1, 0);
        lv_obj_set_style_border_color(building, lv_color_hex(0x285158), 0);
    }

    rect(s_map, 0, 39, 228, 8, COLOR_ROAD);
    rect(s_map, 0, 89, 228, 8, COLOR_ROAD);
    rect(s_map, 0, 142, 228, 8, COLOR_ROAD);
    rect(s_map, 43, 0, 8, 207, COLOR_ROAD);
    rect(s_map, 108, 0, 9, 207, COLOR_ROAD);
    rect(s_map, 160, 0, 8, 207, COLOR_ROAD);

    /* Local device: a fixed crosshair. The peer marker moves on a signal path. */
    rect(s_map, 107, 116, 22, 3, COLOR_GREEN);
    rect(s_map, 116, 107, 3, 22, COLOR_GREEN);
    lv_obj_t *self = rect(s_map, 113, 113, 9, 9, COLOR_GREEN);
    lv_obj_set_style_radius(self, LV_RADIUS_CIRCLE, 0);

    s_uncertainty = lv_obj_create(s_map);
    lv_obj_remove_flag(s_uncertainty, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(s_uncertainty, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(s_uncertainty, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_uncertainty, 2, 0);
    lv_obj_set_style_border_color(s_uncertainty, lv_color_hex(COLOR_RED), 0);

    s_peer_marker = rect(s_map, 0, 0, 14, 14, COLOR_RED);
    lv_obj_set_style_radius(s_peer_marker, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(s_peer_marker, 2, 0);
    lv_obj_set_style_border_color(s_peer_marker, lv_color_white(), 0);

    lv_obj_t *note = label(s_map, "RSSI / NO BEARING", &lv_font_montserrat_14, COLOR_DIM);
    lv_obj_align(note, LV_ALIGN_BOTTOM_LEFT, 5, -3);
}

static uint32_t zone_color(spidey_zone_t zone)
{
    switch (zone) {
    case SPIDEY_ZONE_CAPTURE: return COLOR_GREEN;
    case SPIDEY_ZONE_NEAR: return COLOR_AMBER;
    case SPIDEY_ZONE_CLOSING: return 0xFF7A47;
    case SPIDEY_ZONE_FAR: return COLOR_RED;
    case SPIDEY_ZONE_LOST:
    default: return COLOR_DIM;
    }
}

static void place_peer(spidey_zone_t zone, uint32_t color)
{
    static const int CENTER_X[] = {0, 203, 177, 149, 118};
    static const int CENTER_Y[] = {0, 22, 70, 96, 117};
    static const int RING_SIZE[] = {0, 102, 76, 52, 30};
    int center_x;
    int center_y;
    int ring_size;

    if (zone == SPIDEY_ZONE_LOST) {
        lv_obj_add_flag(s_uncertainty, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_peer_marker, LV_OBJ_FLAG_HIDDEN);
        return;
    }

    center_x = CENTER_X[zone];
    center_y = CENTER_Y[zone];
    ring_size = RING_SIZE[zone];
    lv_obj_remove_flag(s_uncertainty, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(s_peer_marker, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_size(s_uncertainty, ring_size, ring_size);
    lv_obj_set_pos(s_uncertainty, center_x - ring_size / 2, center_y - ring_size / 2);
    lv_obj_set_pos(s_peer_marker, center_x - 7, center_y - 7);
    lv_obj_set_style_border_color(s_uncertainty, lv_color_hex(color), 0);
    lv_obj_set_style_bg_color(s_peer_marker, lv_color_hex(color), 0);
}

static void refresh(lv_timer_t *timer)
{
    spidey_radio_snapshot_t snapshot;
    uint32_t color;
    int strength;
    const char *trend;

    (void)timer;
    spidey_radio_get_snapshot(&snapshot);
    color = zone_color(snapshot.tracker.zone);
    trend = snapshot.tracker.trend == SPIDEY_TREND_STRONGER ? "+" :
            (snapshot.tracker.trend == SPIDEY_TREND_WEAKER ? "-" : "=");

    lv_label_set_text(s_zone, spidey_tracker_zone_name(snapshot.tracker.zone));
    lv_obj_set_style_text_color(s_zone, lv_color_hex(color), 0);
    if (!snapshot.host_synced) {
        lv_label_set_text(s_rssi, "RADIO STARTING");
    } else if (snapshot.tracker.zone == SPIDEY_ZONE_LOST) {
        lv_label_set_text(s_rssi, "RSSI -- dBm");
    } else {
        lv_label_set_text_fmt(s_rssi, "RSSI %d dBm  %s",
                              snapshot.tracker.filtered_rssi, trend);
    }

    if (snapshot.peer_selected) {
        lv_label_set_text_fmt(s_peer, "%s  PEER #%06" PRIX32,
                              spidey_radio_role_name(snapshot.local_role),
                              snapshot.peer_id & 0xFFFFFFU);
    } else {
        lv_label_set_text_fmt(s_peer, "%s  SEARCHING...",
                              spidey_radio_role_name(snapshot.local_role));
    }

    if (snapshot.peer_ping_age_ms < 1200U) {
        lv_label_set_text(s_hint, "INCOMING PING!");
    } else if (snapshot.local_ping_age_ms < 1200U) {
        lv_label_set_text(s_hint, snapshot.tracker.capture_ready ? "CAPTURE SENT!" : "PING SENT");
    } else {
        lv_label_set_text(s_hint, "OK:PING  UP/DOWN:TEAM");
    }
    lv_obj_set_style_text_color(s_hint,
        snapshot.tracker.capture_ready ? lv_color_hex(COLOR_GREEN) : lv_color_hex(COLOR_DIM), 0);

    strength = snapshot.tracker.zone == SPIDEY_ZONE_LOST ? 0 :
               (snapshot.tracker.filtered_rssi + 90) * 88 / 45;
    if (strength < 0) strength = 0;
    if (strength > 88) strength = 88;
    lv_obj_set_size(s_strength, strength, 5);
    lv_obj_set_style_bg_color(s_strength, lv_color_hex(color), 0);

    place_peer(snapshot.tracker.zone,
               snapshot.peer_role == SPIDEY_ROLE_BLUE ? COLOR_BLUE : COLOR_RED);
}

void demo_spidey_enter(void)
{
    s_scr = rect(NULL, 0, 0, 240, 320, COLOR_BG);
    lv_obj_remove_flag(s_scr, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *title = label(s_scr, "SPIDEY//TRACKER", &lv_font_montserrat_14, COLOR_TEXT);
    lv_obj_set_pos(title, 7, 10);
    lv_obj_t *mode = label(s_scr, "SIGNAL MAP", &lv_font_montserrat_14, COLOR_GREEN);
    lv_obj_align(mode, LV_ALIGN_TOP_RIGHT, -7, 9);
    build_map();

    lv_obj_t *status = rect(s_scr, 0, 253, 240, 67, COLOR_PANEL);
    rect(status, 0, 0, 4, 67, COLOR_GREEN);
    s_zone = label(status, "LOST", &lv_font_montserrat_20, COLOR_DIM);
    lv_obj_set_pos(s_zone, 10, 5);
    s_rssi = label(status, "RSSI -- dBm", &lv_font_montserrat_14, COLOR_TEXT);
    lv_obj_set_pos(s_rssi, 111, 8);
    s_peer = label(status, "SEARCHING...", &lv_font_montserrat_14, COLOR_TEXT);
    lv_obj_set_pos(s_peer, 10, 31);
    s_hint = label(status, "OK:PING  UP/DOWN:TEAM", &lv_font_montserrat_14, COLOR_DIM);
    lv_obj_set_pos(s_hint, 10, 49);
    rect(status, 140, 31, 88, 5, COLOR_GRID);
    s_strength = rect(status, 140, 31, 0, 5, COLOR_GREEN);

    (void)spidey_radio_start();
    refresh(NULL);
    s_timer = lv_timer_create(refresh, 250, NULL);
    lv_screen_load(s_scr);
}

void demo_spidey_exit(void)
{
    if (s_timer != NULL) {
        lv_timer_delete(s_timer);
        s_timer = NULL;
    }
    spidey_radio_stop();
    if (s_scr != NULL) {
        lv_obj_delete(s_scr);
        s_scr = NULL;
        s_map = s_uncertainty = s_peer_marker = NULL;
        s_zone = s_rssi = s_peer = s_hint = s_strength = NULL;
    }
}

void demo_spidey_key(bsp_btn_t btn, bsp_btn_ev_t ev)
{
    spidey_radio_snapshot_t snapshot;

    if (ev != BSP_BTN_CLICK) return;
    if (btn == BSP_BTN_OK) {
        (void)spidey_radio_ping();
    } else if (btn == BSP_BTN_UP || btn == BSP_BTN_DOWN) {
        spidey_radio_get_snapshot(&snapshot);
        (void)spidey_radio_set_role(snapshot.local_role == SPIDEY_ROLE_RED
                                        ? SPIDEY_ROLE_BLUE : SPIDEY_ROLE_RED);
    }
    refresh(NULL);
}
