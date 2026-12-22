#include <stdio.h>
#include <string.h>
#include <time.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_wifi.h"
#include "cJSON.h"
#include "livekit.h"
#include "livekit_sandbox.h"
#include "media.h"
#include "board.h"
#include "example.h"
#include "p1_ready.h"
#include "p2_transport.h"
#include "p2_direct_dispatch.h"
#include "p2_direct_dispatch_metrics.h"
#include "p2_dispatch_credential.h"
#include "p2_wake_dedupe.h"
#include "p2_media_config.h"
#include "p2_handshake.h"
#include "p2_session_grant.h"
#include "p2_mqtt.h"

#if __has_include("p2_media_local_config.h")
#include "p2_media_local_config.h"
#define P2_MEDIA_STATIC_ENDPOINT P2_MEDIA_ENDPOINT
#define P2_MEDIA_STATIC_ROOM P2_MEDIA_ROOM
#define P2_MEDIA_STATIC_IDENTITY P2_MEDIA_IDENTITY
#define P2_MEDIA_STATIC_TOKEN P2_MEDIA_TOKEN
#endif

#ifndef P2_DEVICE_ID
#define P2_DEVICE_ID "dev_wjkwwcgc1bm1"
#endif

#ifndef P2_ALLOWED_READY_CALLER
#define P2_ALLOWED_READY_CALLER "agent-frontdesk"
#endif

#ifndef P2_DIRECT_DISPATCH_AGENT
#define P2_DIRECT_DISPATCH_AGENT "frontdesk"
#endif

#define P2_READY_TIMEOUT_MS 15000U
#define P2_RETRY_COOLDOWN_MS 30000ULL
#define P2_TOKEN_RENEWAL_MIN_INTERVAL_MS 10000ULL
#ifndef CONFIG_LK_P2_TOKEN_REFRESH_MARGIN_SEC
#define CONFIG_LK_P2_TOKEN_REFRESH_MARGIN_SEC 3600
#endif
#ifndef CONFIG_LK_P2_RECONNECT_MAX_ATTEMPTS
#define CONFIG_LK_P2_RECONNECT_MAX_ATTEMPTS 5
#endif
#ifndef CONFIG_LK_P2_RECONNECT_BACKOFF_MS
#define CONFIG_LK_P2_RECONNECT_BACKOFF_MS 2000
#endif
#ifndef CONFIG_LK_POC_SIMULATED_WAKE_DELAY_MS
#define CONFIG_LK_POC_SIMULATED_WAKE_DELAY_MS 20000
#endif
#ifndef CONFIG_LK_POC_SIMULATED_CALL_DURATION_MS
#define CONFIG_LK_POC_SIMULATED_CALL_DURATION_MS 30000
#endif
#define P2_SIMULATED_WAKE_DELAY_MS ((uint32_t)CONFIG_LK_POC_SIMULATED_WAKE_DELAY_MS)
#define P2_SIMULATED_CALL_DURATION_MS ((uint32_t)CONFIG_LK_POC_SIMULATED_CALL_DURATION_MS)
#define P2_METRIC_PERIODIC_LOG_MS 5000U

typedef enum {
    P2_SESSION_END_USER_HANGUP = 0,
    P2_SESSION_END_AGENT_ENDED,
    P2_SESSION_END_ERROR,
    P2_SESSION_END_DISCONNECTED,
} p2_session_end_reason_t;

typedef enum {
    P2_SESSION_END_END_REQUESTED = 0,
    P2_SESSION_END_ALREADY_IDLE,
    P2_SESSION_END_LOCAL_ONLY,
} p2_session_end_result_t;

static const char *p2_session_end_reason_name(p2_session_end_reason_t reason)
{
    switch (reason) {
    case P2_SESSION_END_USER_HANGUP:
        return "USER_HANGUP";
    case P2_SESSION_END_AGENT_ENDED:
        return "AGENT_ENDED";
    case P2_SESSION_END_ERROR:
        return "ERROR";
    case P2_SESSION_END_DISCONNECTED:
        return "DISCONNECTED";
    default:
        return "UNKNOWN";
    }
}

static const char *p2_session_end_result_name(p2_session_end_result_t result)
{
    switch (result) {
    case P2_SESSION_END_END_REQUESTED:
        return "END_REQUESTED";
    case P2_SESSION_END_ALREADY_IDLE:
        return "ALREADY_IDLE";
    case P2_SESSION_END_LOCAL_ONLY:
    default:
        return "LOCAL_ONLY";
    }
}

static uint32_t monotonic_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static uint64_t monotonic_ms64(void)
{
    return (uint64_t)(esp_timer_get_time() / 1000);
}

#ifdef CONFIG_LK_POC_SIMULATED_WAKE
static bool simulated_wake_pending;
static uint32_t simulated_wake_due_ms;
static uint32_t room_connected_ms;
static uint32_t simulated_wake_ms;
static uint32_t session_grant_ms;
static uint32_t agent_ready_ms;
static uint32_t live_transition_ms;
static uint32_t last_periodic_metric_ms;
static uint32_t wifi_reconnect_count;
static bool wifi_was_connected;
#endif

static const char *TAG = "livekit_example";
static const char *allowed_ready_caller = P2_ALLOWED_READY_CALLER;
static const char *allowed_grant_caller = "platform";

#ifdef CONFIG_LK_P2_USE_MQTT_CONTROL
extern const char p2_mqtt_ca[] asm("_binary_p2_mqtt_ca_pem_start");
#endif

static livekit_room_handle_t room_handle;
static char current_wake_id[64] = "";
#ifdef P2_MEDIA_ROOM
static char current_room[128] = P2_MEDIA_ROOM;
#else
static char current_room[128] = "room-a";
#endif
static uint32_t current_wake_ts_ms;
static p2_media_config_t media_config;
static p2_session_grant_t session_grant;
static p2_session_grant_t pending_grant;
static bool accepted_ready;
static bool wake_armed;
static bool leaving_room;
static p1_ready_signal_t accepted_signal;
static char accepted_ready_session_id[64];
static char accepted_ready_wake_id[64];
static char accepted_room[128];
static char accepted_server_utc[64];
static char accepted_agent_monotonic[64];
static p2_transport_state_t p2_transport;
static uint32_t ready_deadline_ms;
static bool direct_dispatch_active;
#if defined(CONFIG_LK_P2_DIRECT_DISPATCH)
static p2_wake_dedupe_t wake_dedupe;
#endif
static uint32_t reconnect_attempts;
static uint64_t reconnect_due_ms;
static bool reconnect_pending;
static bool force_token_renewal;
static uint64_t token_expires_monotonic_ms;
static uint64_t token_renewal_retry_ms;
static uint64_t token_last_renewed_ms;
static uint32_t token_renewal_attempts;
static char token_request_id[64];
static char token_trace_id[64];
#if defined(CONFIG_LK_P2_DIRECT_DISPATCH)
static uint32_t dedupe_wake_seq;
static uint32_t direct_agent_join_deadline_ms;
static uint32_t direct_dispatch_created_ms;
static bool direct_agent_joined;
static uint32_t direct_dispatch_retry_count;
#endif

static void log_p2_transport(const char *stage);
static bool schedule_reconnect_attempt(const char *reason);
static uint64_t monotonic_ms64(void);
static bool token_refresh_due(uint64_t now_ms);
static void update_token_deadline(void);
static void set_token_deadline_from_expires_in(uint32_t expires_in);
static uint32_t token_remaining_sec(uint64_t now_ms);
static uint64_t bounded_backoff_ms(uint32_t exponent);
static bool renew_media_token(const char *reason);
static void handle_token_renewal(void);
static void handle_reconnect_retry(void);
static void clear_session_locals(void);
static bool end_current_session(p2_session_end_reason_t reason, bool publish_hangup);
static bool apply_platform_session_grant(const char *payload, size_t length,
                                         const char *caller,
                                         char *reason_out, size_t reason_size);
static void on_session_grant(const livekit_rpc_invocation_t *invocation, void *ctx);
static void on_agent_ready(const livekit_rpc_invocation_t *invocation, void *ctx);
static void on_mqtt_session_grant(const char *payload, size_t length, void *ctx);
static void on_mqtt_session_ready(const char *payload, size_t length, void *ctx);
static void on_mqtt_session_end(const char *payload, size_t length, void *ctx);
#ifdef CONFIG_LK_POC_SIMULATED_WAKE
static void log_sim_wake_metrics(const char *stage);
#endif

void log_memory_info(const char *stage)
{
    size_t internal_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    size_t internal_largest = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    size_t psram_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    size_t psram_largest = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    ESP_LOGI(TAG, "[MEM] %s internal_free=%u internal_largest=%u psram_free=%u psram_largest=%u",
             stage, (unsigned)internal_free, (unsigned)internal_largest,
             (unsigned)psram_free, (unsigned)psram_largest);
}

