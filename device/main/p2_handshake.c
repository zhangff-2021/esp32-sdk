#include "p2_handshake.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_crt_bundle.h"
#include "cJSON.h"
#include "p2_media_config.h"

#if __has_include("p2_device_local_config.h")
#include "p2_device_local_config.h"
#endif

static const char *TAG = "p2_handshake";

#ifndef P2_HANDSHAKE_URL
#define P2_HANDSHAKE_URL "https://119.29.215.114/api/device/v1/handshake"
#endif

#ifndef P2_DEVICE_ID
#define P2_DEVICE_ID ""
#endif

#ifndef P2_DEVICE_MODEL
#define P2_DEVICE_MODEL "esp32s3"
#endif

#ifndef P2_DEVICE_PSK
#define P2_DEVICE_PSK ""
#endif

#define P2_HANDSHAKE_RESPONSE_MAX 8192u

typedef struct {
    char *buffer;
    size_t capacity;
    size_t used;
    bool overflow;
} handshake_response_t;

static esp_err_t handshake_http_event_handler(esp_http_client_event_t *event)
{
    if (event == NULL || event->event_id != HTTP_EVENT_ON_DATA ||
        event->data == NULL || event->data_len <= 0) {
        return ESP_OK;
    }
    handshake_response_t *response = (handshake_response_t *)event->user_data;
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

bool p2_handshake_fetch_media(p2_media_config_t *output)
{
    return p2_handshake_fetch_media_with_request(output, "", "");
}

bool p2_handshake_fetch_media_with_request(p2_media_config_t *output,
                                           const char *request_id,
                                           const char *trace_id)
{
    if (output == NULL || P2_DEVICE_ID[0] == '\0' || P2_DEVICE_PSK[0] == '\0') {
        return false;
    }
    char *response = heap_caps_malloc(P2_HANDSHAKE_RESPONSE_MAX + 1, MALLOC_CAP_SPIRAM);
    if (response == NULL) {
        response = malloc(P2_HANDSHAKE_RESPONSE_MAX + 1);
    }
    if (response == NULL) {
        return false;
    }
    response[0] = '\0';
    handshake_response_t response_ctx = {
        .buffer = response,
        .capacity = P2_HANDSHAKE_RESPONSE_MAX + 1,
        .used = 0,
        .overflow = false,
    };
    char authorization[600];
    snprintf(authorization, sizeof(authorization), "Bearer %s", P2_DEVICE_PSK);
    esp_http_client_config_t config = {
        .url = P2_HANDSHAKE_URL,
        .method = HTTP_METHOD_POST,
        .timeout_ms = 15000,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .event_handler = handshake_http_event_handler,
        .user_data = &response_ctx,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL) {
        free(response);
        return false;
    }
    esp_http_client_set_header(client, "device-id", P2_DEVICE_ID);
    esp_http_client_set_header(client, "device-model", P2_DEVICE_MODEL);
    esp_http_client_set_header(client, "device-version", "p2-direct");
    esp_http_client_set_header(client, "authorization", authorization);
    esp_http_client_set_header(client, "content-type", "application/json");
    esp_http_client_set_header(client, "accept", "application/json");
    cJSON *request = cJSON_CreateObject();
    if (request == NULL) {
        esp_http_client_cleanup(client);
        free(response);
        return false;
    }
    if (request_id != NULL && request_id[0] != '\0') {
        cJSON_AddStringToObject(request, "request_id", request_id);
    }
    if (trace_id != NULL && trace_id[0] != '\0') {
        cJSON_AddStringToObject(request, "trace_id", trace_id);
    }
    char *post_field = cJSON_PrintUnformatted(request);
    cJSON_Delete(request);
    if (post_field == NULL) {
        esp_http_client_cleanup(client);
        free(response);
        return false;
    }
    esp_http_client_set_post_field(client, post_field, (int)strlen(post_field));
    esp_err_t err = esp_http_client_perform(client);
    int status = esp_http_client_get_status_code(client);
    free(post_field);
    if (err != ESP_OK || status != 200) {
        ESP_LOGE(TAG, "handshake failed err=%s status=%d", esp_err_to_name(err), status);
        esp_http_client_cleanup(client);
        free(response);
        return false;
    }
    if (response_ctx.overflow) {
        ESP_LOGE(TAG, "handshake response too large");
        esp_http_client_cleanup(client);
        free(response);
        return false;
    }
    bool ok = false;
    p2_handshake_shape_t shape = p2_handshake_detect_shape(response, response_ctx.used);
    if (shape == P2_HANDSHAKE_SHAPE_DIRECT) {
        ok = p2_media_config_parse(response, response_ctx.used, P2_DEVICE_ID, output);
    } else if (shape == P2_HANDSHAKE_SHAPE_GATEWAY) {
        ok = p2_media_config_parse_gateway(response, response_ctx.used, P2_DEVICE_ID, output);
    } else {
        ESP_LOGE(TAG, "handshake shape rejected: %s bytes=%u",
                 p2_handshake_shape_name(shape), (unsigned)response_ctx.used);
        ok = false;
    }
    free(response);
    esp_http_client_cleanup(client);
    if (ok && output->mode == P2_HANDSHAKE_MODE_DIRECT) {
        output->acquired_at_sec = (uint32_t)time(NULL);
        if (request_id != NULL && request_id[0] != '\0' &&
            output->last_request_id[0] == '\0') {
            strlcpy(output->last_request_id, request_id, sizeof(output->last_request_id));
        }
        if (trace_id != NULL && trace_id[0] != '\0' &&
            output->trace_id[0] == '\0') {
            strlcpy(output->trace_id, trace_id, sizeof(output->trace_id));
        }
        ESP_LOGI(TAG, "handshake ready mode=%s room=%s identity=%s",
                 p2_handshake_mode_name(output->mode), output->room, output->identity);
    } else if (ok) {
        ESP_LOGI(TAG, "handshake ready mode=%s", p2_handshake_mode_name(output->mode));
    }
    return ok;
}
