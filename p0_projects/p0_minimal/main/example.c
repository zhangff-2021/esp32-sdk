#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_heap_caps.h"
#include "cJSON.h"
#include "livekit.h"
#include "livekit_sandbox.h"
#include "media.h"
#include "board.h"
#include "example.h"
#include "p1_ready.h"
#include "p2_transport.h"

#if __has_include("token_local.h")
#include "token_local.h"
#endif

static const char *TAG = "livekit_example";

static livekit_room_handle_t room_handle;
static char current_session_id[64] = "S-1";
static char current_wake_id[64] = "W-1";
static char current_room[128] = "room-a";
static uint32_t current_wake_ms;
static uint32_t current_wake_ts_ms;
static bool accepted_ready;
static bool leaving_room;
static p1_ready_signal_t accepted_signal;
static char accepted_ready_session_id[64];
static char accepted_ready_wake_id[64];
static char accepted_room[128];
static char allowed_ready_caller[128] = "agent-frontdesk";
static char trace_id[128] = "trace-unknown";
static p2_transport_state_t p2_transport;

static void log_p2_transport(const char *stage);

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

static void on_state_changed(livekit_connection_state_t state, void *ctx)
{
    ESP_LOGI(TAG, "Room state changed: %s", livekit_connection_state_str(state));
    if (state == LIVEKIT_CONNECTION_STATE_CONNECTED) {
        log_memory_info("connected");
    }

    livekit_failure_reason_t reason = livekit_room_get_failure_reason(room_handle);
    if (reason != LIVEKIT_FAILURE_REASON_NONE) {
        ESP_LOGE(TAG, "Failure reason: %s", livekit_failure_reason_str(reason));
    }
    if (state == LIVEKIT_CONNECTION_STATE_DISCONNECTED) {
        accepted_ready = false;
        p1_media_set_silent();
        if (!leaving_room && reason != LIVEKIT_FAILURE_REASON_NONE &&
            p2_transport.active == P2_TRANSPORT_DIRECT_LIVEKIT) {
            p2_transport_fallback(&p2_transport, P2_TRANSPORT_REASON_CONNECT_FAILED);
            log_p2_transport("disconnect_failed");
        }
    }
}