void logMemoryAndStacks(const char *stage)
{
    UBaseType_t main_watermark = 0;
    UBaseType_t afeed_watermark = 0;
    UBaseType_t afetch_watermark = 0;
    TaskHandle_t main_handle = xTaskGetHandle("main");
    TaskHandle_t afeed_handle = xTaskGetHandle("afe_feed");
    TaskHandle_t afetch_handle = xTaskGetHandle("afe_fetch");
    if (main_handle != NULL) {
        main_watermark = uxTaskGetStackHighWaterMark(main_handle);
    }
    if (afeed_handle != NULL) {
        afeed_watermark = uxTaskGetStackHighWaterMark(afeed_handle);
    }
    if (afetch_handle != NULL) {
        afetch_watermark = uxTaskGetStackHighWaterMark(afetch_handle);
    }
    size_t internal_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    size_t psram_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    ESP_LOGI(TAG, "[MEM] %s internal_free=%u psram_free=%u stack_main=%u stack_afe_feed=%u stack_afe_fetch=%u",
             stage, (unsigned)internal_free, (unsigned)psram_free,
             (unsigned)main_watermark, (unsigned)afeed_watermark, (unsigned)afetch_watermark);
}

static void on_state_changed(livekit_connection_state_t state, void *ctx)
{
    (void)ctx;
    ESP_LOGI(TAG, "Room state changed: %s", livekit_connection_state_str(state));
    if (state == LIVEKIT_CONNECTION_STATE_CONNECTED) {
        bool reconnect_completed = reconnect_pending;
        p2_transport_mark_room_connected(&p2_transport);
        reconnect_pending = false;
        reconnect_attempts = 0;
        reconnect_due_ms = 0;
        force_token_renewal = false;
        token_renewal_retry_ms = 0;
        token_renewal_attempts = 0;
        if (reconnect_completed) {
            ESP_LOGI(TAG,
                     "[P2][RECONNECT] connected room=%s identity=%s capturer=%s room_kept=%d",
                     current_room, media_config.identity,
                     p2_capturer_state_name(p2_transport.capturer),
                     p2_transport.room_kept ? 1 : 0);
        }
        log_memory_info("connected");
#ifdef CONFIG_LK_POC_SIMULATED_WAKE
        room_connected_ms = monotonic_ms();
        wifi_was_connected = true;
        if (!simulated_wake_pending && p2_transport.room_kept &&
            p2_transport.capturer == P2_CAPTURER_SILENT) {
            simulated_wake_pending = true;
            simulated_wake_due_ms = monotonic_ms() + P2_SIMULATED_WAKE_DELAY_MS;
            ESP_LOGW(TAG,
                     "[P2][SIMULATED_WAKE] scheduled reason=LINK_STATE_MACHINE_TEST_ONLY delay_ms=%u capturer=%s",
                     (unsigned)P2_SIMULATED_WAKE_DELAY_MS,
                     p2_capturer_state_name(p2_transport.capturer));
        }
#endif
    }

    if (state == LIVEKIT_CONNECTION_STATE_RECONNECTING) {
        if (!leaving_room) {
            end_current_session(P2_SESSION_END_DISCONNECTED, false);
        }
        p2_transport_mark_room_reconnecting(&p2_transport);
        ESP_LOGW(TAG,
                 "[P2][RECONNECT] sdk reconnecting state=%s room=%s identity=%s "
                 "token_remaining_s=%u",
                 p2_call_state_name(p2_transport.call_state),
                 current_room, media_config.identity,
                 (unsigned)token_remaining_sec(monotonic_ms64()));
        return;
    }

    livekit_failure_reason_t reason = livekit_room_get_failure_reason(room_handle);
    if (reason != LIVEKIT_FAILURE_REASON_NONE) {
        ESP_LOGE(TAG, "Failure reason: %s", livekit_failure_reason_str(reason));
    }
    if (state == LIVEKIT_CONNECTION_STATE_DISCONNECTED ||
        state == LIVEKIT_CONNECTION_STATE_FAILED) {
        if (reason == LIVEKIT_FAILURE_REASON_BAD_TOKEN ||
            reason == LIVEKIT_FAILURE_REASON_UNAUTHORIZED) {
            force_token_renewal = true;
        }
        p2_transport_mark_room_disconnected(&p2_transport);
        end_current_session(P2_SESSION_END_DISCONNECTED, false);
        if (!leaving_room && media_config.mode == P2_HANDSHAKE_MODE_DIRECT) {
            schedule_reconnect_attempt("DISCONNECTED");
        }
#ifdef CONFIG_LK_POC_SIMULATED_WAKE
        wifi_was_connected = false;
#endif
        if (!leaving_room && reason != LIVEKIT_FAILURE_REASON_NONE &&
            media_config.mode != P2_HANDSHAKE_MODE_DIRECT &&
            p2_transport.active == P2_TRANSPORT_DIRECT_LIVEKIT) {
            p2_transport_fallback(&p2_transport, P2_TRANSPORT_REASON_CONNECT_FAILED);
            log_p2_transport("disconnect_failed");
        }
    }
}

static void log_p2_transport(const char *stage)
{
    ESP_LOGI(TAG,
             "[P2] transport %s active=%s configured=%s call_state=%s fallback_reason=%s room_kept=%d capturer=%s session_id=%s wake_id=%s room=%s trace_id=%s",
             stage,
             p2_transport_name(p2_transport.active),
             p2_transport_name(p2_transport.configured),
             p2_call_state_name(p2_transport.call_state),
             p2_transport_fallback_reason_name(p2_transport.fallback_reason),
             p2_transport.room_kept ? 1 : 0,
             p2_capturer_state_name(p2_transport.capturer),
             session_grant.session_id,
             current_wake_id,
             current_room,
             session_grant.trace_id);
}

static bool copy_json_string(const cJSON *object, const char *key, char *out, size_t out_size)
{
    const cJSON *value = cJSON_GetObjectItemCaseSensitive(object, key);
    if (!cJSON_IsString(value) || value->valuestring == NULL) {
        return false;
    }
    strlcpy(out, value->valuestring, out_size);
    return true;
}

static bool parse_iso8601_utc_epoch(const char *value, uint32_t *out)
{
    if (value == NULL || out == NULL || strlen(value) < 20) {
        return false;
    }
    unsigned year = 0;
    unsigned month = 0;
    unsigned day = 0;
    unsigned hour = 0;
    unsigned minute = 0;
    unsigned second = 0;
    if (sscanf(value, "%4u-%2u-%2uT%2u:%2u:%2u",
               &year, &month, &day, &hour, &minute, &second) != 6) {
        return false;
    }
    if (value[19] != 'Z' && value[19] != '.') {
        return false;
    }
    if (year < 1970 || month < 1 || month > 12 || day < 1 || day > 31 ||
        hour > 23 || minute > 59 || second > 60) {
        return false;
    }
    static const unsigned char days_in_month[] = {
        31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31
    };
    unsigned max_day = days_in_month[month - 1];
    bool leap = (year % 4 == 0) && ((year % 100 != 0) || (year % 400 == 0));
    if (month == 2 && leap) {
        max_day = 29;
    }
    if (day > max_day) {
        return false;
    }
    int adjusted_year = (int)year - (month <= 2 ? 1 : 0);
    unsigned adjusted_month = month > 2 ? month - 3 : month + 9;
    int era = (adjusted_year >= 0 ? adjusted_year : adjusted_year - 399) / 400;
    unsigned year_of_era = (unsigned)(adjusted_year - era * 400);
    unsigned day_of_year = (153 * adjusted_month + 2) / 5 + day - 1;
    unsigned day_of_era = year_of_era * 365 + year_of_era / 4 -
                          year_of_era / 100 + day_of_year;
    int days = era * 146097 + (int)day_of_era - 719468;
    if (days < 0) {
        return false;
    }
    uint64_t epoch = (uint64_t)days * 86400ULL +
                     (uint64_t)hour * 3600ULL +
                     (uint64_t)minute * 60ULL + second;
    if (epoch > UINT32_MAX) {
        return false;
    }
    *out = (uint32_t)epoch;
    return true;
}

static void reject_platform_session_grant(const char *reason, const char *trace_id,
                                          char *reason_out, size_t reason_size)
{
    ESP_LOGE(TAG, "[P2] session grant rejected reason=%s trace_id=%s",
             reason != NULL ? reason : "UNKNOWN",
             trace_id != NULL && trace_id[0] != '\0' ? trace_id : "trace-unknown");
    if (reason_out != NULL && reason_size > 0) {
        strlcpy(reason_out, reason != NULL ? reason : "UNKNOWN", reason_size);
    }
}

