#include "p2_handshake.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_crt_bundle.h"
#include "p2_media_config.h"

#if __has_include("p2_device_local_config.h")
#include "p2_device_local_config.h"
#endif

static const char *TAG = "p2_handshake";

#define P2_HANDSHAKE_MODE_DIRECT "direct"
#define P2_HANDSHAKE_MODE_GATEWAY "gateway"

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

static bool append_response(char *buffer, size_t capacity, size_t *used,
                            const char *data, int length)
{
    if (length <= 0 || *used + (size_t)length >= capacity) {
        return false;
    }
    memcpy(buffer + *used, data, (size_t)length);
    *used += (size_t)length;
    buffer[*used] = '\0';
    return true;
}

bool p2_handshake_fetch_media(p2_media_config_t *output)
{
    if (output == NULL || P2_DEVICE_ID[0] == '\0' || P2_DEVICE_PSK[0] == '\0') {
        return false;
    }
    char authorization[600];
    snprintf(authorization, sizeof(authorization), "Bearer %s", P2_DEVICE_PSK);
    esp_http_client_config_t config = {
        .url = P2_HANDSHAKE_URL,
        .method = HTTP_METHOD_POST,
        .timeout_ms = 15000,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL) {
        return false;
    }
    esp_http_client_set_header(client, "device-id", P2_DEVICE_ID);
    esp_http_client_set_header(client, "device-model", P2_DEVICE_MODEL);
    esp_http_client_set_header(client, "device-version", "p2-direct");
    esp_http_client_set_header(client, "authorization", authorization);
    esp_http_client_set_header(client, "content-type", "application/json");
    esp_http_client_set_header(client, "accept", "application/json");
    esp_http_client_set_post_field(client, "{}", 2);
    esp_err_t err = esp_http_client_perform(client);
    int status = esp_http_client_get_status_code(client);
    if (err != ESP_OK || status != 200) {
        ESP_LOGE(TAG, "handshake failed err=%s status=%d", esp_err_to_name(err), status);
        esp_http_client_cleanup(client);
        return false;
    }
    char *response = heap_caps_malloc(P2_HANDSHAKE_RESPONSE_MAX + 1, MALLOC_CAP_SPIRAM);
    if (response == NULL) {
        response = malloc(P2_HANDSHAKE_RESPONSE_MAX + 1);
    }
    if (response == NULL) {
        esp_http_client_cleanup(client);
        return false;
    }
    size_t used = 0;
    char chunk[512];
    bool ok = false;
    while (true) {
        int read = esp_http_client_read(client, chunk, sizeof(chunk));
        if (read < 0) {
            break;
        }
        if (read == 0) {
            p2_handshake_shape_t shape = p2_handshake_detect_shape(response, used);
            if (shape == P2_HANDSHAKE_SHAPE_DIRECT) {
                ok = p2_media_config_parse(response, used, P2_DEVICE_ID, output);
            } else if (shape == P2_HANDSHAKE_SHAPE_GATEWAY) {
                ok = p2_media_config_parse_gateway(response, used, P2_DEVICE_ID, output);
            } else {
                ESP_LOGE(TAG, "handshake shape rejected: %s",
                         p2_handshake_shape_name(shape));
                ok = false;
            }
            break;
        }
        if (!append_response(response, P2_HANDSHAKE_RESPONSE_MAX, &used, chunk, read)) {
            break;
        }
    }
    free(response);
    esp_http_client_cleanup(client);
    if (ok && output->mode == P2_HANDSHAKE_MODE_DIRECT) {
        output->acquired_at_sec = (uint32_t)time(NULL);
        p2_media_config_cache_save(output);
        ESP_LOGI(TAG, "handshake ready mode=%s room=%s identity=%s",
                 p2_handshake_mode_name(output->mode), output->room, output->identity);
    } else if (ok) {
        ESP_LOGI(TAG, "handshake ready mode=%s", p2_handshake_mode_name(output->mode));
    }
    return ok;
}