static void log_p2_transport(const char *stage)
{
    ESP_LOGI(TAG,
             "[P2] transport %s active=%s configured=%s fallback_reason=%s room_kept=%d capturer=%s session_id=%s wake_id=%s room=%s trace_id=%s",
             stage,
             p2_transport_name(p2_transport.active),
             p2_transport_name(p2_transport.configured),
             p2_transport_fallback_reason_name(p2_transport.fallback_reason),
             p2_transport.room_kept ? 1 : 0,
             p2_capturer_state_name(p2_transport.capturer),
             current_session_id,
             current_wake_id,
             current_room,
             trace_id);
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

static void on_agent_ready(const livekit_rpc_invocation_t *invocation, void *ctx)
{
    if (invocation->payload == NULL) {
        livekit_rpc_return_error("Missing payload");
        return;
    }
    cJSON *root = cJSON_Parse(invocation->payload);
    if (root == NULL) {
        livekit_rpc_return_error("Invalid JSON");
        return;
    }

    p1_ready_signal_t signal = {
        .session_id = current_session_id,
        .wake_id = current_wake_id,
        .room = current_room,
        .received_at_ms = (uint32_t)(esp_log_timestamp())
    };
    char session_id[sizeof(current_session_id)];
    char wake_id[sizeof(current_wake_id)];
    char room[sizeof(current_room)];
    char dispatch_id[128];
    char job_id[128];
    char agent_identity[128];
    char model_ready_at[64];
    char request_trace_id[sizeof(trace_id)];
    bool parsed = copy_json_string(root, "session_id", session_id, sizeof(session_id)) &&
                  copy_json_string(root, "wake_id", wake_id, sizeof(wake_id)) &&
                  copy_json_string(root, "room", room, sizeof(room)) &&
                  copy_json_string(root, "dispatch_id", dispatch_id, sizeof(dispatch_id)) &&
                  copy_json_string(root, "job_id", job_id, sizeof(job_id)) &&
                  copy_json_string(root, "agent_identity", agent_identity, sizeof(agent_identity)) &&
                  copy_json_string(root, "model_ready_at", model_ready_at, sizeof(model_ready_at)) &&
                  copy_json_string(root, "trace_id", request_trace_id, sizeof(request_trace_id));
    cJSON_Delete(root);
    if (!parsed) {
        livekit_rpc_return_error("Invalid ready payload");
        return;
    }
    signal.session_id = session_id;
    signal.wake_id = wake_id;
    signal.room = room;

    p1_session_t session = {
        .session_id = current_session_id,
        .wake_id = current_wake_id,
        .room = current_room,
        .wake_ms = current_wake_ts_ms
    };
    uint32_t now_ms = (uint32_t)esp_log_timestamp();
    bool valid = p1_ready_accept(&signal, &session, now_ms);
    bool duplicate = accepted_ready && p1_ready_is_duplicate(&signal, &accepted_signal);
    bool stale = !valid && signal.received_at_ms > session.wake_ms + p1_ready_window_ms;
    bool authorized = invocation->caller_identity != NULL &&
                      strcmp(invocation->caller_identity, allowed_ready_caller) == 0;
    p1_ready_reason_t reason = P1_READY_REASON_OK;
    if (!authorized) {
        reason = P1_READY_REASON_UNAUTHORIZED;
    } else if (stale) {
        reason = P1_READY_REASON_STALE_READY;
    } else if (!valid) {
        reason = P1_READY_REASON_OLD_SESSION_READY;
    } else if (duplicate) {
        reason = P1_READY_REASON_DUPLICATE_READY;
    }
    p1_ready_ack_t ack = p1_ready_build_ack(reason, "SILENT", now_ms, request_trace_id);
    char ack_payload[256];
    snprintf(ack_payload, sizeof(ack_payload),
             "{\"ok\":%s,\"reason\":\"%s\",\"state\":\"%s\",\"received_at_ms\":%u,\"trace_id\":\"%s\"}",
             ack.ok ? "true" : "false",
             p1_ready_reason_name(ack.reason),
             ack.ok ? "LIVE" : "SILENT",
             (unsigned)ack.received_at_ms,
             request_trace_id);
    int64_t delta_ms = (int64_t)signal.received_at_ms - (int64_t)current_wake_ts_ms;
    ESP_LOGI(TAG,
             "[P1] ready source=%s session_id=%s wake_id=%s room=%s trace_id=%s wake_ts=%u agent_ready_ts=%u delta_ms=%lld valid=%d duplicate=%d stale=%d reason=%s",
             invocation->caller_identity != NULL ? invocation->caller_identity : "unknown",
             session_id, wake_id, room, request_trace_id, current_wake_ts_ms,
             signal.received_at_ms, (long long)delta_ms, valid, duplicate,
             stale, p1_ready_reason_name(reason));

    if (!ack.ok) {
        livekit_rpc_return_error((char *)p1_ready_reason_name(reason));
        return;
    }

    strlcpy(accepted_ready_session_id, session_id, sizeof(accepted_ready_session_id));
    strlcpy(accepted_ready_wake_id, wake_id, sizeof(accepted_ready_wake_id));
    strlcpy(accepted_room, room, sizeof(accepted_room));
    accepted_signal.session_id = accepted_ready_session_id;
    accepted_signal.wake_id = accepted_ready_wake_id;
    accepted_signal.room = accepted_room;
    accepted_signal.received_at_ms = signal.received_at_ms;
    accepted_ready = true;
    if (p2_transport.active == P2_TRANSPORT_DIRECT_LIVEKIT &&
        !p2_transport_apply_ready(&p2_transport, session_id, wake_id, room)) {
        livekit_rpc_return_error("READY_NOT_ACCEPTED");
        return;
    }
    strlcpy(trace_id, request_trace_id, sizeof(trace_id));
    p1_media_set_live();
    log_p2_transport("ready");
    livekit_rpc_return_ok(ack_payload);
}

void handle_ready_timeout(void)
{
    if (p2_transport_apply_ready_timeout(&p2_transport)) {
        log_p2_transport("ready_timeout");
    }
}

void handle_wake_detected(int wake_word_index, int wakenet_model_index)
{
    ESP_LOGI(TAG, "[P2] wake detected word=%d model=%d (MQTT dispatch not yet wired)",
             wake_word_index, wakenet_model_index);
}

void join_room(void)
{
    if (room_handle != NULL) {
        ESP_LOGE(TAG, "Room already created");
        return;
    }

    current_wake_ts_ms = (uint32_t)esp_log_timestamp();

#ifdef CONFIG_LK_P2_USE_DIRECT_LIVEKIT
    p2_transport_state_init(&p2_transport, P2_TRANSPORT_DIRECT_LIVEKIT, 0);
#else
    p2_transport_state_init(&p2_transport, P2_TRANSPORT_GATEWAY, 0);
#endif
    p2_transport_session_init(&p2_transport, current_session_id, current_wake_id, current_room);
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
        .on_state_changed = on_state_changed
    };
    if (livekit_room_create(&room_handle, &room_options) != LIVEKIT_ERR_NONE) {
        ESP_LOGE(TAG, "Failed to create room");
        p2_transport_fallback(&p2_transport, P2_TRANSPORT_REASON_CONNECT_FAILED);
        log_p2_transport("create_failed");
        return;
    }
    livekit_room_rpc_register(room_handle, "agent_ready", on_agent_ready);
    ESP_LOGI(TAG, "[P1] ready allowed callers=%s", allowed_ready_caller);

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
#ifdef LOCAL_LK_TOKEN
    connect_res = livekit_room_connect(room_handle, LOCAL_LK_SERVER_URL, LOCAL_LK_TOKEN);
#else
    connect_res = livekit_room_connect(
        room_handle,
        CONFIG_LK_EXAMPLE_SERVER_URL,
        CONFIG_LK_EXAMPLE_TOKEN);
#endif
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
    leaving_room = true;
    p1_media_set_silent();
    accepted_ready = false;
    trace_id[0] = '\0';
    p2_transport_apply_hangup(&p2_transport);
    log_p2_transport("hangup");
    if (livekit_room_close(room_handle) != LIVEKIT_ERR_NONE) {
        ESP_LOGE(TAG, "Failed to leave room");
    }
    if (livekit_room_destroy(room_handle) != LIVEKIT_ERR_NONE) {
        ESP_LOGE(TAG, "Failed to destroy room");
        return;
    }
    room_handle = NULL;
    leaving_room = false;
}
