#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    P2_DIRECT_DISPATCH_RESULT_SUCCESS = 0,
    P2_DIRECT_DISPATCH_RESULT_REJECTED,
    P2_DIRECT_DISPATCH_RESULT_FAILED,
    P2_DIRECT_DISPATCH_RESULT_TIMEOUT,
} p2_direct_dispatch_result_t;

typedef struct {
    char dispatch_id[128];
    char job_id[128];
    char agent_identity[128];
    p2_direct_dispatch_result_t result;
    uint32_t retry_count;
    unsigned long elapsed_ms;
} p2_direct_dispatch_response_t;

bool p2_direct_dispatch_create(const char *endpoint,
                               const char *room,
                               const char *device_id,
                               const char *identity,
                               const char *agent,
                               const char *wake_id,
                               const char *trace_id,
                               p2_direct_dispatch_response_t *response);

bool p2_direct_dispatch_delete(const char *endpoint,
                               const char *room,
                               const char *dispatch_id,
                               const char *wake_id,
                               const char *trace_id,
                               p2_direct_dispatch_response_t *response);

const char *p2_direct_dispatch_result_name(p2_direct_dispatch_result_t result);

#ifdef __cplusplus
}
#endif
