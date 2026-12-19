#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define P2_MEDIA_SCHEMA_VERSION 1
#define P2_MEDIA_CACHE_TTL_SEC 43200u
#define P2_MEDIA_CACHE_HARD_LIMIT_SEC 46800u

typedef struct {
    char device_id[65];
    char endpoint[257];
    char room[129];
    char identity[129];
    char token[4096];
    uint32_t expires_in;
    uint32_t acquired_at_sec;
    uint32_t schema_version;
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
