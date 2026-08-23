#include "spidey_audio.h"

#include <limits.h>
#include <string.h>

#include "bsp_audio.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_now.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "spidey_adpcm.h"
#include "spidey_audio_assets.h"
#include "spidey_radio.h"

#define AUDIO_SAMPLES_PER_FRAME 320U
#define AUDIO_BYTES_PER_FRAME (AUDIO_SAMPLES_PER_FRAME / 2U)
#define AUDIO_FRAME_MS 20U
#define AUDIO_RX_HOLD_MS 100U
#define AUDIO_RX_QUEUE_DEPTH 10U
#define AUDIO_WIFI_CHANNEL 6U
#define AUDIO_PROTOCOL_VERSION 1U
#define AUDIO_PACKET_TYPE_VOICE 1U
#define AUDIO_OUTPUT_VOLUME 82U

typedef struct __attribute__((packed)) {
    uint8_t magic[4];
    uint8_t version;
    uint8_t type;
    uint16_t sequence;
    uint32_t sender_id;
    int16_t predictor;
    int8_t index;
    uint8_t reserved;
    uint8_t encoded[AUDIO_BYTES_PER_FRAME];
} spidey_voice_packet_t;

typedef struct {
    SemaphoreHandle_t mutex;
    QueueHandle_t receive_queue;
    TaskHandle_t task;
    uint32_t local_id;
    uint32_t last_rx_ms;
    uint32_t notification_started_ms;
    uint32_t last_peer_id;
    uint32_t last_receive_sender_id;
    uint16_t transmit_sequence;
    uint16_t last_receive_sequence;
    uint16_t last_peer_ping_sequence;
    size_t bgm1_position;
    size_t bgm2_position;
    uint8_t bgm_gain_percent;
    bool initialized;
    bool active;
    bool radio_ready;
    bool format_ready;
    bool bgm_enabled;
    bool bgm_audible;
    bool ptt_requested;
    bool transmitting;
    bool receiving;
    bool notification_active;
    bool receive_sequence_valid;
    bool peer_ping_baseline_valid;
} spidey_audio_state_t;

static const char *TAG = "spidey_audio";
static const uint8_t BROADCAST_ADDRESS[ESP_NOW_ETH_ALEN] = {
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
};
static spidey_audio_state_t s_audio;

_Static_assert(sizeof(spidey_voice_packet_t) <= ESP_NOW_MAX_DATA_LEN,
               "voice packet exceeds ESP-NOW payload limit");

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000U);
}

static bool has_magic(const spidey_voice_packet_t *packet)
{
    return packet->magic[0] == 'S' && packet->magic[1] == 'V' &&
           packet->magic[2] == 'O' && packet->magic[3] == 'C';
}

static void receive_callback(const esp_now_recv_info_t *info,
                             const uint8_t *data, int length)
{
    spidey_voice_packet_t packet;

    (void)info;
    if (data == NULL || length != (int)sizeof(packet) ||
        s_audio.receive_queue == NULL) {
        return;
    }
    memcpy(&packet, data, sizeof(packet));
    if (!has_magic(&packet) || packet.version != AUDIO_PROTOCOL_VERSION ||
        packet.type != AUDIO_PACKET_TYPE_VOICE ||
        packet.sender_id == s_audio.local_id) {
        return;
    }

    /* Wi-Fi callbacks must never wait on the audio worker's mutex. The worker
     * validates activity and removes duplicate sender/sequence pairs. */
    (void)xQueueSend(s_audio.receive_queue, &packet, 0);
}

