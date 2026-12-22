#include "p2_direct_dispatch.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "p2_direct_dispatch_metrics.h"
#include "p2_dispatch_credential.h"

#if defined(CONFIG_LK_P2_DIRECT_DISPATCH)
#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#endif

#ifndef CONFIG_LK_P2_DIRECT_DISPATCH
#define CONFIG_LK_P2_DIRECT_DISPATCH 0
#endif

#if defined(CONFIG_LK_P2_DISPATCH_CREDENTIAL_TOKEN)
#define P2_DISPATCH_CREDENTIAL_TOKEN CONFIG_LK_P2_DISPATCH_CREDENTIAL_TOKEN
#else
#define P2_DISPATCH_CREDENTIAL_TOKEN ""
#endif

#ifndef CONFIG_LK_P2_DISPATCH_ALLOWED_ROOM
#define CONFIG_LK_P2_DISPATCH_ALLOWED_ROOM "room-a"
#endif

#ifndef CONFIG_LK_P2_DISPATCH_ALLOWED_AGENT
#define CONFIG_LK_P2_DISPATCH_ALLOWED_AGENT "frontdesk"
#endif

#define P2_DIRECT_DISPATCH_PATH "/twirp/livekit.AgentDispatchService/CreateDispatch"
#define P2_DIRECT_DISPATCH_DELETE_PATH "/twirp/livekit.AgentDispatchService/DeleteDispatch"
#define P2_DIRECT_DISPATCH_RESPONSE_MAX 8192U

#ifndef CONFIG_LK_P2_DIRECT_DISPATCH_TIMEOUT_MS
#define CONFIG_LK_P2_DIRECT_DISPATCH_TIMEOUT_MS 8000U
#endif

#ifndef CONFIG_LK_P2_DIRECT_DISPATCH_MAX_ATTEMPTS
#define CONFIG_LK_P2_DIRECT_DISPATCH_MAX_ATTEMPTS 2U
#endif

static const char *TAG = "p2_direct_dispatch";

#if defined(CONFIG_LK_P2_DIRECT_DISPATCH)
typedef struct {
    char *buffer;
    size_t capacity;
    size_t used;
    bool overflow;
} dispatch_response_t;
#endif

#if defined(CONFIG_LK_P2_DIRECT_DISPATCH)
static esp_err_t dispatch_http_event_handler(esp_http_client_event_t *event)
{
    if (event == NULL || event->event_id != HTTP_EVENT_ON_DATA ||
        event->data == NULL || event->data_len <= 0) {
        return ESP_OK;
    }
    dispatch_response_t *response = (dispatch_response_t *)event->user_data;
    if (response == NULL || response->buffer == NULL) {
        return ESP_OK;
    }
    size_t length = (size_t)event->data_len;
    if (response->used + length >= response->capacity) {
        response->overflow = true;
        return ESP_OK;
    }
    memcpy(response->buffer + response->used, event->data, length);
    response->used += length;
    response->buffer[response->used] = '\0';
    return ESP_OK;
}

static bool copy_response_string(const cJSON *object, const char *key,
                                 char *out, size_t out_size)
{
    const cJSON *value = cJSON_GetObjectItemCaseSensitive(object, key);
    if (!cJSON_IsString(value) || value->valuestring == NULL ||
        value->valuestring[0] == '\0') {
        return false;
    }
    strlcpy(out, value->valuestring, out_size);
    return true;
}

static bool parse_dispatch_response(const char *body, size_t length,
                                    p2_direct_dispatch_response_t *response)
{
    cJSON *root = cJSON_ParseWithLength(body, length);
    if (root == NULL) {
        return false;
    }
    bool ok = copy_response_string(root, "id", response->dispatch_id,
                                   sizeof(response->dispatch_id));
    copy_response_string(root, "job_id", response->job_id, sizeof(response->job_id));
    copy_response_string(root, "agent_identity", response->agent_identity,
                         sizeof(response->agent_identity));
    cJSON_Delete(root);
    return ok;
}

