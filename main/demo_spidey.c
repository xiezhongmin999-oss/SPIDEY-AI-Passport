#include "demo.h"

#include "esp_timer.h"
#include "lvgl.h"
#include "spidey_assets.h"
#include "spidey_audio.h"
#include "spidey_radio.h"

#define COLOR_BG 0x000324
#define COLOR_MAP 0x041168
#define COLOR_GRID 0x082D8F
#define COLOR_ROAD 0x093DC6
#define COLOR_ROAD_EDGE 0x1279FF
#define COLOR_CYAN 0x5BDBFF
#define COLOR_RED 0xFF313B

static lv_obj_t *s_scr;
static lv_obj_t *s_map;
static lv_obj_t *s_peer_glow;
static lv_obj_t *s_peer_marker;
static lv_obj_t *s_music;
static lv_obj_t *s_chat;
static lv_obj_t *s_ping;
static lv_obj_t *s_rssi;
static lv_obj_t *s_sighting;
static lv_obj_t *s_logo;
static lv_timer_t *s_timer;
static uint32_t s_logo_hide_ms;

static const lv_point_precise_t ROAD_1[] = {
    {9, 73}, {52, 102}, {85, 67}, {124, 107}, {165, 63}, {217, 92},
};
static const lv_point_precise_t ROAD_2[] = {
    {4, 143}, {45, 129}, {82, 164}, {120, 127}, {159, 169}, {217, 133},
};
static const lv_point_precise_t ROAD_3[] = {
    {6, 214}, {56, 189}, {95, 220}, {136, 180}, {212, 215},
};
static const lv_point_precise_t ROAD_4[] = {
    {58, 32}, {68, 94}, {47, 152}, {73, 237},
};
static const lv_point_precise_t ROAD_5[] = {
    {156, 29}, {137, 89}, {166, 143}, {145, 240},
};