static esp_err_t init_esp_now(void)
{
    wifi_init_config_t wifi_config = WIFI_INIT_CONFIG_DEFAULT();
    esp_now_peer_info_t peer;
    uint8_t mac[6];
    esp_err_t err;

    err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;
    err = esp_wifi_init(&wifi_config);
    if (err != ESP_OK) return err;
    err = esp_wifi_set_storage(WIFI_STORAGE_RAM);
    if (err != ESP_OK) return err;
    err = esp_wifi_set_mode(WIFI_MODE_STA);
    if (err != ESP_OK) return err;
    err = esp_wifi_start();
    if (err != ESP_OK) return err;
    (void)esp_wifi_set_ps(WIFI_PS_NONE);
    err = esp_wifi_set_channel(AUDIO_WIFI_CHANNEL, WIFI_SECOND_CHAN_NONE);
    if (err != ESP_OK) return err;
    err = esp_read_mac(mac, ESP_MAC_WIFI_STA);
    if (err != ESP_OK) return err;
    s_audio.local_id = (uint32_t)mac[2] | ((uint32_t)mac[3] << 8) |
                       ((uint32_t)mac[4] << 16) | ((uint32_t)mac[5] << 24);

    err = esp_now_init();
    if (err != ESP_OK) return err;
    err = esp_now_register_recv_cb(receive_callback);
    if (err != ESP_OK) return err;

    memset(&peer, 0, sizeof(peer));
    memcpy(peer.peer_addr, BROADCAST_ADDRESS, ESP_NOW_ETH_ALEN);
    peer.channel = AUDIO_WIFI_CHANNEL;
    peer.ifidx = WIFI_IF_STA;
    peer.encrypt = false;
    err = esp_now_add_peer(&peer);
    if (err != ESP_OK && err != ESP_ERR_ESPNOW_EXIST) return err;
    return ESP_OK;
}

static uint8_t target_bgm_gain(const spidey_radio_snapshot_t *radio)
{
    int rssi;

    if (!radio->peer_selected || radio->tracker.zone == SPIDEY_ZONE_LOST) return 0;
    rssi = radio->tracker.filtered_rssi;
    if (rssi <= -90) return 12;
    if (rssi >= -55) return 100;
    return (uint8_t)(12 + ((rssi + 90) * 88) / 35);
}

static uint8_t approach_gain(uint8_t current, uint8_t target)
{
    if (current < target) {
        int next = current + 4;
        return (uint8_t)(next > target ? target : next);
    }
    if (current > target) {
        int next = current - 5;
        return (uint8_t)(next < target ? target : next);
    }
    return current;
}

static void scale_pcm(int16_t *destination, const int16_t *source,
                      size_t count, uint8_t gain_percent)
{
    for (size_t index = 0; index < count; ++index) {
        int32_t value = ((int32_t)source[index] * gain_percent) / 100;
        if (value > INT16_MAX) value = INT16_MAX;
        if (value < INT16_MIN) value = INT16_MIN;
        destination[index] = (int16_t)value;
    }
}

static void fill_looping_pcm(int16_t *destination, const int16_t *source,
                             size_t source_count, size_t *position,
                             uint8_t gain_percent)
{
    size_t written = 0;

    while (written < AUDIO_SAMPLES_PER_FRAME) {
        size_t available = source_count - *position;
        size_t count = AUDIO_SAMPLES_PER_FRAME - written;
        if (count > available) count = available;
        scale_pcm(destination + written, source + *position, count, gain_percent);
        written += count;
        *position += count;
        if (*position >= source_count) *position = 0;
    }
}

static size_t fill_one_shot_pcm(int16_t *destination, const int16_t *source,
                                size_t source_count, size_t *position)
{
    size_t count = source_count - *position;

    if (count > AUDIO_SAMPLES_PER_FRAME) count = AUDIO_SAMPLES_PER_FRAME;
    memcpy(destination, source + *position, count * sizeof(int16_t));
    if (count < AUDIO_SAMPLES_PER_FRAME) {
        memset(destination + count, 0,
               (AUDIO_SAMPLES_PER_FRAME - count) * sizeof(int16_t));
    }
    *position += count;
    return count;
}

static void start_notification(uint32_t timestamp)
{
    xSemaphoreTake(s_audio.mutex, portMAX_DELAY);
    s_audio.bgm2_position = 0;
    s_audio.notification_started_ms = timestamp;
    s_audio.notification_active = true;
    xSemaphoreGive(s_audio.mutex);
}

static void poll_peer_signal(const spidey_radio_snapshot_t *radio,
                             uint32_t timestamp)
{
    bool trigger = false;

    xSemaphoreTake(s_audio.mutex, portMAX_DELAY);
    if (!radio->peer_selected || radio->tracker.zone == SPIDEY_ZONE_LOST) {
        s_audio.peer_ping_baseline_valid = false;
        s_audio.last_peer_id = 0;
    } else if (!s_audio.peer_ping_baseline_valid ||
               s_audio.last_peer_id != radio->peer_id) {
        s_audio.last_peer_id = radio->peer_id;
        s_audio.last_peer_ping_sequence = radio->peer_ping_sequence;
        s_audio.peer_ping_baseline_valid = true;
    } else if (radio->peer_ping_sequence != s_audio.last_peer_ping_sequence) {
        s_audio.last_peer_ping_sequence = radio->peer_ping_sequence;
        trigger = true;
    }
    xSemaphoreGive(s_audio.mutex);
    if (trigger) start_notification(timestamp);
}

