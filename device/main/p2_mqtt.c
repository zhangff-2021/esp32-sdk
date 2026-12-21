#include "p2_mqtt.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "mqtt_client.h"

static const char *TAG = "p2_mqtt";
#define P2_MQTT_RETRY_BASE_MS 1000u
#define P2_MQTT_RETRY_MAX_MS 60000u

static esp_mqtt_client_handle_t s_client;
static p2_mqtt_configuration_t s_config;
static char s_device_id[65];
static p2_mqtt_session_grant_cb s_on_grant;
static p2_mqtt_session_ready_cb s_on_ready;
static p2_mqtt_session_end_cb s_on_end;
static void *s_ctx;
static p2_mqtt_status_t s_status;

static const char *const SUBSCRIBE_PATTERNS[] = {
    P2_MQTT_TOPIC_SESSION_GRANT,
    P2_MQTT_TOPIC_TOKEN_GRANT,
    P2_MQTT_TOPIC_SESSION_READY,
    P2_MQTT_TOPIC_SESSION_END,
};

#define P2_MQTT_SUBSCRIBE_COUNT (sizeof(SUBSCRIBE_PATTERNS) / sizeof(SUBSCRIBE_PATTERNS[0]))

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static bool p2_mqtt_topic_matches(const char *topic, size_t topic_len, const char *pattern)
{
    char expected[160];
    if (topic == NULL || pattern == NULL || !p2_mqtt_topic(expected, sizeof(expected),
                                                           pattern, s_device_id)) {
        return false;
    }
    size_t expected_len = strlen(expected);
    return topic_len == expected_len && strncmp(topic, expected, expected_len) == 0;
}

bool p2_mqtt_endpoint_valid(const char *endpoint)
{
    return endpoint != NULL && strncmp(endpoint, "mqtts://", 8) == 0 && endpoint[8] != '\0';
}

bool p2_mqtt_topic(char *out, size_t out_size, const char *pattern, const char *device_id)
{
    if (out == NULL || pattern == NULL || device_id == NULL || device_id[0] == '\0') {
        return false;
    }
    const char *marker = "{device_id}";
    const char *position = strstr(pattern, marker);
    if (position == NULL) {
        return false;
    }
    int prefix = (int)(position - pattern);
    const char *suffix = position + strlen(marker);
    int needed = prefix + (int)strlen(device_id) + (int)strlen(suffix);
    if (needed < 0 || (size_t)needed >= out_size) {
        return false;
    }
    int written = snprintf(out, out_size, "%.*s%s%s", prefix, pattern, device_id, suffix);
    return written == needed;
}

bool p2_mqtt_wake_payload(char *out, size_t out_size, const char *device_id,
                          const char *wake_id, uint32_t wake_ts_ms, const char *trace_id)
{
    if (out == NULL || device_id == NULL || wake_id == NULL || trace_id == NULL) {
        return false;
    }
    cJSON *root = cJSON_CreateObject();
    if (root == NULL) {
        return false;
    }
    bool ok = cJSON_AddStringToObject(root, "device_id", device_id) != NULL &&
              cJSON_AddStringToObject(root, "wake_id", wake_id) != NULL &&
              cJSON_AddNumberToObject(root, "wake_ts", (double)wake_ts_ms) != NULL &&
              cJSON_AddStringToObject(root, "trace_id", trace_id) != NULL &&
              cJSON_PrintPreallocated(root, out, (int)out_size, false);
    cJSON_Delete(root);
    return ok;
}

bool p2_mqtt_publish_hangup(const char *device_id, const char *wake_id,
                            const char *session_id, const char *reason,
                            uint32_t hangup_ts_ms, const char *trace_id)
{
    if (s_client == NULL || !s_status.connected || device_id == NULL ||
        wake_id == NULL || session_id == NULL || reason == NULL || trace_id == NULL ||
        strcmp(device_id, s_device_id) != 0) {
        return false;
    }
    char topic[160];
    char payload[512];
    cJSON *root = cJSON_CreateObject();
    if (root == NULL) {
        return false;
    }
    bool ok = cJSON_AddStringToObject(root, "device_id", device_id) != NULL &&
              cJSON_AddStringToObject(root, "wake_id", wake_id) != NULL &&
              cJSON_AddStringToObject(root, "session_id", session_id) != NULL &&
              cJSON_AddStringToObject(root, "reason", reason) != NULL &&
              cJSON_AddNumberToObject(root, "hangup_ts", (double)hangup_ts_ms) != NULL &&
              cJSON_AddStringToObject(root, "trace_id", trace_id) != NULL &&
              cJSON_PrintPreallocated(root, payload, (int)sizeof(payload), false) &&
              p2_mqtt_topic(topic, sizeof(topic), P2_MQTT_TOPIC_HANGUP, device_id);
    cJSON_Delete(root);
    if (!ok) {
        return false;
    }
    int msg_id = esp_mqtt_client_enqueue(s_client, topic, payload, 0, 1, 0, true);
    return msg_id >= 0;
}

