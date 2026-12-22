#include "p2_media_config.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "cJSON.h"
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"

#if __has_include("p2_media_local_config.h")
#include "p2_media_local_config.h"
#endif

#if __has_include("p2_device_local_config.h")
#include "p2_device_local_config.h"
#endif

#ifndef P2_DEVICE_ID
#define P2_DEVICE_ID ""
#endif

static const char *TAG = "p2_media_config";
#define P2_NVS_NAMESPACE "p2_media"
#define P2_NVS_KEY "config"

static p2_media_config_t s_cache;
static bool s_cache_loaded;

static size_t base64url_decode(const char *input, size_t input_len,
                               uint8_t *output, size_t output_size)
{
    size_t output_len = 0;
    uint32_t accumulator = 0;
    int bits = 0;
    for (size_t index = 0; index < input_len; ++index) {
        unsigned char character = (unsigned char)input[index];
        uint8_t value;
        if (character >= 'A' && character <= 'Z') {
            value = (uint8_t)(character - 'A');
        } else if (character >= 'a' && character <= 'z') {
            value = (uint8_t)(character - 'a' + 26);
        } else if (character >= '0' && character <= '9') {
            value = (uint8_t)(character - '0' + 52);
        } else if (character == '-' || character == '+') {
            value = 62;
        } else if (character == '_' || character == '/') {
            value = 63;
        } else if (character == '=') {
            break;
        } else {
            return 0;
        }
        accumulator = (accumulator << 6) | value;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (output_len >= output_size) {
                return 0;
            }
            output[output_len++] = (uint8_t)((accumulator >> bits) & 0xff);
        }
    }
    return output_len;
}

static cJSON *jwt_payload_object(const char *token)
{
    if (token == NULL) {
        return NULL;
    }
    const char *first_dot = strchr(token, '.');
    if (first_dot == NULL || first_dot == token) {
        return NULL;
    }
    const char *second_dot = strchr(first_dot + 1, '.');
    if (second_dot == NULL || second_dot == first_dot + 1) {
        return NULL;
    }
    size_t payload_len = (size_t)(second_dot - first_dot - 1);
    uint8_t decoded[4096];
    size_t decoded_len = base64url_decode(first_dot + 1, payload_len,
                                          decoded, sizeof(decoded));
    if (decoded_len == 0 || decoded_len >= sizeof(decoded)) {
        return NULL;
    }
    decoded[decoded_len] = '\0';
    return cJSON_Parse((const char *)decoded);
}

static bool jwt_claim_matches(const char *token, const char *section,
                              const char *field, const char *expected)
{
    cJSON *payload = jwt_payload_object(token);
    if (payload == NULL) {
        return false;
    }
    const cJSON *value;
    if (section != NULL) {
        value = cJSON_GetObjectItemCaseSensitive(payload, section);
        if (cJSON_IsObject(value)) {
            value = cJSON_GetObjectItemCaseSensitive(value, field);
        }
    } else {
        value = cJSON_GetObjectItemCaseSensitive(payload, field);
    }
    bool matches = cJSON_IsString(value) && value->valuestring != NULL &&
                   strcmp(value->valuestring, expected) == 0;
    cJSON_Delete(payload);
    return matches;
}

bool p2_media_config_token_matches(const p2_media_config_t *config)
{
    if (config == NULL) {
        return false;
    }
    return jwt_claim_matches(config->token, "video", "room", config->room) &&
           jwt_claim_matches(config->token, NULL, "sub", config->identity);
}

static bool copy_string(const cJSON *root, const char *key, char *out, size_t out_size)
{
    const cJSON *value = cJSON_GetObjectItemCaseSensitive(root, key);
    if (!cJSON_IsString(value) || value->valuestring == NULL ||
        value->valuestring[0] == '\0' || strlen(value->valuestring) >= out_size) {
        return false;
    }
    strcpy(out, value->valuestring);
    return true;
}

static bool parse_mqtt_config(const cJSON *root, p2_mqtt_configuration_t *output)
{
    if (root == NULL || output == NULL) {
        return false;
    }
    return copy_string(root, "endpoint", output->endpoint, sizeof(output->endpoint)) &&
           copy_string(root, "client_id", output->client_id, sizeof(output->client_id)) &&
           copy_string(root, "username", output->username, sizeof(output->username)) &&
           copy_string(root, "password", output->password, sizeof(output->password)) &&
           copy_string(root, "publish_topic", output->publish_topic, sizeof(output->publish_topic)) &&
           copy_string(root, "subscribe_topic", output->subscribe_topic, sizeof(output->subscribe_topic));
}

