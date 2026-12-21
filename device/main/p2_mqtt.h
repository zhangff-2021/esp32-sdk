#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "p2_media_config.h"

#ifdef __cplusplus
extern "C" {
#endif

#define P2_MQTT_TOPIC_SESSION_GRANT "platform/{device_id}/session/grant"
#define P2_MQTT_TOPIC_TOKEN_GRANT "platform/{device_id}/token/grant"
#define P2_MQTT_TOPIC_SESSION_READY "platform/{device_id}/session/ready"
#define P2_MQTT_TOPIC_SESSION_END "platform/{device_id}/session/end"
#define P2_MQTT_TOPIC_WAKE "device/{device_id}/wake"
#define P2_MQTT_TOPIC_HANGUP "device/{device_id}/hangup"
#define P2_MQTT_TOPIC_TOKEN_REQUEST "device/{device_id}/token/request"

typedef enum {
    P2_MQTT_STATE_IDLE = 0,
    P2_MQTT_STATE_CONNECTING,
    P2_MQTT_STATE_CONNECTED,
    P2_MQTT_STATE_SUBSCRIBED,
    P2_MQTT_STATE_BACKOFF,
} p2_mqtt_state_t;

typedef struct {
    p2_mqtt_state_t state;
    bool connected;
    bool subscribed;
    bool subscription_rejected;
    int subscribe_msg_ids[4];
    unsigned subscribe_count;
    unsigned subscribed_count;
    int wake_msg_id;
    unsigned failures;
    uint32_t retry_at_ms;
} p2_mqtt_status_t;

typedef void (*p2_mqtt_session_grant_cb)(const char *payload, size_t length, void *ctx);
typedef void (*p2_mqtt_session_ready_cb)(const char *payload, size_t length, void *ctx);
typedef void (*p2_mqtt_session_end_cb)(const char *payload, size_t length, void *ctx);

bool p2_mqtt_endpoint_valid(const char *endpoint);
bool p2_mqtt_topic(char *out, size_t out_size, const char *pattern, const char *device_id);
bool p2_mqtt_wake_payload(char *out, size_t out_size, const char *device_id,
                          const char *wake_id, uint32_t wake_ts_ms, const char *trace_id);
uint32_t p2_mqtt_retry_at_ms(unsigned failures, uint32_t now_ms, uint32_t random);
esp_err_t p2_mqtt_start(const p2_mqtt_configuration_t *config, const char *device_id,
                        const char *certificate,
                        p2_mqtt_session_grant_cb on_grant,
                        p2_mqtt_session_ready_cb on_ready,
                        p2_mqtt_session_end_cb on_end,
                        void *ctx);
esp_err_t p2_mqtt_stop(void);
bool p2_mqtt_publish_wake(const char *device_id, const char *wake_id,
                          uint32_t wake_ts_ms, const char *trace_id);
bool p2_mqtt_publish_hangup(const char *device_id, const char *wake_id,
                            const char *session_id, const char *reason,
                            uint32_t hangup_ts_ms, const char *trace_id);
esp_err_t p2_mqtt_status(p2_mqtt_status_t *status);

#ifdef __cplusplus
}
#endif