static bool apply_platform_session_grant(const char *payload, size_t length,
                                         const char *caller,
                                         char *reason_out, size_t reason_size)
{
    if (reason_out != NULL && reason_size > 0) {
        reason_out[0] = '\0';
    }
    if (caller == NULL || strcmp(caller, allowed_grant_caller) != 0) {
        reject_platform_session_grant("UNAUTHORIZED_GRANT_CALLER", "trace-unknown",
                                      reason_out, reason_size);
        return false;
    }
    if (payload == NULL || length == 0) {
        reject_platform_session_grant("Missing grant payload", "trace-unknown",
                                      reason_out, reason_size);
        return false;
    }
    cJSON *root = cJSON_Parse(payload);
    if (root == NULL) {
        reject_platform_session_grant("Invalid grant JSON", "trace-unknown",
                                      reason_out, reason_size);
        return false;
    }
    p2_session_grant_t candidate;
    p2_session_grant_clear(&candidate);
    bool parsed = copy_json_string(root, "device_id", candidate.device_id, sizeof(candidate.device_id)) &&
                  copy_json_string(root, "wake_id", candidate.wake_id, sizeof(candidate.wake_id)) &&
                  copy_json_string(root, "session_id", candidate.session_id, sizeof(candidate.session_id)) &&
                  copy_json_string(root, "dispatch_id", candidate.dispatch_id, sizeof(candidate.dispatch_id)) &&
                  copy_json_string(root, "room", candidate.room, sizeof(candidate.room)) &&
                  copy_json_string(root, "identity", candidate.identity, sizeof(candidate.identity)) &&
                  copy_json_string(root, "trace_id", candidate.trace_id, sizeof(candidate.trace_id));
    const cJSON *expires_at = cJSON_GetObjectItemCaseSensitive(root, "expires_at");
    if (cJSON_IsString(expires_at) && expires_at->valuestring != NULL) {
        if (!parse_iso8601_utc_epoch(expires_at->valuestring, &candidate.expires_at)) {
            parsed = false;
        }
    } else if (cJSON_IsNumber(expires_at) && expires_at->valuedouble > 0.0 &&
               expires_at->valuedouble <= (double)UINT32_MAX &&
               expires_at->valuedouble == (double)(uint32_t)expires_at->valuedouble) {
        candidate.expires_at = (uint32_t)expires_at->valuedouble;
    } else {
        parsed = false;
    }
    cJSON_Delete(root);
    if (!parsed) {
        reject_platform_session_grant("Invalid session grant", candidate.trace_id,
                                      reason_out, reason_size);
        return false;
    }

    uint32_t now_sec = (uint32_t)time(NULL);
    p2_session_grant_reason_t reason = p2_session_grant_apply(&pending_grant, &candidate,
                                                               P2_DEVICE_ID, current_wake_id,
                                                               current_room, media_config.identity,
                                                               now_sec);
    if (reason != P2_SESSION_GRANT_REASON_OK) {
        reject_platform_session_grant(p2_session_grant_reason_name(reason),
                                      candidate.trace_id, reason_out, reason_size);
        return false;
    }
    bool accepted = p2_transport_apply_session_grant(&p2_transport,
                                                     candidate.session_id,
                                                     candidate.dispatch_id,
                                                     candidate.wake_id,
                                                     candidate.room,
                                                     candidate.identity,
                                                     allowed_ready_caller,
                                                     candidate.trace_id);
    if (!accepted) {
        p2_session_grant_clear(&pending_grant);
        reject_platform_session_grant("GRANT_NOT_ACCEPTED", candidate.trace_id,
                                      reason_out, reason_size);
        return false;
    }
    session_grant = pending_grant;
    uint32_t now_ms = (uint32_t)esp_log_timestamp();
    cJSON *grant_root = cJSON_Parse(payload);
    accepted_server_utc[0] = '\0';
    if (grant_root != NULL) {
        copy_json_string(grant_root, "server_utc", accepted_server_utc,
                         sizeof(accepted_server_utc));
        cJSON_Delete(grant_root);
    }
    ESP_LOGI(TAG,
             "[P2][METRIC] stage=session_grant device_monotonic=%u server_utc=%s "
             "agent_monotonic=%s wake_ts=%u trace_id=%s",
             (unsigned)monotonic_ms(), accepted_server_utc,
             accepted_agent_monotonic[0] != '\0' ? accepted_agent_monotonic : "unknown",
             (unsigned)current_wake_ts_ms, session_grant.trace_id);
#ifdef CONFIG_LK_POC_SIMULATED_WAKE
    session_grant_ms = monotonic_ms();
    if (simulated_wake_ms != 0) {
        ESP_LOGI(TAG, "[P2][SIM_METRIC] wake_to_session_grant_ms=%u",
                 (unsigned)(session_grant_ms - simulated_wake_ms));
    }
#endif
    ready_deadline_ms = now_ms + P2_READY_TIMEOUT_MS;
    log_p2_transport("session_grant");
    return true;
}

static void on_session_grant(const livekit_rpc_invocation_t *invocation, void *ctx)
{
    (void)ctx;
    char reason[64];
    const char *caller = invocation != NULL ? invocation->caller_identity : NULL;
    const char *payload = invocation != NULL ? invocation->payload : NULL;
    if (!apply_platform_session_grant(payload,
                                      payload != NULL ? strlen(payload) : 0,
                                      caller, reason, sizeof(reason))) {
        livekit_rpc_return_error(reason[0] != '\0' ? reason : "Invalid session grant");
        return;
    }
    livekit_rpc_return_ok("{\"ok\":true,\"reason\":\"OK\",\"state\":\"WAIT_READY\"}");
}

static void on_mqtt_session_grant(const char *payload, size_t length, void *ctx)
{
    (void)ctx;
    char reason[64];
    if (!apply_platform_session_grant(payload, length, allowed_grant_caller,
                                      reason, sizeof(reason))) {
        ESP_LOGE(TAG, "[P2][MQTT] session grant rejected reason=%s", reason);
        return;
    }
    ESP_LOGI(TAG, "[P2][MQTT] session grant accepted; state=WAIT_READY");
}

static void on_mqtt_session_ready(const char *payload, size_t length, void *ctx)
{
    (void)payload;
    (void)length;
    (void)ctx;
    ESP_LOGI(TAG, "[P2][MQTT] session ready audit only; canonical source is LiveKit RPC");
}

static void on_mqtt_session_end(const char *payload, size_t length, void *ctx)
{
    (void)ctx;
    ESP_LOGI(TAG, "[P2][MQTT] session end payload=%zu audit only; direct dispatch owns cleanup", length);
    (void)payload;
}

static void on_participant_info(const livekit_participant_info_t *info, void *ctx)
{
    (void)ctx;
    if (info == NULL || info->identity == NULL ||
        p2_transport.call_state == P2_CALL_STATE_IDLE) {
        return;
    }
#if defined(CONFIG_LK_P2_DIRECT_DISPATCH)
    if (info->kind == LIVEKIT_PARTICIPANT_KIND_AGENT &&
        info->state == LIVEKIT_PARTICIPANT_STATE_ACTIVE && direct_dispatch_active &&
        !direct_agent_joined) {
        direct_agent_joined = true;
        direct_agent_join_deadline_ms = 0;
        ESP_LOGI(TAG, "[P2] agent joined identity=%s state=%s capturer=%s",
                 info->identity, p2_call_state_name(p2_transport.call_state),
                 p2_capturer_state_name(p2_transport.capturer));
        p2_direct_dispatch_log_stage(P2_DIRECT_DISPATCH_STAGE_CREATE_DISPATCH_TO_AGENT_JOINED,
                                     p2_transport.session.trace_id, current_wake_id,
                                     P2_DEVICE_ID, current_room, media_config.identity,
                                     p2_transport.session.dispatch_id,
                                     p2_transport.session.job_id,
                                     info->identity, "SUCCESS", "CREATE_DISPATCH_TO_AGENT_JOINED",
                                     direct_dispatch_created_ms != 0
                                         ? (unsigned long)(monotonic_ms() - direct_dispatch_created_ms)
                                         : 0);
        return;
    }
#endif
    if (info->state != LIVEKIT_PARTICIPANT_STATE_DISCONNECTED) {
        return;
    }
    if (p2_transport.session.agent_identity[0] == '\0' ||
        strcmp(info->identity, p2_transport.session.agent_identity) != 0) {
        return;
    }
    ESP_LOGI(TAG, "[P2] agent disconnected identity=%s; ending active session", info->identity);
    end_current_session(P2_SESSION_END_AGENT_ENDED, false);
}

