#include "demo.h"

#include <inttypes.h>

#include "esp_timer.h"
#include "lvgl.h"
#include "spidey_assets.h"
#include "spidey_radio.h"

#define COLOR_BG 0x000212
#define COLOR_MAP 0x030F5B
#define COLOR_GRID 0x072B85
#define COLOR_ROAD 0x0D43CD
#define COLOR_ROAD_EDGE 0x0E60EE
#define COLOR_TEXT 0xE2F6FF
#define COLOR_DIM 0x5BDBFF
#define COLOR_GREEN 0x39FF88
#define COLOR_AMBER 0xFFC247
#define COLOR_RED 0xFF303C
#define COLOR_BLUE 0x3EA6FF

static lv_obj_t *s_scr;
static lv_obj_t *s_map;
static lv_obj_t *s_uncertainty;
static lv_obj_t *s_peer_marker;
static lv_obj_t *s_zone;
static lv_obj_t *s_rssi;
static lv_obj_t *s_peer;
static lv_obj_t *s_hint;
static lv_obj_t *s_logo;
static lv_timer_t *s_timer;
static uint32_t s_logo_hide_ms;

static const lv_point_precise_t ROAD_1[] = {
    {-8, 33}, {39, 77}, {72, 38}, {111, 81}, {155, 24}, {208, 72},
};
static const lv_point_precise_t ROAD_2[] = {
    {-12, 134}, {38, 116}, {75, 162}, {116, 106}, {155, 155}, {214, 103},
};
static const lv_point_precise_t ROAD_3[] = {
    {-5, 199}, {48, 177}, {88, 213}, {137, 170}, {206, 208},
};
static const lv_point_precise_t ROAD_4[] = {
    {34, -4}, {59, 61}, {40, 130}, {72, 206},
};
static const lv_point_precise_t ROAD_5[] = {
    {132, -5}, {116, 53}, {146, 121}, {129, 226},
};

static uint32_t uptime_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000U);
}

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

static lv_obj_t *image_at(lv_obj_t *parent, const lv_image_dsc_t *source, int x, int y)
{
    lv_obj_t *object = lv_image_create(parent);
    lv_image_set_src(object, source);
    lv_obj_set_pos(object, x, y);
    lv_obj_remove_flag(object, LV_OBJ_FLAG_SCROLLABLE);
    return object;
}

static void add_road(const lv_point_precise_t *points, size_t count, uint32_t color,
                     int width)
{
    lv_obj_t *road = lv_line_create(s_map);
    lv_line_set_points(road, points, (uint32_t)count);
    lv_obj_set_pos(road, 0, 0);
    lv_obj_set_style_line_width(road, width, 0);
    lv_obj_set_style_line_color(road, lv_color_hex(color), 0);
    lv_obj_set_style_line_rounded(road, false, 0);
}

