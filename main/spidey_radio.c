#include "spidey_radio.h"

#include <inttypes.h>
#include <limits.h>
#include <string.h>

#include "esp_log.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "host/ble_gap.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "nvs_flash.h"

#define SPIDEY_PAYLOAD_SIZE 15U
#define SPIDEY_PROTOCOL_VERSION 1U
#define SPIDEY_COMPANY_ID_LOW 0xFFU
#define SPIDEY_COMPANY_ID_HIGH 0xFFU
#define SPIDEY_PING_VISIBLE_MS 1200U

typedef struct {
    SemaphoreHandle_t mutex;
    spidey_tracker_t tracker;
    uint32_t local_id;
    uint32_t peer_id;
    uint32_t local_ping_ms;
    uint32_t peer_ping_ms;
    uint16_t local_ping_sequence;
    uint16_t peer_ping_sequence;
    spidey_role_t local_role;
    spidey_role_t peer_role;
    uint8_t own_addr_type;
    bool initialized;
    bool host_synced;
    bool active;
    bool peer_selected;
    bool local_ping_valid;
    bool peer_ping_valid;
} spidey_radio_state_t;

static const char *TAG = "spidey_radio";
static spidey_radio_state_t s_radio;

static int gap_event(struct ble_gap_event *event, void *context);
static int start_advertising(void);
static int start_scanning(void);

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000U);
}

static uint32_t read_u32_le(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) |
           ((uint32_t)bytes[2] << 16) | ((uint32_t)bytes[3] << 24);
}

static uint16_t read_u16_le(const uint8_t *bytes)
{
    return (uint16_t)((uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8));
}

static void write_u32_le(uint8_t *bytes, uint32_t value)
{
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
    bytes[2] = (uint8_t)(value >> 16);
    bytes[3] = (uint8_t)(value >> 24);
}

static void write_u16_le(uint8_t *bytes, uint16_t value)
{
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
}

static bool radio_should_run(void)
{
    bool should_run;

    xSemaphoreTake(s_radio.mutex, portMAX_DELAY);
    should_run = s_radio.active && s_radio.host_synced;
    xSemaphoreGive(s_radio.mutex);
    return should_run;
}

static void make_payload(uint8_t payload[SPIDEY_PAYLOAD_SIZE])
{
    xSemaphoreTake(s_radio.mutex, portMAX_DELAY);
    payload[0] = SPIDEY_COMPANY_ID_LOW;
    payload[1] = SPIDEY_COMPANY_ID_HIGH;
    payload[2] = 'S';
    payload[3] = 'P';
    payload[4] = 'D';
    payload[5] = 'Y';
    payload[6] = SPIDEY_PROTOCOL_VERSION;
    payload[7] = (uint8_t)s_radio.local_role;
    write_u32_le(payload + 8, s_radio.local_id);
    write_u16_le(payload + 12, s_radio.local_ping_sequence);
    payload[14] = 0;
    xSemaphoreGive(s_radio.mutex);
}

static bool parse_payload(const uint8_t *payload, size_t length, uint32_t *device_id,
                          spidey_role_t *role, uint16_t *ping_sequence)
{
    if (payload == NULL || length < SPIDEY_PAYLOAD_SIZE) return false;
    if (payload[0] != SPIDEY_COMPANY_ID_LOW || payload[1] != SPIDEY_COMPANY_ID_HIGH ||
        payload[2] != 'S' || payload[3] != 'P' || payload[4] != 'D' ||
        payload[5] != 'Y' || payload[6] != SPIDEY_PROTOCOL_VERSION ||
        payload[7] > SPIDEY_ROLE_BLUE) {
        return false;
    }
    *role = (spidey_role_t)payload[7];
    *device_id = read_u32_le(payload + 8);
    *ping_sequence = read_u16_le(payload + 12);
    return true;
}

static void accept_report(const struct ble_gap_disc_desc *report)
{
    struct ble_hs_adv_fields fields;
    uint32_t device_id;
    uint32_t timestamp;
    uint16_t ping_sequence;
    spidey_role_t role;
    int rc;

    memset(&fields, 0, sizeof(fields));
    rc = ble_hs_adv_parse_fields(&fields, report->data, report->length_data);
    if (rc != 0 || !parse_payload(fields.mfg_data, fields.mfg_data_len, &device_id,
                                  &role, &ping_sequence)) {
        return;
    }

    timestamp = now_ms();
    xSemaphoreTake(s_radio.mutex, portMAX_DELAY);
    if (device_id == s_radio.local_id) {
        xSemaphoreGive(s_radio.mutex);
        return;
    }

    spidey_tracker_tick(&s_radio.tracker, timestamp);
    if (!s_radio.peer_selected || s_radio.tracker.zone == SPIDEY_ZONE_LOST ||
        s_radio.peer_id == device_id) {
        bool same_peer = s_radio.peer_selected && s_radio.peer_id == device_id;
        if (!same_peer) {
            spidey_tracker_init(&s_radio.tracker);
            s_radio.peer_id = device_id;
            s_radio.peer_ping_sequence = ping_sequence;
            s_radio.peer_ping_valid = false;
        }
        s_radio.peer_selected = true;
        s_radio.peer_role = role;
        if (same_peer && s_radio.peer_ping_sequence != ping_sequence) {
            s_radio.peer_ping_sequence = ping_sequence;
            s_radio.peer_ping_ms = timestamp;
            s_radio.peer_ping_valid = true;
        }
        spidey_tracker_ingest(&s_radio.tracker, report->rssi, timestamp);
    }
    xSemaphoreGive(s_radio.mutex);
}