static void on_agent_ready(const livekit_rpc_invocation_t *invocation, void *ctx)
{
    (void)ctx;
    const char *payload = invocation != NULL ? invocation->payload : NULL;
    if (payload == NULL) {
        livekit_rpc_return_error("Missing payload");
        return;
    }
    if (reconnect_pending ||
        p2_transport.call_state == P2_CALL_STATE_RECONNECTING ||
        livekit_room_get_state(room_handle) != LIVEKIT_CONNECTION_STATE_CONNECTED) {
        ESP_LOGW(TAG,
                 "[P2][OBSERVABILITY] agent_ready ignored reason=ROOM_NOT_CONNECTED "
                 "state=%s reconnect_pending=%d",
                 p2_call_state_name(p2_transport.call_state),
                 reconnect_pending ? 1 : 0);
        livekit_rpc_return_error("ROOM_NOT_CONNECTED");
        return;
    }
    cJSON *root = cJSON_Parse(payload);
    if (root == NULL) {
        livekit_rpc_return_error("Invalid JSON");
        return;
    }

    char session_id[sizeof(session_grant.session_id)];
    char wake_id[sizeof(session_grant.wake_id)];
    char room[sizeof(session_grant.room)];
    char dispatch_id[sizeof(session_grant.dispatch_id)];
    char job_id[128];
    char agent_identity[128];
    char model_ready_at[64];
    char server_utc[64] = {0};
    char agent_monotonic[64] = {0};
    char request_trace_id[sizeof(session_grant.trace_id)];
    char effective_server_utc[sizeof(session_grant.trace_id)];
    char effective_agent_monotonic[sizeof(session_grant.trace_id)];
    bool parsed = copy_json_string(root, "session_id", session_id, sizeof(session_id)) &&
                  copy_json_string(root, "wake_id", wake_id, sizeof(wake_id)) &&
                  copy_json_string(root, "room", room, sizeof(room)) &&
                  copy_json_string(root, "dispatch_id", dispatch_id, sizeof(dispatch_id)) &&
                  copy_json_string(root, "job_id", job_id, sizeof(job_id)) &&
                  copy_json_string(root, "agent_identity", agent_identity, sizeof(agent_identity)) &&
                  copy_json_string(root, "model_ready_at", model_ready_at, sizeof(model_ready_at)) &&
                  copy_json_string(root, "trace_id", request_trace_id, sizeof(request_trace_id));
    copy_json_string(root, "server_utc", server_utc, sizeof(server_utc));
    copy_json_string(root, "agent_monotonic", agent_monotonic, sizeof(agent_monotonic));
    const cJSON *model_ready_at_json = cJSON_GetObjectItemCaseSensitive(root, "model_ready_at");
    if (!cJSON_IsString(model_ready_at_json) || model_ready_at_json->valuestring == NULL ||
        model_ready_at_json->valuestring[0] == '\0') {
        parsed = false;
    }
    strlcpy(effective_server_utc,
            server_utc[0] != '\0' ? server_utc : model_ready_at,
            sizeof(effective_server_utc));
    strlcpy(effective_agent_monotonic,
             agent_monotonic[0] != '\0' ? agent_monotonic : "unknown",
             sizeof(effective_agent_monotonic));
    cJSON_Delete(root);
    if (!parsed) {
        livekit_rpc_return_error("Invalid ready payload");
        return;
    }
    if (!p2_session_grant_is_valid(&session_grant, (uint32_t)time(NULL))) {
        livekit_rpc_return_error("NO_SESSION_GRANT");
        return;
    }
    p1_ready_signal_t signal = {
        .session_id = session_id,
        .wake_id = wake_id,
        .room = room,
        .received_at_ms = (uint32_t)esp_log_timestamp()
    };
    p1_session_t session = {
        .session_id = session_grant.session_id,
        .wake_id = session_grant.wake_id,
        .room = session_grant.room,
        .wake_ms = current_wake_ts_ms != 0 ? current_wake_ts_ms : (uint32_t)esp_log_timestamp()
    };
    uint32_t now_ms = signal.received_at_ms;
#ifdef CONFIG_LK_POC_READY_CALLER_TOFU
    bool fields_match = p2_transport_ready_fields_match(session_id, wake_id, room,
                                                        dispatch_id, job_id, agent_identity,
                                                        request_trace_id, &p2_transport.session, NULL);
#else
    bool fields_match = p2_transport_ready_fields_match(session_id, wake_id, room,
                                                        dispatch_id, job_id, agent_identity,
                                                        request_trace_id, &p2_transport.session,
                                                        allowed_ready_caller);
#endif
    bool valid = fields_match && p1_ready_accept(&signal, &session, now_ms);
    bool duplicate = p1_ready_is_duplicate(&signal, &accepted_signal);
    bool stale = !valid && current_wake_ts_ms != 0 &&
                 signal.received_at_ms > current_wake_ts_ms + p1_ready_window_ms;
    bool caller_identity_matches_payload = invocation != NULL &&
                                           invocation->caller_identity != NULL &&
                                           strcmp(invocation->caller_identity, agent_identity) == 0;
#ifdef CONFIG_LK_POC_READY_CALLER_TOFU
    bool caller_was_bound = p2_transport.ready_caller_bound;
    bool tofu_candidate = caller_identity_matches_payload && fields_match &&
                          p2_transport.call_state == P2_CALL_STATE_WAIT_READY &&
                          !duplicate && !stale;
    bool authorized = caller_identity_matches_payload &&
                      (p2_transport.ready_caller_bound
                           ? strcmp(invocation->caller_identity, p2_transport.session.agent_identity) == 0
                           : tofu_candidate &&
                             p2_transport_ready_caller_authorized(&p2_transport,
                                                                  invocation->caller_identity,
                                                                  agent_identity));
    if (authorized && !caller_was_bound && p2_transport.ready_caller_bound) {
        ESP_LOGW(TAG,
                 "[P2][TOFU_BIND] caller=%s dispatch_id=%s job_id=%s trace_id=%s "
                 "reason=POC_ONLY_NOT_PRODUCTION",
                 invocation->caller_identity, dispatch_id, job_id, request_trace_id);
    }
#else
    bool authorized = caller_identity_matches_payload &&
                      strcmp(invocation->caller_identity, allowed_ready_caller) == 0 &&
                      strcmp(agent_identity, allowed_ready_caller) == 0;
#endif
    p1_ready_reason_t reason = P1_READY_REASON_OK;
    if (!authorized) {
        reason = P1_READY_REASON_UNAUTHORIZED;
    } else if (duplicate) {
        reason = P1_READY_REASON_DUPLICATE_READY;
    } else if (p2_transport.call_state != P2_CALL_STATE_WAIT_READY) {
        reason = P1_READY_REASON_NO_ACTIVE_WAKE;
    } else if (stale) {
        reason = P1_READY_REASON_STALE_READY;
    } else if (!valid) {
        reason = P1_READY_REASON_OLD_SESSION_READY;
    }

    p1_ready_ack_t ack = p1_ready_build_ack(reason, "SILENT", now_ms, request_trace_id);
    char ack_payload[256];
    snprintf(ack_payload, sizeof(ack_payload),
             "{\"ok\":%s,\"reason\":\"%s\",\"state\":\"%s\",\"received_at\":%u,\"trace_id\":\"%s\"}",
             ack.ok ? "true" : "false",
             p1_ready_reason_name(ack.reason),
             ack.ok ? "LIVE" : "SILENT",
             (unsigned)ack.received_at_ms,
             request_trace_id);
    ESP_LOGI(TAG,
             "[P1] ready source=%s session_id=%s wake_id=%s room=%s dispatch_id=%s job_id=%s agent_identity=%s trace_id=%s reason=%s",
             invocation->caller_identity != NULL ? invocation->caller_identity : "unknown",
             session_id, wake_id, room, dispatch_id, job_id, agent_identity,
             request_trace_id, p1_ready_reason_name(reason));

    if (!ack.ok) {
        livekit_rpc_return_error((char *)p1_ready_reason_name(reason));
        return;
    }
    bool transport_accepted = p2_transport_apply_ready(&p2_transport, session_id, wake_id,
                                                       room, dispatch_id, job_id,
                                                       agent_identity, request_trace_id);
    if (!transport_accepted) {
        livekit_rpc_return_error("READY_NOT_ACCEPTED");
        return;
    }
    ESP_LOGI(TAG,
             "[P2][OBSERVABILITY] agent_ready source=%s wake_id=%s room=%s dispatch_id=%s "
             "job_id=%s agent_identity=%s trace_id=%s server_utc=%s agent_monotonic=%s "
             "reason=OBSERVABILITY_ONLY",
             invocation->caller_identity != NULL ? invocation->caller_identity : "unknown",
             wake_id, room, dispatch_id, job_id, agent_identity, request_trace_id,
             effective_server_utc, effective_agent_monotonic);
    strlcpy(accepted_ready_session_id, session_id, sizeof(accepted_ready_session_id));
    strlcpy(accepted_ready_wake_id, wake_id, sizeof(accepted_ready_wake_id));
    strlcpy(accepted_room, room, sizeof(accepted_room));
    strlcpy(accepted_server_utc, effective_server_utc, sizeof(accepted_server_utc));
    strlcpy(accepted_agent_monotonic, effective_agent_monotonic,
            sizeof(accepted_agent_monotonic));
    accepted_signal.session_id = accepted_ready_session_id;
    accepted_signal.wake_id = accepted_ready_wake_id;
    accepted_signal.room = accepted_room;
    accepted_signal.received_at_ms = signal.received_at_ms;
    accepted_ready = true;
    wake_armed = false;
    ready_deadline_ms = 0;
    p1_media_set_live();
    ESP_LOGI(TAG,
             "[P2][METRIC] stage=agent_ready device_monotonic=%u server_utc=%s "
             "agent_monotonic=%s session_id=%s wake_id=%s trace_id=%s",
             (unsigned)monotonic_ms(),
             accepted_server_utc, accepted_agent_monotonic, session_id, wake_id,
             request_trace_id);
#ifdef CONFIG_LK_POC_SIMULATED_WAKE
    agent_ready_ms = monotonic_ms();
    live_transition_ms = monotonic_ms();
    if (simulated_wake_ms != 0) {
        ESP_LOGI(TAG,
                 "[P2][SIM_METRIC] wake_to_agent_ready_ms=%u ready_to_live_ms=%u "
                 "grant_to_agent_ready_ms=%u",
                 (unsigned)(agent_ready_ms - simulated_wake_ms),
                 (unsigned)(live_transition_ms - agent_ready_ms),
                 session_grant_ms != 0 ? (unsigned)(agent_ready_ms - session_grant_ms) : 0);
    }
#endif
    log_p2_transport("ready");
    livekit_rpc_return_ok(ack_payload);
}