static void update_activity(bool transmitting, bool receiving, bool bgm_audible,
                            uint8_t gain)
{
    xSemaphoreTake(s_audio.mutex, portMAX_DELAY);
    s_audio.transmitting = transmitting;
    s_audio.receiving = receiving;
    s_audio.bgm_audible = bgm_audible;
    s_audio.bgm_gain_percent = gain;
    xSemaphoreGive(s_audio.mutex);
}

static void send_voice_frame(int16_t pcm[AUDIO_SAMPLES_PER_FRAME],
                             spidey_adpcm_state_t *encoder)
{
    spidey_voice_packet_t packet;
    size_t encoded_size;

    memset(&packet, 0, sizeof(packet));
    packet.magic[0] = 'S'; packet.magic[1] = 'V';
    packet.magic[2] = 'O'; packet.magic[3] = 'C';
    packet.version = AUDIO_PROTOCOL_VERSION;
    packet.type = AUDIO_PACKET_TYPE_VOICE;
    packet.sequence = ++s_audio.transmit_sequence;
    packet.sender_id = s_audio.local_id;
    packet.predictor = encoder->predictor;
    packet.index = encoder->index;
    encoded_size = spidey_adpcm_encode(pcm, AUDIO_SAMPLES_PER_FRAME, encoder,
                                       packet.encoded, sizeof(packet.encoded));
    if (encoded_size != sizeof(packet.encoded)) return;
    if (esp_now_send(BROADCAST_ADDRESS, (const uint8_t *)&packet,
                     sizeof(packet)) != ESP_OK) {
        ESP_LOGD(TAG, "voice frame dropped");
    }
}

static bool receive_voice_frame(spidey_voice_packet_t *packet,
                                int16_t pcm[AUDIO_SAMPLES_PER_FRAME])
{
    spidey_adpcm_state_t decoder = {
        .predictor = packet->predictor,
        .index = packet->index,
    };
    return spidey_adpcm_decode(packet->encoded, sizeof(packet->encoded),
                               AUDIO_SAMPLES_PER_FRAME, &decoder, pcm,
                               AUDIO_SAMPLES_PER_FRAME) ==
           AUDIO_SAMPLES_PER_FRAME;
}

static bool accept_voice_packet(const spidey_voice_packet_t *packet)
{
    bool accept;

    xSemaphoreTake(s_audio.mutex, portMAX_DELAY);
    accept = s_audio.active &&
             (!s_audio.receive_sequence_valid ||
              packet->sender_id != s_audio.last_receive_sender_id ||
              packet->sequence != s_audio.last_receive_sequence);
    if (accept) {
        s_audio.last_receive_sender_id = packet->sender_id;
        s_audio.last_receive_sequence = packet->sequence;
        s_audio.receive_sequence_valid = true;
    }
    xSemaphoreGive(s_audio.mutex);
    return accept;
}

