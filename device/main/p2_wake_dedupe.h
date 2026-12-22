#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef CONFIG_LK_P2_WAKE_DEDUPE_MAX_ENTRIES
#define CONFIG_LK_P2_WAKE_DEDUPE_MAX_ENTRIES 8
#endif

#define P2_WAKE_DEDUPE_MAX_ENTRIES ((size_t)CONFIG_LK_P2_WAKE_DEDUPE_MAX_ENTRIES)

typedef enum {
    P2_WAKE_DEDUPE_RESULT_NEW = 0,
    P2_WAKE_DEDUPE_RESULT_DUPLICATE,
} p2_wake_dedupe_result_t;

typedef struct {
    char device_id[64];
    char wake_id[64];
    char room[128];
    char dispatch_id[128];
    char job_id[128];
    uint32_t created_ms;
} p2_wake_dedupe_entry_t;

typedef struct {
    p2_wake_dedupe_entry_t entries[CONFIG_LK_P2_WAKE_DEDUPE_MAX_ENTRIES];
    size_t count;
    uint32_t duplicate_wake;
    uint32_t dedupe_hit;
    uint32_t overflow;
} p2_wake_dedupe_t;

void p2_wake_dedupe_init(p2_wake_dedupe_t *dedupe);

p2_wake_dedupe_result_t p2_wake_dedupe_begin(p2_wake_dedupe_t *dedupe,
                                             const char *device_id,
                                             const char *wake_id,
                                             const char *room,
                                             uint32_t now_ms,
                                             char *dispatch_id_out,
                                             size_t dispatch_id_out_size,
                                             char *job_id_out,
                                             size_t job_id_out_size);

bool p2_wake_dedupe_complete(p2_wake_dedupe_t *dedupe,
                             const char *device_id,
                             const char *wake_id,
                             const char *room,
                             const char *dispatch_id,
                             const char *job_id);

void p2_wake_dedupe_cleanup(p2_wake_dedupe_t *dedupe, uint32_t now_ms);

void p2_wake_dedupe_clear(p2_wake_dedupe_t *dedupe);

const char *p2_wake_dedupe_result_name(p2_wake_dedupe_result_t result);

#ifdef __cplusplus
}
#endif