void handle_ready_timeout(void)
{
    uint32_t now_ms = (uint32_t)esp_log_timestamp();
    if (ready_deadline_ms == 0 || now_ms < ready_deadline_ms) {
        return;
    }
#ifndef CONFIG_LK_P2_DIRECT_DISPATCH
    if (!p2_transport_apply_ready_timeout(&p2_transport)) {
        return;
    }
#endif
    end_current_session(P2_SESSION_END_ERROR, true);
}

static bool token_refresh_due(uint64_t now_ms)
{
    if (token_expires_monotonic_ms == 0) {
        return true;
    }
    uint64_t margin_ms = (uint64_t)CONFIG_LK_P2_TOKEN_REFRESH_MARGIN_SEC * 1000ULL;
    return now_ms >= token_expires_monotonic_ms ||
           token_expires_monotonic_ms - now_ms <= margin_ms;
}

static void update_token_deadline(void)
{
    uint32_t remaining = p2_media_config_remaining_sec(&media_config, (uint32_t)time(NULL));
    if (remaining == 0) {
        token_expires_monotonic_ms = 0;
        return;
    }
    token_expires_monotonic_ms = monotonic_ms64() + (uint64_t)remaining * 1000ULL;
}

static void set_token_deadline_from_expires_in(uint32_t expires_in)
{
    token_expires_monotonic_ms = expires_in == 0
                                     ? 0
                                     : monotonic_ms64() + (uint64_t)expires_in * 1000ULL;
}

static uint32_t token_remaining_sec(uint64_t now_ms)
{
    if (token_expires_monotonic_ms == 0 || token_expires_monotonic_ms <= now_ms) {
        return 0;
    }
    return (uint32_t)((token_expires_monotonic_ms - now_ms) / 1000ULL);
}

static uint64_t bounded_backoff_ms(uint32_t exponent)
{
    uint64_t backoff = (uint64_t)CONFIG_LK_P2_RECONNECT_BACKOFF_MS;
    while (exponent > 0 && backoff < 30000ULL) {
        backoff *= 2ULL;
        exponent--;
    }
    return backoff > 30000ULL ? 30000ULL : backoff;
}

static bool schedule_reconnect_attempt(const char *reason)
{
    if (media_config.mode != P2_HANDSHAKE_MODE_DIRECT || room_handle == NULL) {
        return false;
    }
    if (reconnect_pending && reconnect_due_ms != 0) {
        return false;
    }
    if (reconnect_attempts >= (uint32_t)CONFIG_LK_P2_RECONNECT_MAX_ATTEMPTS) {
        ESP_LOGW(TAG,
                 "[P2][RECONNECT] retry burst exhausted reason=%s attempts=%u "
                 "cooldown_ms=%llu room=%s identity=%s trace_id=%s token_remaining_s=%u",
                 reason != NULL ? reason : "UNKNOWN", (unsigned)reconnect_attempts,
                 (unsigned long long)P2_RETRY_COOLDOWN_MS,
                 current_room, media_config.identity, token_trace_id,
                 (unsigned)token_remaining_sec(monotonic_ms64()));
        reconnect_attempts = 0;
        reconnect_due_ms = monotonic_ms64() + P2_RETRY_COOLDOWN_MS;
        reconnect_pending = true;
        return true;
    }

    if (!p2_transport_mark_room_reconnecting(&p2_transport)) {
        ESP_LOGE(TAG,
                 "[P2][RECONNECT] state transition rejected reason=%s state=%s room=%s identity=%s",
                 reason != NULL ? reason : "UNKNOWN",
                 p2_call_state_name(p2_transport.call_state),
                 current_room, media_config.identity);
        return false;
    }
    uint64_t backoff = bounded_backoff_ms(reconnect_attempts);
    reconnect_attempts++;
    reconnect_due_ms = monotonic_ms64() + backoff;
    reconnect_pending = true;
    ESP_LOGW(TAG,
             "[P2][RECONNECT] scheduled reason=%s attempt=%u/%u backoff_ms=%llu "
             "reconnect_count=%u room=%s identity=%s trace_id=%s token_remaining_s=%u",
             reason != NULL ? reason : "UNKNOWN",
             (unsigned)reconnect_attempts,
             (unsigned)CONFIG_LK_P2_RECONNECT_MAX_ATTEMPTS,
             (unsigned long long)backoff, (unsigned)reconnect_attempts,
             current_room, media_config.identity, token_trace_id,
             (unsigned)token_remaining_sec(monotonic_ms64()));
    return true;
}

static bool renew_media_token(const char *reason)
{
    uint64_t monotonic = monotonic_ms64();
    if (token_request_id[0] == '\0') {
        snprintf(token_request_id, sizeof(token_request_id), "R-%llu-%u",
                 (unsigned long long)monotonic, (unsigned)token_renewal_attempts);
        snprintf(token_trace_id, sizeof(token_trace_id), "trace-renew-%llu",
                 (unsigned long long)monotonic);
    }

    p2_media_config_t candidate;
    if (!p2_handshake_fetch_media_with_request(&candidate, token_request_id, token_trace_id)) {
        ESP_LOGE(TAG,
                 "[P2][TOKEN] renew failed reason=%s request_id=%s trace_id=%s room=%s identity=%s",
                 reason != NULL ? reason : "UNKNOWN", token_request_id, token_trace_id,
                 current_room, media_config.identity);
        return false;
    }
    uint32_t remaining = candidate.expires_in;
    if (candidate.mode != P2_HANDSHAKE_MODE_DIRECT ||
        candidate.schema_version != P2_MEDIA_SCHEMA_VERSION ||
        strcmp(candidate.device_id, P2_DEVICE_ID) != 0 ||
        candidate.expires_in == 0 ||
        candidate.expires_in > P2_MEDIA_CACHE_HARD_LIMIT_SEC ||
        remaining == 0 ||
        strcmp(candidate.room, media_config.room) != 0 ||
        strcmp(candidate.room, current_room) != 0 ||
        strcmp(candidate.identity, media_config.identity) != 0 ||
        strcmp(candidate.endpoint, media_config.endpoint) != 0 ||
        !p2_media_config_token_matches(&candidate)) {
        ESP_LOGE(TAG,
                 "[P2][TOKEN] renew rejected reason=ROOM_IDENTITY_MISMATCH request_id=%s "
                 "trace_id=%s room=%s identity=%s token_remaining_s=%u",
                 token_request_id, token_trace_id, candidate.room, candidate.identity,
                 (unsigned)remaining);
        return false;
    }
    media_config = candidate;
    if (!p2_media_config_cache_save(&media_config)) {
        ESP_LOGW(TAG, "[P2][TOKEN] renewed token cache save failed request_id=%s trace_id=%s",
                 token_request_id, token_trace_id);
    }
    set_token_deadline_from_expires_in(media_config.expires_in);
    token_last_renewed_ms = monotonic_ms64();
    token_renewal_retry_ms = 0;
    token_renewal_attempts = 0;
    ESP_LOGI(TAG,
             "[P2][TOKEN] renew ok reason=%s request_id=%s trace_id=%s room=%s identity=%s "
             "token_remaining_s=%u",
             reason != NULL ? reason : "UNKNOWN", token_request_id, token_trace_id,
             current_room, media_config.identity, (unsigned)remaining);
    token_request_id[0] = '\0';
    token_trace_id[0] = '\0';
    return true;
}

static void handle_token_renewal(void)
{
    if (media_config.mode != P2_HANDSHAKE_MODE_DIRECT || reconnect_pending) {
        return;
    }
    uint64_t now_ms = monotonic_ms64();
    if (token_last_renewed_ms != 0 &&
        now_ms < token_last_renewed_ms + P2_TOKEN_RENEWAL_MIN_INTERVAL_MS) {
        return;
    }
    if (!token_refresh_due(now_ms) ||
        token_renewal_attempts >= (uint32_t)CONFIG_LK_P2_RECONNECT_MAX_ATTEMPTS) {
        return;
    }
    if (token_renewal_retry_ms != 0 && now_ms < token_renewal_retry_ms) {
        return;
    }
    if (renew_media_token("REFRESH_DUE")) {
        return;
    }

    token_renewal_attempts++;
    if (token_renewal_attempts >= (uint32_t)CONFIG_LK_P2_RECONNECT_MAX_ATTEMPTS) {
        token_renewal_attempts = 0;
        token_renewal_retry_ms = monotonic_ms64() + P2_RETRY_COOLDOWN_MS;
        ESP_LOGW(TAG,
                 "[P2][TOKEN] refresh burst exhausted cooldown_ms=%llu request_id=%s "
                 "trace_id=%s room=%s identity=%s token_remaining_s=%u",
                 (unsigned long long)P2_RETRY_COOLDOWN_MS,
                 token_request_id, token_trace_id, current_room,
                 media_config.identity,
                 (unsigned)token_remaining_sec(monotonic_ms64()));
        return;
    }
    uint64_t backoff = bounded_backoff_ms(token_renewal_attempts - 1);
    token_renewal_retry_ms = monotonic_ms64() + backoff;
    ESP_LOGW(TAG,
             "[P2][TOKEN] refresh retry scheduled attempt=%u/%u backoff_ms=%llu "
             "request_id=%s trace_id=%s room=%s identity=%s",
             (unsigned)token_renewal_attempts,
             (unsigned)CONFIG_LK_P2_RECONNECT_MAX_ATTEMPTS,
             (unsigned long long)backoff, token_request_id, token_trace_id,
             current_room, media_config.identity);
}