static int start_advertising(void)
{
    struct ble_hs_adv_fields fields;
    struct ble_gap_adv_params parameters;
    uint8_t payload[SPIDEY_PAYLOAD_SIZE];
    uint8_t own_addr_type;
    int rc;

    if (!radio_should_run() || ble_gap_adv_active()) return 0;
    make_payload(payload);

    memset(&fields, 0, sizeof(fields));
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.mfg_data = payload;
    fields.mfg_data_len = sizeof(payload);
    rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) return rc;

    memset(&parameters, 0, sizeof(parameters));
    parameters.conn_mode = BLE_GAP_CONN_MODE_NON;
    parameters.disc_mode = BLE_GAP_DISC_MODE_GEN;
    parameters.itvl_min = 160U; /* 100 ms in 0.625 ms units. */
    parameters.itvl_max = 240U;

    xSemaphoreTake(s_radio.mutex, portMAX_DELAY);
    own_addr_type = s_radio.own_addr_type;
    xSemaphoreGive(s_radio.mutex);
    return ble_gap_adv_start(own_addr_type, NULL, BLE_HS_FOREVER, &parameters,
                             gap_event, NULL);
}

static int start_scanning(void)
{
    struct ble_gap_disc_params parameters;
    uint8_t own_addr_type;

    if (!radio_should_run() || ble_gap_disc_active()) return 0;
    memset(&parameters, 0, sizeof(parameters));
    parameters.passive = 1;
    parameters.itvl = 80U;   /* 50 ms. */
    parameters.window = 48U; /* Listen for 30 ms per interval. */
    parameters.filter_duplicates = 0;

    xSemaphoreTake(s_radio.mutex, portMAX_DELAY);
    own_addr_type = s_radio.own_addr_type;
    xSemaphoreGive(s_radio.mutex);
    return ble_gap_disc(own_addr_type, BLE_HS_FOREVER, &parameters, gap_event, NULL);
}

static void restart_advertising(void)
{
    int rc;

    if (ble_gap_adv_active()) {
        rc = ble_gap_adv_stop();
        if (rc != 0) ESP_LOGW(TAG, "advertising stop failed: %d", rc);
    }
    rc = start_advertising();
    if (rc != 0) ESP_LOGW(TAG, "advertising start failed: %d", rc);
}

static int gap_event(struct ble_gap_event *event, void *context)
{
    (void)context;
    switch (event->type) {
    case BLE_GAP_EVENT_DISC:
        accept_report(&event->disc);
        break;
    case BLE_GAP_EVENT_DISC_COMPLETE:
        if (radio_should_run()) {
            int rc = start_scanning();
            if (rc != 0) ESP_LOGW(TAG, "scan restart failed: %d", rc);
        }
        break;
    case BLE_GAP_EVENT_ADV_COMPLETE:
        if (radio_should_run()) {
            int rc = start_advertising();
            if (rc != 0) ESP_LOGW(TAG, "advertising restart failed: %d", rc);
        }
        break;
    default:
        break;
    }
    return 0;
}

static void host_reset(int reason)
{
    ESP_LOGW(TAG, "NimBLE reset: %d", reason);
    xSemaphoreTake(s_radio.mutex, portMAX_DELAY);
    s_radio.host_synced = false;
    xSemaphoreGive(s_radio.mutex);
}

static void host_sync(void)
{
    uint8_t own_addr_type;
    bool active;
    int rc;

    rc = ble_hs_util_ensure_addr(0);
    if (rc == 0) rc = ble_hs_id_infer_auto(0, &own_addr_type);
    if (rc != 0) {
        ESP_LOGE(TAG, "cannot select BLE identity: %d", rc);
        return;
    }

    xSemaphoreTake(s_radio.mutex, portMAX_DELAY);
    s_radio.own_addr_type = own_addr_type;
    s_radio.host_synced = true;
    active = s_radio.active;
    xSemaphoreGive(s_radio.mutex);

    ESP_LOGI(TAG, "NimBLE synced, local id=%08" PRIX32, s_radio.local_id);
    if (active) {
        rc = start_advertising();
        if (rc != 0) ESP_LOGW(TAG, "advertising start failed: %d", rc);
        rc = start_scanning();
        if (rc != 0) ESP_LOGW(TAG, "scan start failed: %d", rc);
    }
}