static bool dispatch_delete_request(const char *endpoint,
                                    const char *room,
                                    const char *dispatch_id,
                                    const char *trace_id)
{
    if (endpoint == NULL || endpoint[0] == '\0' || room == NULL || room[0] == '\0' ||
        dispatch_id == NULL || dispatch_id[0] == '\0') {
        return false;
    }
    cJSON *request = cJSON_CreateObject();
    if (request == NULL) {
        return false;
    }
    cJSON_AddStringToObject(request, "dispatch_id", dispatch_id);
    cJSON_AddStringToObject(request, "room", room);
    char *post_field = cJSON_PrintUnformatted(request);
    cJSON_Delete(request);
    if (post_field == NULL) {
        return false;
    }

    char url[512];
    snprintf(url, sizeof(url), "%s%s", endpoint, P2_DIRECT_DISPATCH_DELETE_PATH);
    char authorization[1024];
    snprintf(authorization, sizeof(authorization), "Bearer %s", P2_DISPATCH_CREDENTIAL_TOKEN);
    esp_http_client_config_t config = {
        .url = url,
        .method = HTTP_METHOD_POST,
        .timeout_ms = CONFIG_LK_P2_DIRECT_DISPATCH_TIMEOUT_MS,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL) {
        free(post_field);
        return false;
    }
    esp_http_client_set_header(client, "authorization", authorization);
    esp_http_client_set_header(client, "content-type", "application/json");
    esp_http_client_set_header(client, "accept", "application/json");
    esp_http_client_set_post_field(client, post_field, (int)strlen(post_field));

    esp_err_t err = esp_http_client_perform(client);
    int status = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);
    free(post_field);
    (void)trace_id;
    return err == ESP_OK && status >= 200 && status < 300;
}
#endif

const char *p2_direct_dispatch_result_name(p2_direct_dispatch_result_t result)
{
    switch (result) {
    case P2_DIRECT_DISPATCH_RESULT_SUCCESS:
        return "SUCCESS";
    case P2_DIRECT_DISPATCH_RESULT_REJECTED:
        return "REJECTED";
    case P2_DIRECT_DISPATCH_RESULT_TIMEOUT:
        return "TIMEOUT";
    case P2_DIRECT_DISPATCH_RESULT_FAILED:
    default:
        return "FAILED";
    }
}