static void handle_reconnect_retry(void)
{
    uint64_t now_ms = monotonic_ms64();
    if (!reconnect_pending || reconnect_due_ms == 0 ||
        now_ms < reconnect_due_ms || room_handle == NULL) {
        return;
    }
    reconnect_due_ms = 0;
    if (media_config.mode != P2_HANDSHAKE_MODE_DIRECT) {
        reconnect_pending = false;
        return;
    }

    bool renewed = true;
    if (force_token_renewal || token_refresh_due(now_ms)) {
        renewed = renew_media_token("RECONNECT");
    }
    bool token_expired = token_expires_monotonic_ms == 0 ||
                         now_ms >= token_expires_monotonic_ms;
    if (!renewed && (force_token_renewal || token_expired)) {
        schedule_reconnect_attempt("TOKEN_RENEW_FAILED");
        return;
    }
    force_token_renewal = false;

    if (!p2_transport_mark_room_connecting(&p2_transport)) {
        ESP_LOGE(TAG,
                 "[P2][RECONNECT] state transition rejected state=%s room=%s identity=%s",
                 p2_call_state_name(p2_transport.call_state),
                 current_room, media_config.identity);
        schedule_reconnect_attempt("STATE_REJECTED");
        return;
    }
    ESP_LOGW(TAG,
             "[P2][RECONNECT] reconnecting attempt=%u/%u reconnect_count=%u room=%s identity=%s",
             (unsigned)reconnect_attempts,
             (unsigned)CONFIG_LK_P2_RECONNECT_MAX_ATTEMPTS,
             (unsigned)reconnect_attempts, current_room, media_config.identity);
    livekit_err_t err = livekit_room_connect(room_handle, media_config.endpoint, media_config.token);
    if (err != LIVEKIT_ERR_NONE) {
        ESP_LOGE(TAG,
                 "[P2][RECONNECT] connect failed attempt=%u/%u reconnect_count=%u room=%s identity=%s",
                 (unsigned)reconnect_attempts,
                 (unsigned)CONFIG_LK_P2_RECONNECT_MAX_ATTEMPTS,
                 (unsigned)reconnect_attempts, current_room, media_config.identity);
        schedule_reconnect_attempt("CONNECT_RETRY");
    }
}

#if defined(CONFIG_LK_P2_DIRECT_DISPATCH)
void handle_agent_join_timeout(void)
{
    uint32_t now_ms = monotonic_ms();
    if (direct_agent_join_deadline_ms == 0 || direct_agent_joined ||
        now_ms < direct_agent_join_deadline_ms) {
        return;
    }
    unsigned long elapsed_ms = direct_dispatch_created_ms != 0
                                   ? (unsigned long)(now_ms - direct_dispatch_created_ms)
                                   : 0;
    p2_direct_dispatch_log_failure("CREATE_DISPATCH_TO_AGENT_JOINED",
                                   p2_transport.session.trace_id, current_wake_id,
                                   P2_DEVICE_ID, current_room, media_config.identity,
                                   p2_transport.session.dispatch_id, "AGENT_JOIN_TIMEOUT",
                                   direct_dispatch_retry_count,
                                   CONFIG_LK_P2_AGENT_JOIN_TIMEOUT_MS, elapsed_ms);
    ESP_LOGE(TAG,
             "[P2] agent join timeout wake_id=%s trace_id=%s dispatch_id=%s elapsed_ms=%lu",
             current_wake_id, p2_transport.session.trace_id,
             p2_transport.session.dispatch_id, elapsed_ms);
    end_current_session(P2_SESSION_END_ERROR, true);
}
#endif

void handle_wake_detected(int wake_word_index, int wakenet_model_index)
{
    uint32_t now_ms = (uint32_t)esp_log_timestamp();
    snprintf(current_wake_id, sizeof(current_wake_id), "W-%lu", (unsigned long)now_ms);
    snprintf(p2_transport.session.trace_id, sizeof(p2_transport.session.trace_id), "trace-%lu",
             (unsigned long)now_ms);
    current_wake_ts_ms = now_ms;
#if defined(CONFIG_LK_P2_DIRECT_DISPATCH)
    char duplicate_dispatch_id[128] = "";
    char duplicate_job_id[128] = "";
    dedupe_wake_seq++;
    snprintf(current_wake_id, sizeof(current_wake_id), "W-%lu-%u",
             (unsigned long)now_ms, (unsigned)dedupe_wake_seq);
    p2_wake_dedupe_result_t dedupe_result = p2_wake_dedupe_begin(
        &wake_dedupe, P2_DEVICE_ID, current_wake_id, current_room, now_ms,
        duplicate_dispatch_id, sizeof(duplicate_dispatch_id),
        duplicate_job_id, sizeof(duplicate_job_id));
    if (dedupe_result == P2_WAKE_DEDUPE_RESULT_DUPLICATE) {
        p2_direct_dispatch_log_dedupe(p2_transport.session.trace_id, current_wake_id,
                                      P2_DEVICE_ID, current_room,
                                      duplicate_dispatch_id, duplicate_job_id,
                                      "DUPLICATE_WAKE", wake_dedupe.duplicate_wake,
                                      wake_dedupe.dedupe_hit, wake_dedupe.overflow);
        ESP_LOGW(TAG,
                 "[P2] duplicate wake ignored wake_id=%s trace_id=%s reason=DUPLICATE_WAKE "
                 "dispatch_id=%s job_id=%s state=%s capturer=%s",
                 current_wake_id, p2_transport.session.trace_id,
                 duplicate_dispatch_id, duplicate_job_id,
                 p2_call_state_name(p2_transport.call_state),
                 p2_capturer_state_name(p2_transport.capturer));
        current_wake_id[0] = '\0';
        return;
    }
#endif
    static uint32_t last_wake_ms;
    if (now_ms < last_wake_ms + 1000U) {
        ESP_LOGW(TAG, "[P2] wake ignored reason=RATE_LIMITED wake_id=%s trace_id=%s",
                 current_wake_id, p2_transport.session.trace_id);
        current_wake_id[0] = '\0';
        return;
    }
    last_wake_ms = now_ms;
    if (accepted_ready || wake_armed || direct_dispatch_active || !p2_transport.room_kept ||
        p2_transport.call_state != P2_CALL_STATE_IDLE) {
        ESP_LOGW(TAG,
                 "[P2] wake ignored reason=STATE_NOT_IDLE state=%s accepted_ready=%d "
                 "wake_id=%s trace_id=%s",
                 p2_call_state_name(p2_transport.call_state), accepted_ready ? 1 : 0,
                 current_wake_id, p2_transport.session.trace_id);
        current_wake_id[0] = '\0';
        return;
    }
#ifdef CONFIG_LK_POC_SIMULATED_WAKE
    simulated_wake_ms = monotonic_ms();
    session_grant_ms = 0;
    agent_ready_ms = 0;
    live_transition_ms = 0;
#endif
    if (!p2_transport_begin_wake(&p2_transport, current_wake_id,
                                 p2_transport.session.trace_id)) {
        current_wake_id[0] = '\0';
        return;
    }
#if defined(CONFIG_LK_P2_DIRECT_DISPATCH)
    direct_dispatch_active = true;
    p2_direct_dispatch_response_t dispatch_response;
    bool dispatched = p2_direct_dispatch_create(media_config.endpoint, current_room,
                                                P2_DEVICE_ID, media_config.identity,
                                                P2_DIRECT_DISPATCH_AGENT, current_wake_id,
                                                p2_transport.session.trace_id,
                                                &dispatch_response);
    if (!dispatched) {
        ESP_LOGE(TAG, "[P2] direct dispatch failed result=%s wake_id=%s trace_id=%s",
                 p2_direct_dispatch_result_name(dispatch_response.result),
                 current_wake_id, p2_transport.session.trace_id);
        direct_dispatch_active = false;
        end_current_session(P2_SESSION_END_ERROR, false);
        current_wake_id[0] = '\0';
        return;
    }
    p2_wake_dedupe_complete(&wake_dedupe, P2_DEVICE_ID, current_wake_id, current_room,
                            dispatch_response.dispatch_id, dispatch_response.job_id);
    direct_dispatch_retry_count = dispatch_response.retry_count;
    direct_dispatch_created_ms = monotonic_ms();
    direct_agent_joined = false;
    direct_agent_join_deadline_ms = direct_dispatch_created_ms +
                                    CONFIG_LK_P2_AGENT_JOIN_TIMEOUT_MS;
    if (!p2_transport_apply_direct_dispatch(&p2_transport, current_wake_id, current_room,
                                            media_config.identity, dispatch_response.dispatch_id,
                                            dispatch_response.job_id,
                                            dispatch_response.agent_identity,
                                            p2_transport.session.trace_id)) {
        ESP_LOGE(TAG, "[P2] direct dispatch state transition rejected wake_id=%s trace_id=%s",
                 current_wake_id, p2_transport.session.trace_id);
        p2_direct_dispatch_response_t cleanup_response;
        if (p2_direct_dispatch_delete(media_config.endpoint, current_room,
                                      dispatch_response.dispatch_id, current_wake_id,
                                      p2_transport.session.trace_id, &cleanup_response)) {
            ESP_LOGW(TAG,
                     "[P2] direct dispatch cleanup requested after transition failure "
                     "dispatch_id=%s trace_id=%s",
                     dispatch_response.dispatch_id, p2_transport.session.trace_id);
        }
        direct_dispatch_active = false;
        end_current_session(P2_SESSION_END_ERROR, false);
        current_wake_id[0] = '\0';
        return;
    }
    p1_media_set_live();
    p2_direct_dispatch_log_stage(P2_DIRECT_DISPATCH_STAGE_WAKE_TO_LIVE,
                                 p2_transport.session.trace_id, current_wake_id,
                                 P2_DEVICE_ID, current_room, media_config.identity,
                                 dispatch_response.dispatch_id, dispatch_response.job_id,
                                 dispatch_response.agent_identity, "SUCCESS", "",
                                 monotonic_ms() - current_wake_ts_ms);
    ESP_LOGI(TAG,
             "[P2] wake detected word=%d model=%d wake_id=%s wake_ts=%u trace_id=%s "
             "dispatch_id=%s state=LIVE first_audio_may_be_lost=1",
             wake_word_index, wakenet_model_index, current_wake_id,
             current_wake_ts_ms, p2_transport.session.trace_id,
             dispatch_response.dispatch_id);
    p2_direct_dispatch_log_dedupe(p2_transport.session.trace_id, current_wake_id,
                                  P2_DEVICE_ID, current_room,
                                  dispatch_response.dispatch_id, dispatch_response.job_id,
                                  "NEW_WAKE", wake_dedupe.duplicate_wake,
                                  wake_dedupe.dedupe_hit, wake_dedupe.overflow);
#else
    wake_armed = true;
#ifdef CONFIG_LK_P2_USE_MQTT_CONTROL
    if (p2_mqtt_publish_wake(P2_DEVICE_ID, current_wake_id,
                             current_wake_ts_ms, p2_transport.session.trace_id)) {
        ESP_LOGI(TAG, "[P2][MQTT] wake queued wake_id=%s trace_id=%s",
                 current_wake_id, p2_transport.session.trace_id);
    } else {
        ESP_LOGE(TAG, "[P2][MQTT] wake queue failed wake_id=%s trace_id=%s",
                 current_wake_id, p2_transport.session.trace_id);
    }
#endif
    ESP_LOGI(TAG,
             "[P2] wake detected word=%d model=%d wake_id=%s wake_ts=%u trace_id=%s state=WAIT_GRANT",
             wake_word_index, wakenet_model_index, current_wake_id,
             current_wake_ts_ms, p2_transport.session.trace_id);
#endif
    logMemoryAndStacks("wake_detected");
    log_p2_transport("wake_detected");
}