static void audio_task(void *argument)
{
    int16_t pcm[AUDIO_SAMPLES_PER_FRAME];
    spidey_voice_packet_t received_packet;
    spidey_adpcm_state_t encoder;
    bool was_transmitting = false;

    (void)argument;
    spidey_adpcm_init(&encoder);
    for (;;) {
        spidey_radio_snapshot_t radio;
        uint32_t timestamp;
        uint32_t last_rx_ms;
        uint8_t gain;
        uint8_t target_gain;
        bool active;
        bool bgm_enabled;
        bool format_ready;
        bool ptt_requested;
        bool notification_active;
        size_t bgm2_position;

        xSemaphoreTake(s_audio.mutex, portMAX_DELAY);
        active = s_audio.active;
        bgm_enabled = s_audio.bgm_enabled;
        format_ready = s_audio.format_ready;
        ptt_requested = s_audio.ptt_requested;
        gain = s_audio.bgm_gain_percent;
        last_rx_ms = s_audio.last_rx_ms;
        notification_active = s_audio.notification_active;
        bgm2_position = s_audio.bgm2_position;
        xSemaphoreGive(s_audio.mutex);

        if (!active) {
            update_activity(false, false, false, 0);
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }
        if (!format_ready) {
            if (bsp_audio_set_format(SPIDEY_AUDIO_SAMPLE_RATE, 16, 1) != ESP_OK) {
                vTaskDelay(pdMS_TO_TICKS(100));
                continue;
            }
            bsp_audio_set_volume(AUDIO_OUTPUT_VOLUME);
            xSemaphoreTake(s_audio.mutex, portMAX_DELAY);
            if (s_audio.active) s_audio.format_ready = true;
            active = s_audio.active;
            xSemaphoreGive(s_audio.mutex);
            if (!active) continue;
        }

        timestamp = now_ms();
        spidey_radio_get_snapshot(&radio);
        poll_peer_signal(&radio, timestamp);

        if (ptt_requested && timestamp - last_rx_ms >= AUDIO_RX_HOLD_MS) {
            if (!was_transmitting) {
                spidey_adpcm_init(&encoder);
                xQueueReset(s_audio.receive_queue);
            }
            was_transmitting = true;
            update_activity(true, false, false, gain);
            if (bsp_audio_read(pcm, sizeof(pcm)) == ESP_OK) {
                send_voice_frame(pcm, &encoder);
            }
            continue;
        }
        if (was_transmitting) xQueueReset(s_audio.receive_queue);
        was_transmitting = false;

        if (xQueueReceive(s_audio.receive_queue, &received_packet, 0) == pdTRUE &&
            accept_voice_packet(&received_packet) &&
            receive_voice_frame(&received_packet, pcm)) {
            (void)bsp_audio_write(pcm, sizeof(pcm));
            timestamp = now_ms();
            xSemaphoreTake(s_audio.mutex, portMAX_DELAY);
            s_audio.last_rx_ms = timestamp;
            xSemaphoreGive(s_audio.mutex);
            update_activity(false, true, false, gain);
            continue;
        }
        if (timestamp - last_rx_ms < AUDIO_RX_HOLD_MS) {
            memset(pcm, 0, sizeof(pcm));
            (void)bsp_audio_write(pcm, sizeof(pcm));
            update_activity(false, true, false, gain);
            continue;
        }

        xSemaphoreTake(s_audio.mutex, portMAX_DELAY);
        notification_active = s_audio.notification_active;
        bgm2_position = s_audio.bgm2_position;
        xSemaphoreGive(s_audio.mutex);
        if (notification_active && bgm2_position < spidey_bgm2_sample_count) {
            size_t written = fill_one_shot_pcm(pcm, spidey_bgm2_pcm,
                                               spidey_bgm2_sample_count,
                                               &bgm2_position);
            (void)bsp_audio_write(pcm, sizeof(pcm));
            xSemaphoreTake(s_audio.mutex, portMAX_DELAY);
            s_audio.bgm2_position = bgm2_position;
            if (written < AUDIO_SAMPLES_PER_FRAME ||
                bgm2_position >= spidey_bgm2_sample_count) {
                s_audio.notification_active = false;
            }
            xSemaphoreGive(s_audio.mutex);
            update_activity(false, false, false, gain);
            continue;
        }

        target_gain = bgm_enabled ? target_bgm_gain(&radio) : 0;
        gain = approach_gain(gain, target_gain);
        if (target_gain > 0 || gain > 0) {
            xSemaphoreTake(s_audio.mutex, portMAX_DELAY);
            fill_looping_pcm(pcm, spidey_bgm1_pcm, spidey_bgm1_sample_count,
                             &s_audio.bgm1_position, gain);
            xSemaphoreGive(s_audio.mutex);
            (void)bsp_audio_write(pcm, sizeof(pcm));
            update_activity(false, false, gain > 0, gain);
        } else {
            if (!bgm_enabled || radio.tracker.zone == SPIDEY_ZONE_LOST) {
                xSemaphoreTake(s_audio.mutex, portMAX_DELAY);
                s_audio.bgm1_position = 0;
                xSemaphoreGive(s_audio.mutex);
            }
            update_activity(false, false, false, 0);
            vTaskDelay(pdMS_TO_TICKS(AUDIO_FRAME_MS));
        }
    }
}