uint32_t p2_mqtt_retry_at_ms(unsigned failures, uint32_t now_ms, uint32_t random)
{
    uint32_t shift = failures < 6 ? failures : 6;
    uint32_t delay = P2_MQTT_RETRY_BASE_MS << shift;
    delay = delay * (80u + (random % 41u)) / 100u;
    if (delay > P2_MQTT_RETRY_MAX_MS) {
        delay = P2_MQTT_RETRY_MAX_MS;
    }
    return now_ms + delay;
}

static void on_mqtt_event(void *arg, esp_event_base_t base, int32_t event_id, void *event_data)
{
    (void)arg;
    (void)base;
    esp_mqtt_event_handle_t event = event_data;
    if (event == NULL) {
        return;
    }
    switch (event_id) {
    case MQTT_EVENT_CONNECTED:
        s_status.state = P2_MQTT_STATE_CONNECTED;
        s_status.connected = true;
        s_status.subscribed = false;
        s_status.failures = 0;
        s_status.subscribe_count = 0;
        s_status.subscribed_count = 0;
        for (size_t index = 0; index < P2_MQTT_SUBSCRIBE_COUNT; ++index) {
            char topic[160];
            if (!p2_mqtt_topic(topic, sizeof(topic), SUBSCRIBE_PATTERNS[index], s_device_id)) {
                continue;
            }
            int msg_id = esp_mqtt_client_subscribe(s_client, topic, 1);
            if (msg_id >= 0) {
                s_status.subscribe_msg_ids[s_status.subscribe_count++] = msg_id;
                ESP_LOGI(TAG, "subscribed topic=%s msg_id=%d", topic, msg_id);
            }
        }
        ESP_LOGI(TAG, "MQTT connected; subscriptions queued count=%u",
                 (unsigned)s_status.subscribe_count);
        break;
    case MQTT_EVENT_SUBSCRIBED: {
        bool tracked = false;
        for (size_t index = 0; index < s_status.subscribe_count; ++index) {
            if (event->msg_id == s_status.subscribe_msg_ids[index]) {
                tracked = true;
                break;
            }
        }
        if (!tracked) {
            break;
        }
        bool granted = event->data != NULL && event->data_len == 1 &&
                       (unsigned char)event->data[0] <= 2;
        if (granted) {
            s_status.subscribed_count++;
        } else {
            s_status.subscription_rejected = true;
        }
        s_status.subscribed = s_status.subscribed_count == s_status.subscribe_count &&
                              s_status.subscribe_count > 0;
        s_status.state = s_status.subscribed ? P2_MQTT_STATE_SUBSCRIBED : P2_MQTT_STATE_CONNECTED;
        if (!granted) {
            s_status.retry_at_ms = p2_mqtt_retry_at_ms(s_status.failures++,
                                                       now_ms(), esp_random());
            ESP_LOGE(TAG, "SUBACK rejected msg_id=%d; keeping connection, retry_at_ms=%u",
                     event->msg_id, (unsigned)s_status.retry_at_ms);
        }
        break;
    }
    case MQTT_EVENT_PUBLISHED:
        if (event->msg_id == s_status.wake_msg_id) {
            ESP_LOGI(TAG, "wake published msg_id=%d", event->msg_id);
        }
        break;
    case MQTT_EVENT_DATA:
        if (event->topic != NULL && event->data != NULL &&
            (size_t)event->topic_len == strlen(s_config.publish_topic) &&
            strncmp(event->topic, s_config.publish_topic, (size_t)event->topic_len) == 0) {
            break;
        }
        if (s_on_ready != NULL &&
            p2_mqtt_topic_matches(event->topic, (size_t)event->topic_len,
                                  P2_MQTT_TOPIC_SESSION_READY)) {
            s_on_ready(event->data, (size_t)event->data_len, s_ctx);
        } else if (s_on_grant != NULL &&
            p2_mqtt_topic_matches(event->topic, (size_t)event->topic_len,
                                  P2_MQTT_TOPIC_SESSION_GRANT)) {
            s_on_grant(event->data, (size_t)event->data_len, s_ctx);
        } else if (s_on_end != NULL &&
                   p2_mqtt_topic_matches(event->topic, (size_t)event->topic_len,
                                         P2_MQTT_TOPIC_SESSION_END)) {
            s_on_end(event->data, (size_t)event->data_len, s_ctx);
        }
        break;
    case MQTT_EVENT_DISCONNECTED:
        s_status.connected = false;
        s_status.subscribed = false;
        s_status.subscribe_count = 0;
        s_status.subscribed_count = 0;
        s_status.state = P2_MQTT_STATE_BACKOFF;
        s_status.retry_at_ms = p2_mqtt_retry_at_ms(s_status.failures++,
                                                   now_ms(), esp_random());
        ESP_LOGW(TAG, "MQTT disconnected; retry_at_ms=%u", (unsigned)s_status.retry_at_ms);
        break;
    case MQTT_EVENT_ERROR:
        ESP_LOGE(TAG, "MQTT error type=%d", event->error_handle != NULL
                 ? (int)event->error_handle->error_type : -1);
        break;
    default:
        break;
    }
}

