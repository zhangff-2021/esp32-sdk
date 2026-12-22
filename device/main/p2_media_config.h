#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define P2_MEDIA_SCHEMA_VERSION 2
#define P2_MEDIA_CACHE_TTL_SEC 43200u
#define P2_MEDIA_CACHE_HARD_LIMIT_SEC 46800u

#if defined(CONFIG_LK_P2_ALLOW_RESTRICTED_MEDIA_BYPASS)
#define P2_MEDIA_ALLOW_STATIC_BYPASS 1
#elif defined(CONFIG_LK_P2_ALLOW_STATIC_MEDIA_BYPASS)
#define P2_MEDIA_ALLOW_STATIC_BYPASS 1
#else
#define P2_MEDIA_ALLOW_STATIC_BYPASS 0
#endif

typedef struct {
    char endpoint[257];
    char client_id[257];
    char username[129];
    char password[513];
    char publish_topic[129];
    char subscribe_topic[129];
} p2_mqtt_configuration_t;

typedef enum {
    P2_HANDSHAKE_MODE_UNKNOWN = 0,
    P2_HANDSHAKE_MODE_DIRECT,
    P2_HANDSHAKE_MODE_GATEWAY,
} p2_handshake_mode_t;

typedef enum {
    P2_HANDSHAKE_SHAPE_INVALID = 0,
    P2_HANDSHAKE_SHAPE_DIRECT,
    P2_HANDSHAKE_SHAPE_GATEWAY,
    P2_HANDSHAKE_SHAPE_MIXED,
} p2_handshake_shape_t;

typedef struct {
    char device_id[65];
    char endpoint[257];
    char room[129];
    char identity[129];
    char token[4096];
    uint32_t expires_in;
    uint32_t acquired_at_sec;
    uint32_t schema_version;
    char trace_id[64];
    char last_request_id[64];
    p2_mqtt_configuration_t mqtt;
    p2_handshake_mode_t mode;
} p2_media_config_t;

typedef enum {
    P2_MEDIA_CONFIG_OK = 0,
    P2_MEDIA_CONFIG_MISSING,
    P2_MEDIA_CONFIG_INVALID,
    P2_MEDIA_CONFIG_EXPIRED,
    P2_MEDIA_CONFIG_REFRESH_DUE,
} p2_media_config_status_t;

bool p2_media_config_parse(const char *json, size_t length,
                           const char *expected_device_id,
                           p2_media_config_t *output);
bool p2_media_config_token_matches(const p2_media_config_t *config);
p2_handshake_shape_t p2_handshake_detect_shape(const char *json, size_t length);
bool p2_media_config_parse_gateway(const char *json, size_t length,
                                   const char *expected_device_id,
                                   p2_media_config_t *output);
const char *p2_handshake_mode_name(p2_handshake_mode_t mode);
const char *p2_handshake_shape_name(p2_handshake_shape_t shape);
p2_media_config_status_t p2_media_config_validate(const p2_media_config_t *config,
                                                  const char *expected_device_id,
                                                  uint32_t now_sec);
uint32_t p2_media_config_remaining_sec(const p2_media_config_t *config, uint32_t now_sec);
bool p2_media_config_cache_save(const p2_media_config_t *config);
bool p2_media_config_cache_load(p2_media_config_t *output);
bool p2_media_config_use_static(p2_media_config_t *output);
void p2_media_config_cache_clear(void);
const char *p2_media_config_status_name(p2_media_config_status_t status);

#ifdef __cplusplus
}
#endif