static void host_task(void *context)
{
    (void)context;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

esp_err_t spidey_radio_init(void)
{
    uint8_t mac[6];
    esp_err_t err;

    if (s_radio.initialized) return ESP_OK;
    memset(&s_radio, 0, sizeof(s_radio));
    s_radio.mutex = xSemaphoreCreateMutex();
    if (s_radio.mutex == NULL) return ESP_ERR_NO_MEM;

    err = esp_read_mac(mac, ESP_MAC_BT);
    if (err != ESP_OK) return err;
    s_radio.local_id = (uint32_t)mac[2] | ((uint32_t)mac[3] << 8) |
                       ((uint32_t)mac[4] << 16) | ((uint32_t)mac[5] << 24);
    s_radio.local_role = (s_radio.local_id & 1U) ? SPIDEY_ROLE_RED : SPIDEY_ROLE_BLUE;
    spidey_tracker_init(&s_radio.tracker);

    err = nvs_flash_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "NVS init failed without erasing existing data: %s",
                 esp_err_to_name(err));
        return err;
    }
    err = nimble_port_init();
    if (err != ESP_OK) return err;

    ble_hs_cfg.reset_cb = host_reset;
    ble_hs_cfg.sync_cb = host_sync;
    s_radio.initialized = true;
    nimble_port_freertos_init(host_task);
    return ESP_OK;
}

esp_err_t spidey_radio_start(void)
{
    bool synced;
    int rc;

    if (!s_radio.initialized) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_radio.mutex, portMAX_DELAY);
    s_radio.active = true;
    synced = s_radio.host_synced;
    xSemaphoreGive(s_radio.mutex);
    if (!synced) return ESP_OK;

    rc = start_advertising();
    if (rc != 0) return ESP_FAIL;
    rc = start_scanning();
    return rc == 0 ? ESP_OK : ESP_FAIL;
}

void spidey_radio_stop(void)
{
    if (!s_radio.initialized) return;
    xSemaphoreTake(s_radio.mutex, portMAX_DELAY);
    s_radio.active = false;
    xSemaphoreGive(s_radio.mutex);
    if (ble_gap_adv_active()) (void)ble_gap_adv_stop();
    if (ble_gap_disc_active()) (void)ble_gap_disc_cancel();
}

esp_err_t spidey_radio_set_role(spidey_role_t role)
{
    bool update;

    if (!s_radio.initialized || role > SPIDEY_ROLE_BLUE) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(s_radio.mutex, portMAX_DELAY);
    s_radio.local_role = role;
    update = s_radio.active && s_radio.host_synced;
    xSemaphoreGive(s_radio.mutex);
    if (update) restart_advertising();
    return ESP_OK;
}

esp_err_t spidey_radio_ping(void)
{
    bool update;

    if (!s_radio.initialized) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_radio.mutex, portMAX_DELAY);
    ++s_radio.local_ping_sequence;
    s_radio.local_ping_ms = now_ms();
    s_radio.local_ping_valid = true;
    update = s_radio.active && s_radio.host_synced;
    xSemaphoreGive(s_radio.mutex);
    if (update) restart_advertising();
    return ESP_OK;
}

void spidey_radio_get_snapshot(spidey_radio_snapshot_t *snapshot)
{
    uint32_t timestamp;

    if (snapshot == NULL) return;
    memset(snapshot, 0, sizeof(*snapshot));
    snapshot->local_ping_age_ms = UINT32_MAX;
    snapshot->peer_ping_age_ms = UINT32_MAX;
    if (!s_radio.initialized) return;

    timestamp = now_ms();
    xSemaphoreTake(s_radio.mutex, portMAX_DELAY);
    spidey_tracker_tick(&s_radio.tracker, timestamp);
    spidey_tracker_snapshot(&s_radio.tracker, timestamp, &snapshot->tracker);
    snapshot->local_id = s_radio.local_id;
    snapshot->peer_id = s_radio.peer_id;
    snapshot->local_ping_sequence = s_radio.local_ping_sequence;
    snapshot->peer_ping_sequence = s_radio.peer_ping_sequence;
    snapshot->local_role = s_radio.local_role;
    snapshot->peer_role = s_radio.peer_role;
    snapshot->initialized = s_radio.initialized;
    snapshot->host_synced = s_radio.host_synced;
    snapshot->active = s_radio.active;
    snapshot->peer_selected = s_radio.peer_selected;
    if (s_radio.local_ping_valid) {
        snapshot->local_ping_age_ms = timestamp - s_radio.local_ping_ms;
    }
    if (s_radio.peer_ping_valid) {
        snapshot->peer_ping_age_ms = timestamp - s_radio.peer_ping_ms;
    }
    xSemaphoreGive(s_radio.mutex);
}

const char *spidey_radio_role_name(spidey_role_t role)
{
    return role == SPIDEY_ROLE_BLUE ? "BLUE" : "RED";
}