p2_handshake_shape_t p2_handshake_detect_shape(const char *json, size_t length)
{
    if (json == NULL) {
        return P2_HANDSHAKE_SHAPE_INVALID;
    }
    cJSON *root = cJSON_ParseWithLength(json, length);
    if (root == NULL) {
        return P2_HANDSHAKE_SHAPE_INVALID;
    }
    const cJSON *transport = cJSON_GetObjectItemCaseSensitive(root, "transport");
    const cJSON *media = cJSON_GetObjectItemCaseSensitive(root, "media");
    const cJSON *websocket = cJSON_GetObjectItemCaseSensitive(root, "websocket");
    bool media_present = cJSON_IsObject(media);
    bool websocket_present = cJSON_IsObject(websocket);
    p2_handshake_shape_t shape = P2_HANDSHAKE_SHAPE_INVALID;
    if (!cJSON_IsObject(transport)) {
        goto done;
    }
    if (media_present && websocket_present) {
        shape = P2_HANDSHAKE_SHAPE_MIXED;
    } else if (media_present) {
        shape = P2_HANDSHAKE_SHAPE_DIRECT;
    } else if (websocket_present) {
        shape = P2_HANDSHAKE_SHAPE_GATEWAY;
    }
done:
    cJSON_Delete(root);
    return shape;
}

bool p2_media_config_parse(const char *json, size_t length,
                           const char *expected_device_id,
                           p2_media_config_t *output)
{
    if (json == NULL || expected_device_id == NULL || output == NULL) {
        return false;
    }
    if (p2_handshake_detect_shape(json, length) != P2_HANDSHAKE_SHAPE_DIRECT) {
        return false;
    }
    cJSON *root = cJSON_ParseWithLength(json, length);
    if (root == NULL) {
        return false;
    }
    const cJSON *transport = cJSON_GetObjectItemCaseSensitive(root, "transport");
    const cJSON *media = cJSON_GetObjectItemCaseSensitive(root, "media");
    const cJSON *mqtt = cJSON_GetObjectItemCaseSensitive(root, "mqtt");
    if (!cJSON_IsObject(transport) || !cJSON_IsObject(media) || !cJSON_IsObject(mqtt)) {
        cJSON_Delete(root);
        return false;
    }
    char mode[16];
    char impl[16];
    char audio_track[32];
    char capturer_mode[32];
    p2_media_config_t parsed;
    memset(&parsed, 0, sizeof(parsed));
    const cJSON *expires_in = cJSON_GetObjectItemCaseSensitive(media, "expires_in");
    bool ok = copy_string(transport, "mode", mode, sizeof(mode)) &&
              copy_string(transport, "impl", impl, sizeof(impl)) &&
              strcmp(mode, "direct") == 0 && strcmp(impl, "sdk") == 0 &&
              copy_string(media, "endpoint", parsed.endpoint, sizeof(parsed.endpoint)) &&
              copy_string(media, "room", parsed.room, sizeof(parsed.room)) &&
              copy_string(media, "identity", parsed.identity, sizeof(parsed.identity)) &&
              copy_string(media, "token", parsed.token, sizeof(parsed.token)) &&
              copy_string(media, "audio_track", audio_track, sizeof(audio_track)) &&
              copy_string(media, "capturer_mode", capturer_mode, sizeof(capturer_mode)) &&
              strcmp(audio_track, "mic") == 0 && strcmp(capturer_mode, "SILENT") == 0 &&
              cJSON_IsNumber(expires_in) && expires_in->valueint > 0;
    ok = ok && parse_mqtt_config(mqtt, &parsed.mqtt);
    if (ok) {
        const cJSON *trace_id = cJSON_GetObjectItemCaseSensitive(root, "trace_id");
        if (!cJSON_IsString(trace_id)) {
            trace_id = cJSON_GetObjectItemCaseSensitive(media, "trace_id");
        }
        if (cJSON_IsString(trace_id) && trace_id->valuestring != NULL) {
            strlcpy(parsed.trace_id, trace_id->valuestring, sizeof(parsed.trace_id));
        }
        const cJSON *request_id = cJSON_GetObjectItemCaseSensitive(root, "request_id");
        if (!cJSON_IsString(request_id)) {
            request_id = cJSON_GetObjectItemCaseSensitive(media, "request_id");
        }
        if (cJSON_IsString(request_id) && request_id->valuestring != NULL) {
            strlcpy(parsed.last_request_id, request_id->valuestring,
                    sizeof(parsed.last_request_id));
        }
        strlcpy(parsed.device_id, expected_device_id, sizeof(parsed.device_id));
        parsed.expires_in = (uint32_t)expires_in->valueint;
        parsed.acquired_at_sec = 0;
        parsed.schema_version = P2_MEDIA_SCHEMA_VERSION;
        parsed.mode = P2_HANDSHAKE_MODE_DIRECT;
        *output = parsed;
    }
    cJSON_Delete(root);
    return ok;
}