static const lv_image_dsc_t *const SIGHTING_FRAMES[] = {
    &spidey_img_new_sighting_1,
    &spidey_img_new_sighting_2,
    &spidey_img_new_sighting_3,
    &spidey_img_new_sighting_4,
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

static lv_obj_t *image_at(lv_obj_t *parent, const lv_image_dsc_t *source,
                          int x, int y)
{
    lv_obj_t *object = lv_image_create(parent);
    lv_image_set_src(object, source);
    lv_obj_set_pos(object, x, y);
    lv_obj_remove_flag(object, LV_OBJ_FLAG_SCROLLABLE);
    return object;
}

static void add_road(const lv_point_precise_t *points, size_t count,
                     uint32_t color, int width)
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
    s_map = rect(s_scr, 9, 10, 222, 260, COLOR_MAP);
    lv_obj_set_style_clip_corner(s_map, true, 0);
    for (int x = 11; x < 222; x += 22) rect(s_map, x, 0, 1, 260, COLOR_GRID);
    for (int y = 18; y < 260; y += 22) rect(s_map, 0, y, 222, 1, COLOR_GRID);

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

    s_peer_glow = lv_obj_create(s_map);
    lv_obj_remove_flag(s_peer_glow, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(s_peer_glow, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(s_peer_glow, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_peer_glow, 2, 0);
    lv_obj_set_style_border_color(s_peer_glow, lv_color_hex(COLOR_RED), 0);
    image_at(s_map, &spidey_img_marker_green, 41, 183);
    s_peer_marker = image_at(s_map, &spidey_img_marker_red, 157, 79);
}

static void build_skin(void)
{
    image_at(s_scr, &spidey_img_frame, 0, 0);
    image_at(s_scr, &spidey_img_hud, 20, 20);
    image_at(s_scr, &spidey_img_ruler, 20, 52);
    image_at(s_scr, &spidey_img_spider_button, 198, 10);
    image_at(s_scr, &spidey_img_character_land, 3, 270);
    image_at(s_scr, &spidey_img_character_man, 14, 244);
    s_music = image_at(s_scr, &spidey_img_music_muted, 7, 47);
    s_chat = image_at(s_scr, &spidey_img_chat, 74, 282);
    s_ping = image_at(s_scr, &spidey_img_ping, 155, 282);
}

static void place_peer(spidey_zone_t zone)
{
    static const int X[] = {0, 157, 133, 101, 67};
    static const int Y[] = {0, 79, 112, 145, 180};
    static const int RING[] = {0, 70, 58, 48, 40};
    int ring;

    if (zone == SPIDEY_ZONE_LOST) {
        lv_obj_add_flag(s_peer_marker, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_peer_glow, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_obj_remove_flag(s_peer_marker, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(s_peer_glow, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_pos(s_peer_marker, X[zone], Y[zone]);
    ring = RING[zone];
    lv_obj_set_size(s_peer_glow, ring, ring);
    lv_obj_set_pos(s_peer_glow, X[zone] + 20 - ring / 2,
                   Y[zone] + 22 - ring / 2);
}

static void refresh(lv_timer_t *timer)
{
    spidey_radio_snapshot_t radio;
    spidey_audio_snapshot_t audio;
    uint32_t timestamp = uptime_ms();
    bool logo_visible;

    (void)timer;
    spidey_radio_get_snapshot(&radio);
    spidey_audio_get_snapshot(&audio);
    place_peer(radio.tracker.zone);

    lv_image_set_src(s_music, audio.bgm_enabled ? &spidey_img_music_on :
                                                &spidey_img_music_muted);
    lv_obj_set_style_opa(s_chat,
        audio.transmitting || audio.receiving ? LV_OPA_COVER : LV_OPA_70, 0);
    lv_obj_set_style_opa(s_ping,
        radio.local_ping_age_ms < 700U ? LV_OPA_COVER : LV_OPA_80, 0);

    if (radio.tracker.zone == SPIDEY_ZONE_LOST) {
        lv_label_set_text(s_rssi, "--");
    } else {
        lv_label_set_text_fmt(s_rssi, "%d", radio.tracker.filtered_rssi);
    }

    logo_visible = s_logo != NULL && timestamp < s_logo_hide_ms &&
                   !audio.notification_active;
    if (s_logo != NULL && !logo_visible) lv_obj_add_flag(s_logo, LV_OBJ_FLAG_HIDDEN);
    if (audio.notification_active && !audio.transmitting && !audio.receiving &&
        !logo_visible) {
        uint32_t frame = (audio.notification_elapsed_ms / 120U) % 4U;
        lv_image_set_src(s_sighting, SIGHTING_FRAMES[frame]);
        lv_obj_remove_flag(s_sighting, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_sighting, LV_OBJ_FLAG_HIDDEN);
    }
}

void demo_spidey_enter(void)
{
    s_scr = rect(NULL, 0, 0, 240, 320, COLOR_BG);
    lv_obj_remove_flag(s_scr, LV_OBJ_FLAG_SCROLLABLE);
    build_map();
    build_skin();

    s_rssi = lv_label_create(s_scr);
    lv_obj_set_style_text_font(s_rssi, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_rssi, lv_color_hex(COLOR_CYAN), 0);
    lv_obj_set_pos(s_rssi, 187, 248);
    lv_label_set_text(s_rssi, "--");

    s_sighting = image_at(s_scr, &spidey_img_new_sighting_1, 65, 32);
    lv_obj_add_flag(s_sighting, LV_OBJ_FLAG_HIDDEN);
    s_logo = image_at(s_scr, &spidey_img_logo, 27, 145);
    s_logo_hide_ms = uptime_ms() + 1250U;

    (void)spidey_radio_start();
    spidey_audio_start();
    refresh(NULL);
    s_timer = lv_timer_create(refresh, 80, NULL);
    lv_screen_load(s_scr);
}

void demo_spidey_exit(void)
{
    if (s_timer != NULL) {
        lv_timer_delete(s_timer);
        s_timer = NULL;
    }
    spidey_audio_stop();
    spidey_radio_stop();
    if (s_scr != NULL) {
        lv_obj_delete(s_scr);
        s_scr = NULL;
        s_map = s_peer_glow = s_peer_marker = NULL;
        s_music = s_chat = s_ping = s_rssi = s_sighting = s_logo = NULL;
    }
}

void demo_spidey_key(bsp_btn_t btn, bsp_btn_ev_t ev)
{
    if (btn == BSP_BTN_UP && ev == BSP_BTN_CLICK) {
        spidey_audio_toggle_bgm();
    } else if (btn == BSP_BTN_DOWN && ev == BSP_BTN_PRESS) {
        spidey_audio_set_ptt(true);
    } else if (btn == BSP_BTN_DOWN && ev == BSP_BTN_RELEASE) {
        spidey_audio_set_ptt(false);
    } else if (btn == BSP_BTN_OK && ev == BSP_BTN_CLICK) {
        (void)spidey_radio_ping();
    }
    refresh(NULL);
}