void p2_monitor_task(void *arg)
{
    (void)arg;
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        handle_ready_timeout();
        handle_token_renewal();
        handle_reconnect_retry();
#ifdef CONFIG_LK_P2_DIRECT_DISPATCH
        handle_agent_join_timeout();
        p2_wake_dedupe_cleanup(&wake_dedupe, (uint32_t)esp_log_timestamp());
#endif
#ifdef CONFIG_LK_POC_SIMULATED_WAKE
        wifi_ap_record_t ap_record;
        bool wifi_connected = esp_wifi_sta_get_ap_info(&ap_record) == ESP_OK;
        if (wifi_was_connected && !wifi_connected) {
            wifi_reconnect_count++;
            ESP_LOGW(TAG, "[P2][SIM_METRIC] wifi_disconnect detected rssi=%d reconnect_count=%u",
                     ap_record.rssi, (unsigned)wifi_reconnect_count);
        } else if (!wifi_was_connected && wifi_connected) {
            ESP_LOGW(TAG, "[P2][SIM_METRIC] wifi_reconnect detected rssi=%d reconnect_count=%u",
                     ap_record.rssi, (unsigned)wifi_reconnect_count);
        }
        wifi_was_connected = wifi_connected;
        if (simulated_wake_pending && p2_transport.room_kept &&
            p2_transport.capturer == P2_CAPTURER_SILENT &&
            p2_transport.call_state == P2_CALL_STATE_IDLE &&
            monotonic_ms() >= simulated_wake_due_ms) {
            simulated_wake_pending = false;
            ESP_LOGW(TAG,
                     "[P2][SIMULATED_WAKE] inject reason=LINK_STATE_MACHINE_TEST_ONLY word=0 model=0 state=%s",
                     p2_call_state_name(p2_transport.call_state));
            handle_wake_detected(0, 0);
        }
        if (monotonic_ms() >= last_periodic_metric_ms + P2_METRIC_PERIODIC_LOG_MS) {
            last_periodic_metric_ms = monotonic_ms();
            log_sim_wake_metrics("periodic_5s");
        }
#endif
        logMemoryAndStacks("periodic");
    }
}

static void clear_session_locals(void)
{
    accepted_ready = false;
    wake_armed = false;
    direct_dispatch_active = false;
    ready_deadline_ms = 0;
    current_wake_ts_ms = 0;
    current_wake_id[0] = '\0';
    p2_session_grant_clear(&session_grant);
    p2_session_grant_clear(&pending_grant);
    accepted_ready_session_id[0] = '\0';
    accepted_ready_wake_id[0] = '\0';
    accepted_room[0] = '\0';
    accepted_server_utc[0] = '\0';
    accepted_agent_monotonic[0] = '\0';
    memset(&accepted_signal, 0, sizeof(accepted_signal));
#ifdef CONFIG_LK_POC_SIMULATED_WAKE
    simulated_wake_ms = 0;
    session_grant_ms = 0;
    agent_ready_ms = 0;
    live_transition_ms = 0;
#endif
#if defined(CONFIG_LK_P2_DIRECT_DISPATCH)
    direct_agent_join_deadline_ms = 0;
    direct_dispatch_created_ms = 0;
    direct_agent_joined = false;
    direct_dispatch_retry_count = 0;
#endif
}

static bool end_current_session(p2_session_end_reason_t reason, bool publish_hangup)
{
    const char *stage = p2_session_end_reason_name(reason);
    p2_session_end_result_t result = P2_SESSION_END_LOCAL_ONLY;
    if (!accepted_ready && !direct_dispatch_active &&
        p2_transport.call_state == P2_CALL_STATE_IDLE) {
        p2_direct_dispatch_log_session_end(p2_transport.session.trace_id,
                                           current_wake_id, P2_DEVICE_ID, current_room,
                                           p2_transport.session.dispatch_id,
                                           p2_transport.session.job_id,
                                           stage,
                                           p2_session_end_result_name(P2_SESSION_END_ALREADY_IDLE),
                                           p2_transport.room_kept,
                                           p2_capturer_state_name(p2_transport.capturer));
        ESP_LOGI(TAG, "[P2] session end ignored reason=%s result=ALREADY_IDLE room_kept=%d",
                 stage, p2_transport.room_kept ? 1 : 0);
        return false;
    }
    char wake_id[64];
    char dispatch_id[128];
    char job_id[128];
    char trace_id[128];
    const char *dispatch_delete_result = "SKIPPED";
    strlcpy(wake_id, p2_transport.session.wake_id, sizeof(wake_id));
    if (wake_id[0] == '\0') {
        strlcpy(wake_id, current_wake_id, sizeof(wake_id));
    }
    strlcpy(dispatch_id, p2_transport.session.dispatch_id, sizeof(dispatch_id));
    strlcpy(job_id, p2_transport.session.job_id, sizeof(job_id));
    strlcpy(trace_id, p2_transport.session.trace_id, sizeof(trace_id));
#ifdef CONFIG_LK_P2_DIRECT_DISPATCH
    if (publish_hangup && dispatch_id[0] != '\0') {
        p2_direct_dispatch_response_t delete_response;
        bool dispatch_deleted = p2_direct_dispatch_delete(media_config.endpoint, current_room,
                                                          dispatch_id, wake_id, trace_id,
                                                          &delete_response);
        dispatch_delete_result = dispatch_deleted
                                     ? "END_REQUESTED"
                                     : p2_direct_dispatch_result_name(delete_response.result);
        if (dispatch_deleted) {
            result = P2_SESSION_END_END_REQUESTED;
        }
    }
#endif
#ifdef CONFIG_LK_P2_USE_MQTT_CONTROL
    if (publish_hangup && p2_transport.session.session_id[0] != '\0') {
        char reason[32];
        strlcpy(reason, stage, sizeof(reason));
        p2_mqtt_publish_hangup(P2_DEVICE_ID, p2_transport.session.wake_id,
                               p2_transport.session.session_id, reason,
                               (uint32_t)esp_log_timestamp(),
                               p2_transport.session.trace_id);
        result = P2_SESSION_END_END_REQUESTED;
    }
#endif
    p1_media_set_silent();
#ifdef CONFIG_LK_P2_DIRECT_DISPATCH
    p2_wake_dedupe_clear(&wake_dedupe);
#endif
    clear_session_locals();
    p2_transport_apply_hangup(&p2_transport);
    p2_direct_dispatch_log_session_end(trace_id, wake_id, P2_DEVICE_ID, current_room,
                                       dispatch_id, job_id, stage,
                                       p2_session_end_result_name(result),
                                       p2_transport.room_kept,
                                       p2_capturer_state_name(p2_transport.capturer));
    ESP_LOGI(TAG,
             "[P2] session ended reason=%s result=%s room_kept=%d capturer=%s "
             "dispatch_delete_result=%s wake_id=%s dispatch_id=%s job_id=%s trace_id=%s",
             stage, p2_session_end_result_name(result), p2_transport.room_kept ? 1 : 0,
             p2_capturer_state_name(p2_transport.capturer),
             dispatch_delete_result,
             wake_id, dispatch_id, job_id, trace_id);
    log_p2_transport(stage);
    logMemoryAndStacks(stage);
    leaving_room = false;
    return true;
}