esp_err_t spidey_audio_init(void)
{
    esp_err_t err;

    if (s_audio.initialized) return ESP_OK;
    memset(&s_audio, 0, sizeof(s_audio));
    s_audio.mutex = xSemaphoreCreateMutex();
    s_audio.receive_queue = xQueueCreate(AUDIO_RX_QUEUE_DEPTH,
                                         sizeof(spidey_voice_packet_t));
    if (s_audio.mutex == NULL || s_audio.receive_queue == NULL) {
        return ESP_ERR_NO_MEM;
    }
    err = init_esp_now();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "ESP-NOW init failed: %s", esp_err_to_name(err));
        return err;
    }
    s_audio.radio_ready = true;
    if (xTaskCreate(audio_task, "spidey_audio", 6144, NULL, 5,
                    &s_audio.task) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    s_audio.initialized = true;
    ESP_LOGI(TAG, "ESP-NOW voice ready on Wi-Fi channel %u, id=%08lx",
             AUDIO_WIFI_CHANNEL, (unsigned long)s_audio.local_id);
    return ESP_OK;
}

void spidey_audio_start(void)
{
    spidey_radio_snapshot_t radio;

    if (!s_audio.initialized) return;
    spidey_radio_get_snapshot(&radio);
    xQueueReset(s_audio.receive_queue);
    xSemaphoreTake(s_audio.mutex, portMAX_DELAY);
    s_audio.active = true;
    s_audio.format_ready = false;
    s_audio.bgm_enabled = false;
    s_audio.bgm_audible = false;
    s_audio.ptt_requested = false;
    s_audio.transmitting = false;
    s_audio.receiving = false;
    s_audio.notification_active = false;
    s_audio.bgm_gain_percent = 0;
    s_audio.bgm1_position = 0;
    s_audio.bgm2_position = spidey_bgm2_sample_count;
    s_audio.last_rx_ms = 0;
    s_audio.receive_sequence_valid = false;
    s_audio.peer_ping_baseline_valid =
        radio.peer_selected && radio.tracker.zone != SPIDEY_ZONE_LOST;
    s_audio.last_peer_id = s_audio.peer_ping_baseline_valid ? radio.peer_id : 0;
    s_audio.last_peer_ping_sequence = radio.peer_ping_sequence;
    xSemaphoreGive(s_audio.mutex);
}

void spidey_audio_stop(void)
{
    if (!s_audio.initialized) return;
    xSemaphoreTake(s_audio.mutex, portMAX_DELAY);
    s_audio.active = false;
    s_audio.ptt_requested = false;
    s_audio.bgm_enabled = false;
    s_audio.notification_active = false;
    s_audio.format_ready = false;
    xSemaphoreGive(s_audio.mutex);
    xQueueReset(s_audio.receive_queue);
}

void spidey_audio_toggle_bgm(void)
{
    if (!s_audio.initialized) return;
    xSemaphoreTake(s_audio.mutex, portMAX_DELAY);
    if (s_audio.active) s_audio.bgm_enabled = !s_audio.bgm_enabled;
    xSemaphoreGive(s_audio.mutex);
}

void spidey_audio_set_ptt(bool pressed)
{
    if (!s_audio.initialized) return;
    xSemaphoreTake(s_audio.mutex, portMAX_DELAY);
    s_audio.ptt_requested = s_audio.active && pressed;
    xSemaphoreGive(s_audio.mutex);
}

void spidey_audio_get_snapshot(spidey_audio_snapshot_t *snapshot)
{
    if (snapshot == NULL) return;
    memset(snapshot, 0, sizeof(*snapshot));
    if (!s_audio.initialized) return;
    xSemaphoreTake(s_audio.mutex, portMAX_DELAY);
    snapshot->initialized = s_audio.initialized;
    snapshot->active = s_audio.active;
    snapshot->radio_ready = s_audio.radio_ready;
    snapshot->bgm_enabled = s_audio.bgm_enabled;
    snapshot->bgm_audible = s_audio.bgm_audible;
    snapshot->transmitting = s_audio.transmitting;
    snapshot->receiving = s_audio.receiving;
    snapshot->notification_active = s_audio.notification_active;
    snapshot->bgm_volume_percent = s_audio.bgm_gain_percent;
    snapshot->notification_started_ms = s_audio.notification_started_ms;
    snapshot->notification_elapsed_ms =
        (uint32_t)((s_audio.bgm2_position * 1000U) /
                   SPIDEY_AUDIO_SAMPLE_RATE);
    xSemaphoreGive(s_audio.mutex);
}