#if defined(CONFIG_LK_P2_DIRECT_DISPATCH)
bool p2_direct_dispatch_create(const char *endpoint,
                               const char *room,
                               const char *device_id,
                               const char *identity,
                               const char *agent,
                               const char *wake_id,
                               const char *trace_id,
                               p2_direct_dispatch_response_t *response)
{
    uint32_t started_ms = monotonic_ms();
    if (response != NULL) {
        memset(response, 0, sizeof(*response));
        response->result = P2_DIRECT_DISPATCH_RESULT_FAILED;
    }
    if (!CONFIG_LK_P2_DIRECT_DISPATCH || endpoint == NULL || endpoint[0] == '\0' ||
        room == NULL || room[0] == '\0' || identity == NULL || identity[0] == '\0' ||
        device_id == NULL || device_id[0] == '\0' ||
        wake_id == NULL || wake_id[0] == '\0' || trace_id == NULL || trace_id[0] == '\0' ||
        response == NULL) {
        return false;
    }
    if (!p2_dispatch_credential_is_configured() ||
        !p2_dispatch_credential_allows(P2_DISPATCH_CREDENTIAL_KIND_RESTRICTED,
                                       room, agent)) {
        response->result = P2_DIRECT_DISPATCH_RESULT_REJECTED;
        ESP_LOGE(TAG, "restricted dispatch credential rejected room=%s agent=%s",
                 room, agent == NULL ? "" : agent);
        return false;
    }

    uint32_t max_attempts = CONFIG_LK_P2_DIRECT_DISPATCH_MAX_ATTEMPTS;
    if (max_attempts == 0) {
        max_attempts = 1;
    }
    const char *failure_reason = "CREATE_DISPATCH_FAILED";

    for (uint32_t attempt = 1; attempt <= max_attempts; ++attempt) {
        char *body = heap_caps_malloc(P2_DIRECT_DISPATCH_RESPONSE_MAX + 1, MALLOC_CAP_SPIRAM);
        if (body == NULL) {
            body = malloc(P2_DIRECT_DISPATCH_RESPONSE_MAX + 1);
        }
        if (body == NULL) {
            response->result = P2_DIRECT_DISPATCH_RESULT_FAILED;
            response->retry_count = attempt > 0 ? attempt - 1 : 0;
            failure_reason = "RESPONSE_ALLOC_FAILED";
            break;
        }
        body[0] = '\0';
        dispatch_response_t response_ctx = {
            .buffer = body,
            .capacity = P2_DIRECT_DISPATCH_RESPONSE_MAX + 1,
            .used = 0,
            .overflow = false,
        };

        cJSON *request = cJSON_CreateObject();
        if (request == NULL) {
            free(body);
            response->retry_count = attempt > 0 ? attempt - 1 : 0;
            failure_reason = "REQUEST_ALLOC_FAILED";
            continue;
        }
        cJSON_AddStringToObject(request, "room", room);
        cJSON_AddStringToObject(request, "agent_name", agent);
        cJSON *metadata = cJSON_CreateObject();
        if (metadata != NULL) {
            cJSON_AddStringToObject(metadata, "wake_id", wake_id);
            cJSON_AddStringToObject(metadata, "trace_id", trace_id);
            cJSON_AddStringToObject(metadata, "device_id", device_id);
            cJSON_AddItemToObject(request, "metadata", metadata);
        }
        char *post_field = cJSON_PrintUnformatted(request);
        cJSON_Delete(request);
        if (post_field == NULL) {
            free(body);
            response->retry_count = attempt > 0 ? attempt - 1 : 0;
            failure_reason = "REQUEST_SERIALIZE_FAILED";
            continue;
        }

        char url[512];
        snprintf(url, sizeof(url), "%s%s", endpoint, P2_DIRECT_DISPATCH_PATH);
        char authorization[1024];
        snprintf(authorization, sizeof(authorization), "Bearer %s", P2_DISPATCH_CREDENTIAL_TOKEN);
        esp_http_client_config_t config = {
            .url = url,
            .method = HTTP_METHOD_POST,
            .timeout_ms = CONFIG_LK_P2_DIRECT_DISPATCH_TIMEOUT_MS,
            .crt_bundle_attach = esp_crt_bundle_attach,
            .event_handler = dispatch_http_event_handler,
            .user_data = &response_ctx,
        };
        esp_http_client_handle_t client = esp_http_client_init(&config);
        if (client == NULL) {
            free(post_field);
            free(body);
            response->retry_count = attempt > 0 ? attempt - 1 : 0;
            failure_reason = "HTTP_CLIENT_INIT_FAILED";
            continue;
        }
        esp_http_client_set_header(client, "authorization", authorization);
        esp_http_client_set_header(client, "content-type", "application/json");
        esp_http_client_set_header(client, "accept", "application/json");
        esp_http_client_set_post_field(client, post_field, (int)strlen(post_field));

        esp_err_t err = esp_http_client_perform(client);
        int status = esp_http_client_get_status_code(client);
        esp_http_client_cleanup(client);
        free(post_field);

        bool transient = false;
        if (err == ESP_ERR_HTTP_CONNECTING || err == ESP_ERR_HTTP_FETCH_HEADER) {
            response->result = P2_DIRECT_DISPATCH_RESULT_TIMEOUT;
            failure_reason = "CREATE_DISPATCH_TIMEOUT";
            transient = true;
        } else if (err == ESP_ERR_HTTP_CONNECT && status == 0) {
            response->result = P2_DIRECT_DISPATCH_RESULT_TIMEOUT;
            failure_reason = "CREATE_DISPATCH_TIMEOUT";
            transient = true;
        } else if (err == ESP_ERR_HTTP_INVALID_TRANSPORT) {
            response->result = P2_DIRECT_DISPATCH_RESULT_FAILED;
            failure_reason = "CREATE_DISPATCH_INVALID_TRANSPORT";
            transient = false;
        } else if (err != ESP_OK || status < 200 || status >= 300 || response_ctx.overflow) {
            response->result = P2_DIRECT_DISPATCH_RESULT_FAILED;
            failure_reason = "CREATE_DISPATCH_FAILED";
            transient = true;
        } else if (!parse_dispatch_response(body, response_ctx.used, response)) {
            response->result = P2_DIRECT_DISPATCH_RESULT_FAILED;
            failure_reason = "CREATE_DISPATCH_PARSE_FAILED";
            transient = true;
        } else {
            response->result = P2_DIRECT_DISPATCH_RESULT_SUCCESS;
            failure_reason = "";
        }
        free(body);
        response->retry_count = attempt > 0 ? attempt - 1 : 0;
        if (response->result == P2_DIRECT_DISPATCH_RESULT_SUCCESS || !transient) {
            break;
        }
        if (attempt < max_attempts) {
            ESP_LOGW(TAG,
                     "CreateDispatch transient failure reason=%s attempt=%u/%u wake_id=%s trace_id=%s",
                     failure_reason, (unsigned)attempt, (unsigned)max_attempts,
                     wake_id, trace_id);
        }
    }

    response->elapsed_ms = (unsigned long)(monotonic_ms() - started_ms);
    p2_dispatch_credential_log_summary("create", response->dispatch_id, trace_id,
                                       p2_direct_dispatch_result_name(response->result),
                                       response->elapsed_ms);
    p2_direct_dispatch_log_stage(P2_DIRECT_DISPATCH_STAGE_WAKE_TO_CREATE_DISPATCH,
                                 trace_id, wake_id, device_id, room, identity,
                                 response->dispatch_id, response->job_id,
                                 response->agent_identity,
                                 p2_direct_dispatch_result_name(response->result),
                                 failure_reason,
                                 response->elapsed_ms);
    if (response->result != P2_DIRECT_DISPATCH_RESULT_SUCCESS) {
        p2_direct_dispatch_log_failure("WAKE_TO_CREATE_DISPATCH", trace_id, wake_id,
                                       device_id, room, identity, response->dispatch_id,
                                       failure_reason,
                                       response->retry_count,
                                       CONFIG_LK_P2_DIRECT_DISPATCH_TIMEOUT_MS,
                                       response->elapsed_ms);
    }
    return response->result == P2_DIRECT_DISPATCH_RESULT_SUCCESS;
}