#ifdef CONFIG_LK_POC_SIMULATED_WAKE
static void log_sim_wake_metrics(const char *stage)
{
    wifi_ap_record_t ap_record;
    int16_t rssi = 0;
    if (esp_wifi_sta_get_ap_info(&ap_record) == ESP_OK) {
        rssi = ap_record.rssi;
    }
    ESP_LOGI(TAG,
             "[P2][SIM_METRIC] %s room_connected_ms=%u room_stable_ms=%u "
             "sim_wake_ms=%u grant_ms=%u ready_ms=%u live_ms=%u "
             "wifi_rssi=%d wifi_reconnect_count=%u",
             stage,
             (unsigned)room_connected_ms,
             room_connected_ms != 0 ? (unsigned)(monotonic_ms() - room_connected_ms) : 0,
             (unsigned)simulated_wake_ms,
             (unsigned)session_grant_ms,
             (unsigned)agent_ready_ms,
             (unsigned)live_transition_ms,
             (int)rssi,
             (unsigned)wifi_reconnect_count);
    logMemoryAndStacks("sim_metric_5s");
}
#endif

void join_room(void)
{
    if (room_handle != NULL) {
        ESP_LOGE(TAG, "Room already created");
        return;
    }

    uint32_t now_sec = (uint32_t)time(NULL);
    bool media_ready = false;
    bool media_from_fresh_source = false;
    if (p2_media_config_cache_load(&media_config)) {
        p2_media_config_status_t cached = p2_media_config_validate(&media_config, P2_DEVICE_ID, now_sec);
        bool token_matches = p2_media_config_token_matches(&media_config);
        ESP_LOGI(TAG, "[P2] media config source=cache status=%s room=%s identity=%s",
                 p2_media_config_status_name(cached), media_config.room, media_config.identity);
        if (!token_matches) {
            ESP_LOGW(TAG, "[P2] media config cache JWT mismatch; clearing cache");
            p2_media_config_cache_clear();
            cached = P2_MEDIA_CONFIG_INVALID;
        }
        media_ready = token_matches &&
                      (cached == P2_MEDIA_CONFIG_OK || cached == P2_MEDIA_CONFIG_REFRESH_DUE);
    }
    if (!media_ready && p2_handshake_fetch_media(&media_config)) {
        ESP_LOGI(TAG, "[P2] media config source=handshake room=%s identity=%s",
                 media_config.room, media_config.identity);
        if (!p2_media_config_cache_save(&media_config)) {
            ESP_LOGW(TAG, "[P2] media config cache save failed room=%s identity=%s",
                     media_config.room, media_config.identity);
        }
        media_from_fresh_source = true;
        media_ready = true;
    }
    if (!media_ready && p2_media_config_use_static(&media_config)) {
        ESP_LOGW(TAG, "[P2] media config source=static-poc-bypass room=%s identity=%s",
                 media_config.room, media_config.identity);
        media_from_fresh_source = true;
        media_ready = true;
    }
    if (!media_ready) {
        ESP_LOGE(TAG, "[P2] media config unavailable");
        p2_transport_fallback(&p2_transport, P2_TRANSPORT_REASON_TOKEN_FAILED);
        log_p2_transport("token_failed");
        return;
    }
    strlcpy(current_room, media_config.room, sizeof(current_room));
    reconnect_pending = false;
    force_token_renewal = false;
    reconnect_attempts = 0;
    reconnect_due_ms = 0;
    token_renewal_attempts = 0;
    token_renewal_retry_ms = 0;
    token_last_renewed_ms = 0;
    if (media_from_fresh_source) {
        set_token_deadline_from_expires_in(media_config.expires_in);
    } else {
        update_token_deadline();
    }
    uint32_t remaining = token_remaining_sec(monotonic_ms64());
    ESP_LOGI(TAG,
             "[P2][TOKEN] boot source=%s request_id=%s trace_id=%s room=%s identity=%s "
             "token_remaining_s=%u reconnect_count=%u",
             p2_handshake_mode_name(media_config.mode), media_config.last_request_id,
             media_config.trace_id, current_room, media_config.identity,
             (unsigned)remaining, (unsigned)reconnect_attempts);

#ifdef CONFIG_LK_P2_USE_DIRECT_LIVEKIT
    p2_transport_state_init(&p2_transport, P2_TRANSPORT_DIRECT_LIVEKIT, "trace-boot");
#else
    p2_transport_state_init(&p2_transport, P2_TRANSPORT_GATEWAY, "trace-boot");
#endif
    p2_transport_mark_room_connecting(&p2_transport);
    p2_session_grant_clear(&session_grant);
    log_p2_transport("configured");

    livekit_room_options_t room_options = {
        .publish = {
            .kind = LIVEKIT_MEDIA_TYPE_AUDIO,
            .audio_encode = {
                .codec = LIVEKIT_AUDIO_CODEC_OPUS,
                .sample_rate = 16000,
                .channel_count = 1
            },
            .capturer = media_get_capturer()
        },
        .subscribe = {
            .kind = LIVEKIT_MEDIA_TYPE_AUDIO,
            .renderer = media_get_renderer()
        },
        .on_state_changed = on_state_changed,
        .on_participant_info = on_participant_info
    };
    if (livekit_room_create(&room_handle, &room_options) != LIVEKIT_ERR_NONE) {
        ESP_LOGE(TAG, "Failed to create room");
        p2_transport_fallback(&p2_transport, P2_TRANSPORT_REASON_CONNECT_FAILED);
        log_p2_transport("create_failed");
        return;
    }
    livekit_room_rpc_register(room_handle, "agent_ready", on_agent_ready);
    livekit_room_rpc_register(room_handle, "session_grant", on_session_grant);
    ESP_LOGI(TAG, "[P2] ready allowed caller=%s", allowed_ready_caller);

    livekit_err_t connect_res;
#ifdef CONFIG_LK_EXAMPLE_USE_SANDBOX
    livekit_sandbox_res_t res = {};
    livekit_sandbox_options_t gen_options = {
        .sandbox_id = CONFIG_LK_EXAMPLE_SANDBOX_ID,
        .room_name = CONFIG_LK_EXAMPLE_ROOM_NAME,
        .participant_name = CONFIG_LK_EXAMPLE_PARTICIPANT_NAME
    };
    if (!livekit_sandbox_generate(&gen_options, &res)) {
        ESP_LOGE(TAG, "Failed to generate sandbox token");
        p2_transport_fallback(&p2_transport, P2_TRANSPORT_REASON_TOKEN_FAILED);
        log_p2_transport("token_failed");
        return;
    }
    connect_res = livekit_room_connect(room_handle, res.server_url, res.token);
    livekit_sandbox_res_free(&res);
#else
    connect_res = livekit_room_connect(room_handle, media_config.endpoint, media_config.token);
#endif

#ifdef CONFIG_LK_P2_USE_MQTT_CONTROL
    if (media_config.mode == P2_HANDSHAKE_MODE_DIRECT) {
        esp_err_t mqtt_err = p2_mqtt_start(&media_config.mqtt, P2_DEVICE_ID, p2_mqtt_ca,
                                           on_mqtt_session_grant, on_mqtt_session_ready,
                                           on_mqtt_session_end, NULL);
        if (mqtt_err == ESP_OK) {
            ESP_LOGI(TAG, "[P2][MQTT] control plane start queued");
        } else {
            ESP_LOGE(TAG, "[P2][MQTT] control plane start failed err=%s",
                     esp_err_to_name(mqtt_err));
        }
    }
#endif

    if (connect_res != LIVEKIT_ERR_NONE) {
        ESP_LOGE(TAG, "Failed to connect to room");
        p2_transport_fallback(&p2_transport, P2_TRANSPORT_REASON_CONNECT_FAILED);
        log_p2_transport("connect_failed");
    }
}

void leave_room(void)
{
    if (room_handle == NULL) {
        ESP_LOGE(TAG, "Room not created");
        return;
    }
    end_current_session(P2_SESSION_END_USER_HANGUP, true);
}