bool p2_media_config_parse_gateway(const char *json, size_t length,
                                   const char *expected_device_id,
                                   p2_media_config_t *output)
{
    if (json == NULL || expected_device_id == NULL || output == NULL) {
        return false;
    }
    if (p2_handshake_detect_shape(json, length) != P2_HANDSHAKE_SHAPE_GATEWAY) {
        return false;
    }
    cJSON *root = cJSON_ParseWithLength(json, length);
    if (root == NULL) {
        return false;
    }
    const cJSON *mqtt = cJSON_GetObjectItemCaseSensitive(root, "mqtt");
    const cJSON *websocket = cJSON_GetObjectItemCaseSensitive(root, "websocket");
    const cJSON *expires_in = cJSON_GetObjectItemCaseSensitive(websocket, "expires_in");
    char token[4096];
    char url[257];
    p2_mqtt_configuration_t parsed_mqtt;
    memset(&parsed_mqtt, 0, sizeof(parsed_mqtt));
    bool ok = cJSON_IsObject(mqtt) && cJSON_IsObject(websocket) &&
              parse_mqtt_config(mqtt, &parsed_mqtt) &&
              copy_string(websocket, "token", token, sizeof(token)) &&
              copy_string(websocket, "url", url, sizeof(url)) &&
              cJSON_IsNumber(expires_in) && expires_in->valueint > 0;
    if (ok) {
        memset(output, 0, sizeof(*output));
        strlcpy(output->device_id, expected_device_id, sizeof(output->device_id));
        output->mqtt = parsed_mqtt;
        output->mode = P2_HANDSHAKE_MODE_GATEWAY;
        output->schema_version = P2_MEDIA_SCHEMA_VERSION;
    }
    cJSON_Delete(root);
    return ok;
}

p2_media_config_status_t p2_media_config_validate(const p2_media_config_t *config,
                                                  const char *expected_device_id,
                                                  uint32_t now_sec)
{
    if (config == NULL || expected_device_id == NULL ||
        config->token[0] == '\0' || config->room[0] == '\0' ||
        config->identity[0] == '\0' || config->endpoint[0] == '\0' ||
        config->mode != P2_HANDSHAKE_MODE_DIRECT) {
        return P2_MEDIA_CONFIG_INVALID;
    }
    if (config->schema_version != P2_MEDIA_SCHEMA_VERSION ||
        strcmp(config->device_id, expected_device_id) != 0) {
        return P2_MEDIA_CONFIG_INVALID;
    }
    uint32_t remaining = p2_media_config_remaining_sec(config, now_sec);
    if (config->expires_in == 0 || remaining == 0) {
        return P2_MEDIA_CONFIG_EXPIRED;
    }
    if (remaining > P2_MEDIA_CACHE_HARD_LIMIT_SEC) {
        return P2_MEDIA_CONFIG_INVALID;
    }
    if (remaining <= P2_MEDIA_CACHE_TTL_SEC) {
        return P2_MEDIA_CONFIG_REFRESH_DUE;
    }
    return P2_MEDIA_CONFIG_OK;
}

uint32_t p2_media_config_remaining_sec(const p2_media_config_t *config, uint32_t now_sec)
{
    if (config == NULL || config->expires_in == 0) {
        return 0;
    }
    uint32_t elapsed = now_sec >= config->acquired_at_sec
                           ? now_sec - config->acquired_at_sec
                           : 0;
    return elapsed >= config->expires_in ? 0 : config->expires_in - elapsed;
}

bool p2_media_config_cache_save(const p2_media_config_t *config)
{
    if (config == NULL) {
        return false;
    }
    nvs_handle_t handle;
    esp_err_t err = nvs_open(P2_NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs open failed: %s", esp_err_to_name(err));
        return false;
    }
    err = nvs_set_blob(handle, P2_NVS_KEY, config, sizeof(*config));
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs save failed: %s", esp_err_to_name(err));
        return false;
    }
    s_cache = *config;
    s_cache_loaded = true;
    return true;
}

bool p2_media_config_cache_load(p2_media_config_t *output)
{
    if (output == NULL) {
        return false;
    }
    if (s_cache_loaded) {
        *output = s_cache;
        return true;
    }
    nvs_handle_t handle;
    esp_err_t err = nvs_open(P2_NVS_NAMESPACE, NVS_READONLY, &handle);
    if (err != ESP_OK) {
        return false;
    }
    size_t length = sizeof(*output);
    memset(output, 0, length);
    err = nvs_get_blob(handle, P2_NVS_KEY, output, &length);
    nvs_close(handle);
    if (err != ESP_OK || length != sizeof(*output)) {
        return false;
    }
    s_cache = *output;
    s_cache_loaded = true;
    return true;
}