static void build_map(void)
{
    s_map = rect(s_scr, 14, 16, 212, 232, COLOR_MAP);
    lv_obj_set_style_clip_corner(s_map, true, 0);

    for (int x = 12; x < 212; x += 24) rect(s_map, x, 0, 1, 232, COLOR_GRID);
    for (int y = 12; y < 232; y += 24) rect(s_map, 0, y, 212, 1, COLOR_GRID);

    add_road(ROAD_1, sizeof(ROAD_1) / sizeof(ROAD_1[0]), COLOR_ROAD, 7);
    add_road(ROAD_2, sizeof(ROAD_2) / sizeof(ROAD_2[0]), COLOR_ROAD, 7);
    add_road(ROAD_3, sizeof(ROAD_3) / sizeof(ROAD_3[0]), COLOR_ROAD, 7);
    add_road(ROAD_4, sizeof(ROAD_4) / sizeof(ROAD_4[0]), COLOR_ROAD, 7);
    add_road(ROAD_5, sizeof(ROAD_5) / sizeof(ROAD_5[0]), COLOR_ROAD, 7);
    add_road(ROAD_1, sizeof(ROAD_1) / sizeof(ROAD_1[0]), COLOR_ROAD_EDGE, 2);
    add_road(ROAD_2, sizeof(ROAD_2) / sizeof(ROAD_2[0]), COLOR_ROAD_EDGE, 2);
    add_road(ROAD_3, sizeof(ROAD_3) / sizeof(ROAD_3[0]), COLOR_ROAD_EDGE, 2);
    add_road(ROAD_4, sizeof(ROAD_4) / sizeof(ROAD_4[0]), COLOR_ROAD_EDGE, 2);
    add_road(ROAD_5, sizeof(ROAD_5) / sizeof(ROAD_5[0]), COLOR_ROAD_EDGE, 2);

    s_uncertainty = lv_obj_create(s_map);
    lv_obj_remove_flag(s_uncertainty, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(s_uncertainty, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(s_uncertainty, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_uncertainty, 2, 0);
    lv_obj_set_style_border_color(s_uncertainty, lv_color_hex(COLOR_RED), 0);

    image_at(s_map, &spidey_img_marker_green, 123, 147);
    s_peer_marker = image_at(s_map, &spidey_img_marker_red, 168, 65);

    lv_obj_t *note = label(s_map, "RSSI / NO BEARING", &lv_font_montserrat_14,
                           COLOR_DIM);
    lv_obj_align(note, LV_ALIGN_BOTTOM_RIGHT, -5, -4);
}

static void build_original_skin(void)
{
    image_at(s_scr, &spidey_img_frame, 0, 0);
    image_at(s_scr, &spidey_img_hud, 22, 21);
    image_at(s_scr, &spidey_img_ruler, 14, 47);
    image_at(s_scr, &spidey_img_spider_button, 204, 10);
    image_at(s_scr, &spidey_img_tracking_button, 2, 218);
    image_at(s_scr, &spidey_img_character_land, -2, 284);
    image_at(s_scr, &spidey_img_character_man, 3, 256);
}

static uint32_t zone_color(spidey_zone_t zone)
{
    switch (zone) {
    case SPIDEY_ZONE_CAPTURE: return COLOR_GREEN;
    case SPIDEY_ZONE_NEAR: return COLOR_AMBER;
    case SPIDEY_ZONE_CLOSING: return 0xFF674A;
    case SPIDEY_ZONE_FAR: return COLOR_RED;
    case SPIDEY_ZONE_LOST:
    default: return COLOR_DIM;
    }
}

static void place_peer(spidey_zone_t zone, uint32_t color)
{
    static const int CENTER_X[] = {0, 178, 164, 148, 144};
    static const int CENTER_Y[] = {0, 76, 111, 136, 150};
    static const int RING_SIZE[] = {0, 82, 62, 44, 28};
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
    lv_obj_set_pos(s_peer_marker, center_x - 10, center_y - 11);
    lv_obj_set_style_border_color(s_uncertainty, lv_color_hex(color), 0);
}

static void refresh(lv_timer_t *timer)
{
    spidey_radio_snapshot_t snapshot;
    uint32_t color;
    const char *trend;

    (void)timer;
    spidey_radio_get_snapshot(&snapshot);
    color = zone_color(snapshot.tracker.zone);
    trend = snapshot.tracker.trend == SPIDEY_TREND_STRONGER ? "+" :
            (snapshot.tracker.trend == SPIDEY_TREND_WEAKER ? "-" : "=");

    lv_label_set_text(s_zone, spidey_tracker_zone_name(snapshot.tracker.zone));
    lv_obj_set_style_text_color(s_zone, lv_color_hex(color), 0);
    if (!snapshot.host_synced) {
        lv_label_set_text(s_rssi, "RADIO...");
    } else if (snapshot.tracker.zone == SPIDEY_ZONE_LOST) {
        lv_label_set_text(s_rssi, "RSSI --");
    } else {
        lv_label_set_text_fmt(s_rssi, "%d dBm %s", snapshot.tracker.filtered_rssi,
                              trend);
    }

    if (snapshot.peer_selected) {
        lv_label_set_text_fmt(s_peer, "%s  P#%06" PRIX32,
                              spidey_radio_role_name(snapshot.local_role),
                              snapshot.peer_id & 0xFFFFFFU);
    } else {
        lv_label_set_text_fmt(s_peer, "%s  SEARCHING",
                              spidey_radio_role_name(snapshot.local_role));
    }

    if (snapshot.peer_ping_age_ms < 1200U) {
        lv_label_set_text(s_hint, "INCOMING PING!");
    } else if (snapshot.local_ping_age_ms < 1200U) {
        lv_label_set_text(s_hint, snapshot.tracker.capture_ready ? "CAPTURE SENT!" :
                                                                "PING SENT");
    } else {
        lv_label_set_text(s_hint, "OK:PING  UP/DN:TEAM");
    }
    lv_obj_set_style_text_color(s_hint,
        snapshot.tracker.capture_ready ? lv_color_hex(COLOR_GREEN) :
                                         lv_color_hex(COLOR_DIM), 0);

    place_peer(snapshot.tracker.zone,
               snapshot.peer_role == SPIDEY_ROLE_BLUE ? COLOR_BLUE : COLOR_RED);

    if (s_logo != NULL && uptime_ms() >= s_logo_hide_ms) {
        lv_obj_add_flag(s_logo, LV_OBJ_FLAG_HIDDEN);
    }
}

void demo_spidey_enter(void)
{
    s_scr = rect(NULL, 0, 0, 240, 320, COLOR_BG);
    lv_obj_remove_flag(s_scr, LV_OBJ_FLAG_SCROLLABLE);

    build_map();
    build_original_skin();

    s_zone = label(s_scr, "LOST", &lv_font_montserrat_20, COLOR_DIM);
    lv_obj_set_pos(s_zone, 44, 250);
    s_rssi = label(s_scr, "RSSI --", &lv_font_montserrat_14, COLOR_TEXT);
    lv_obj_set_pos(s_rssi, 142, 254);
    s_peer = label(s_scr, "SEARCHING", &lv_font_montserrat_14, COLOR_TEXT);
    lv_obj_set_pos(s_peer, 44, 276);
    s_hint = label(s_scr, "OK:PING  UP/DN:TEAM", &lv_font_montserrat_14, COLOR_DIM);
    lv_obj_set_pos(s_hint, 44, 297);

    s_logo = image_at(s_scr, &spidey_img_logo, 49, 137);
    s_logo_hide_ms = uptime_ms() + 1250U;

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
        s_zone = s_rssi = s_peer = s_hint = s_logo = NULL;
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