esp_err_t p2_mqtt_start(const p2_mqtt_configuration_t *config, const char *device_id,
                        const char *certificate,
                        p2_mqtt_session_grant_cb on_grant,
                        p2_mqtt_session_ready_cb on_ready,
                        p2_mqtt_session_end_cb on_end,
                        void *ctx)
{
    if (config == NULL || device_id == NULL || certificate == NULL ||
        !p2_mqtt_endpoint_valid(config->endpoint) || s_client != NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!p2_mqtt_topic(s_config.publish_topic, sizeof(s_config.publish_topic),
                       P2_MQTT_TOPIC_WAKE, device_id)) {
        return ESP_ERR_INVALID_ARG;
    }
    s_config = *config;
    strlcpy(s_device_id, device_id, sizeof(s_device_id));
    s_on_grant = on_grant;
    s_on_ready = on_ready;
    s_on_end = on_end;
    s_ctx = ctx;
    memset(&s_status, 0, sizeof(s_status));
    s_status.state = P2_MQTT_STATE_CONNECTING;

    esp_mqtt_client_config_t client_config = {
        .broker.address.uri = s_config.endpoint,
        .broker.verification.certificate = certificate,
        .broker.verification.skip_cert_common_name_check = false,
        .credentials.client_id = s_config.client_id,
        .credentials.username = s_config.username,
        .credentials.authentication.password = s_config.password,
        .session.protocol_ver = MQTT_PROTOCOL_V_3_1_1,
        .session.keepalive = 60,
        .session.disable_clean_session = false,
        .network.disable_auto_reconnect = true,
        .network.timeout_ms = 10000,
        .task.priority = 3,
        .task.stack_size = 6144,
        .buffer.size = 1024,
        .buffer.out_size = 1024,
        .outbox.limit = 16384,
    };
    s_client = esp_mqtt_client_init(&client_config);
    if (s_client == NULL) {
        return ESP_ERR_NO_MEM;
    }
    esp_err_t err = esp_mqtt_client_register_event(s_client, ESP_EVENT_ANY_ID, on_mqtt_event, NULL);
    if (err == ESP_OK) {
        err = esp_mqtt_client_start(s_client);
    }
    if (err != ESP_OK) {
        esp_mqtt_client_destroy(s_client);
        s_client = NULL;
        s_status.state = P2_MQTT_STATE_IDLE;
    }
    return err;
}

esp_err_t p2_mqtt_stop(void)
{
    if (s_client == NULL) {
        return ESP_OK;
    }
    esp_mqtt_client_stop(s_client);
    esp_mqtt_client_destroy(s_client);
    s_client = NULL;
    memset(&s_status, 0, sizeof(s_status));
    return ESP_OK;
}

bool p2_mqtt_publish_wake(const char *device_id, const char *wake_id,
                          uint32_t wake_ts_ms, const char *trace_id)
{
    if (s_client == NULL || !s_status.connected || device_id == NULL ||
        strcmp(device_id, s_device_id) != 0) {
        return false;
    }
    char topic[160];
    char payload[512];
    if (!p2_mqtt_topic(topic, sizeof(topic), P2_MQTT_TOPIC_WAKE, device_id) ||
        !p2_mqtt_wake_payload(payload, sizeof(payload), device_id, wake_id,
                              wake_ts_ms, trace_id)) {
        return false;
    }
    s_status.wake_msg_id = esp_mqtt_client_enqueue(s_client, topic, payload, 0, 1, 0, true);
    return s_status.wake_msg_id >= 0;
}

esp_err_t p2_mqtt_status(p2_mqtt_status_t *status)
{
    if (status == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *status = s_status;
    return ESP_OK;
}