bool p2_media_config_use_static(p2_media_config_t *output)
{
#if !P2_MEDIA_ALLOW_STATIC_BYPASS
    (void)output;
    return false;
#else
#if defined(P2_MEDIA_STATIC_ENDPOINT)
#define P2_MEDIA_CFG_ENDPOINT P2_MEDIA_STATIC_ENDPOINT
#define P2_MEDIA_CFG_ROOM P2_MEDIA_STATIC_ROOM
#define P2_MEDIA_CFG_IDENTITY P2_MEDIA_STATIC_IDENTITY
#define P2_MEDIA_CFG_TOKEN P2_MEDIA_STATIC_TOKEN
#define P2_MEDIA_CFG_EXPIRES_IN P2_MEDIA_STATIC_EXPIRES_IN
#elif defined(P2_MEDIA_ENDPOINT)
#define P2_MEDIA_CFG_ENDPOINT P2_MEDIA_ENDPOINT
#define P2_MEDIA_CFG_ROOM P2_MEDIA_ROOM
#define P2_MEDIA_CFG_IDENTITY P2_MEDIA_IDENTITY
#define P2_MEDIA_CFG_TOKEN P2_MEDIA_TOKEN
#define P2_MEDIA_CFG_EXPIRES_IN P2_MEDIA_EXPIRES_IN
#endif

#if defined(P2_MEDIA_CFG_ENDPOINT) && defined(P2_MEDIA_CFG_ROOM) && \
    defined(P2_MEDIA_CFG_IDENTITY) && defined(P2_MEDIA_CFG_TOKEN)
    if (output == NULL) {
        return false;
    }
    memset(output, 0, sizeof(*output));
    strlcpy(output->device_id, P2_DEVICE_ID, sizeof(output->device_id));
    strlcpy(output->endpoint, P2_MEDIA_CFG_ENDPOINT, sizeof(output->endpoint));
    strlcpy(output->room, P2_MEDIA_CFG_ROOM, sizeof(output->room));
    strlcpy(output->identity, P2_MEDIA_CFG_IDENTITY, sizeof(output->identity));
    strlcpy(output->token, P2_MEDIA_CFG_TOKEN, sizeof(output->token));
#if defined(P2_MEDIA_CFG_EXPIRES_IN)
    output->expires_in = P2_MEDIA_CFG_EXPIRES_IN;
#else
    output->expires_in = P2_MEDIA_CACHE_TTL_SEC;
#endif
    output->acquired_at_sec = (uint32_t)time(NULL);
    output->schema_version = P2_MEDIA_SCHEMA_VERSION;
    output->mode = P2_HANDSHAKE_MODE_DIRECT;
    return true;
#else
    (void)output;
    return false;
#endif
#endif
}

void p2_media_config_cache_clear(void)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(P2_NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        return;
    }
    nvs_erase_key(handle, P2_NVS_KEY);
    nvs_commit(handle);
    nvs_close(handle);
    memset(&s_cache, 0, sizeof(s_cache));
    s_cache_loaded = false;
}

const char *p2_media_config_status_name(p2_media_config_status_t status)
{
    switch (status) {
        case P2_MEDIA_CONFIG_OK: return "OK";
        case P2_MEDIA_CONFIG_MISSING: return "MISSING";
        case P2_MEDIA_CONFIG_INVALID: return "INVALID";
        case P2_MEDIA_CONFIG_EXPIRED: return "EXPIRED";
        case P2_MEDIA_CONFIG_REFRESH_DUE: return "REFRESH_DUE";
        default: return "UNKNOWN";
    }
}

const char *p2_handshake_mode_name(p2_handshake_mode_t mode)
{
    switch (mode) {
        case P2_HANDSHAKE_MODE_DIRECT: return "DIRECT";
        case P2_HANDSHAKE_MODE_GATEWAY: return "GATEWAY";
        case P2_HANDSHAKE_MODE_UNKNOWN:
        default: return "UNKNOWN";
    }
}

const char *p2_handshake_shape_name(p2_handshake_shape_t shape)
{
    switch (shape) {
        case P2_HANDSHAKE_SHAPE_DIRECT: return "DIRECT";
        case P2_HANDSHAKE_SHAPE_GATEWAY: return "GATEWAY";
        case P2_HANDSHAKE_SHAPE_MIXED: return "MIXED";
        case P2_HANDSHAKE_SHAPE_INVALID:
        default: return "INVALID";
    }
}