bool p2_direct_dispatch_delete(const char *endpoint,
                               const char *room,
                               const char *dispatch_id,
                               const char *wake_id,
                               const char *trace_id,
                               p2_direct_dispatch_response_t *response)
{
    uint32_t started_ms = monotonic_ms();
    if (response != NULL) {
        memset(response, 0, sizeof(*response));
        response->result = P2_DIRECT_DISPATCH_RESULT_FAILED;
    }
    if (room == NULL || !p2_dispatch_credential_allows(
                            P2_DISPATCH_CREDENTIAL_KIND_RESTRICTED, room,
                            CONFIG_LK_P2_DISPATCH_ALLOWED_AGENT)) {
        if (response != NULL) {
            response->result = P2_DIRECT_DISPATCH_RESULT_REJECTED;
        }
        return false;
    }
    bool ok = dispatch_delete_request(endpoint, room, dispatch_id, trace_id);
    if (response != NULL) {
        response->result = ok ? P2_DIRECT_DISPATCH_RESULT_SUCCESS
                              : P2_DIRECT_DISPATCH_RESULT_FAILED;
        response->elapsed_ms = (unsigned long)(monotonic_ms() - started_ms);
        strlcpy(response->dispatch_id, dispatch_id == NULL ? "" : dispatch_id,
                sizeof(response->dispatch_id));
    }
    p2_dispatch_credential_log_summary("delete", dispatch_id, trace_id,
                                       ok ? "SUCCESS" : "DELETE_DISPATCH_FAILED",
                                       response == NULL ? 0 : response->elapsed_ms);
    (void)wake_id;
    return ok;
}
#else
bool p2_direct_dispatch_create(const char *endpoint,
                               const char *room,
                               const char *device_id,
                               const char *identity,
                               const char *agent,
                               const char *wake_id,
                               const char *trace_id,
                               p2_direct_dispatch_response_t *response)
{
    (void)endpoint;
    (void)room;
    (void)device_id;
    (void)identity;
    (void)agent;
    (void)wake_id;
    (void)trace_id;
    if (response != NULL) {
        memset(response, 0, sizeof(*response));
        response->result = P2_DIRECT_DISPATCH_RESULT_REJECTED;
    }
    return false;
}

bool p2_direct_dispatch_delete(const char *endpoint,
                               const char *room,
                               const char *dispatch_id,
                               const char *wake_id,
                               const char *trace_id,
                               p2_direct_dispatch_response_t *response)
{
    (void)endpoint;
    (void)room;
    (void)dispatch_id;
    (void)wake_id;
    (void)trace_id;
    if (response != NULL) {
        memset(response, 0, sizeof(*response));
        response->result = P2_DIRECT_DISPATCH_RESULT_REJECTED;
    }
    return false;
}
#endif
