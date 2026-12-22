#pragma once

#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    P2_DIRECT_DISPATCH_STAGE_WAKE_TO_CREATE_DISPATCH = 0,
    P2_DIRECT_DISPATCH_STAGE_CREATE_DISPATCH_TO_AGENT_JOINED,
    P2_DIRECT_DISPATCH_STAGE_AGENT_JOINED_TO_FIRST_UPLINK,
    P2_DIRECT_DISPATCH_STAGE_WAKE_TO_LIVE,
    P2_DIRECT_DISPATCH_STAGE_WAKE_TO_FIRST_RESPONSE,
    P2_DIRECT_DISPATCH_STAGE_COUNT,
} p2_direct_dispatch_stage_t;

const char *p2_direct_dispatch_metric_name(p2_direct_dispatch_stage_t stage);

void p2_direct_dispatch_log_stage(p2_direct_dispatch_stage_t stage,
                                 const char *trace_id,
                                 const char *wake_id,
                                 const char *device_id,
                                 const char *room,
                                 const char *identity,
                                 const char *dispatch_id,
                                 const char *job_id,
                                 const char *agent_identity,
                                 const char *dispatch_result,
                                 const char *failure_reason,
                                 unsigned long elapsed_ms);

void p2_direct_dispatch_log_dedupe(const char *trace_id,
                                   const char *wake_id,
                                   const char *device_id,
                                   const char *room,
                                   const char *dispatch_id,
                                   const char *job_id,
                                   const char *dispatch_result,
                                   uint32_t duplicate_wake,
                                   uint32_t dedupe_hit,
                                   uint32_t overflow);

void p2_direct_dispatch_log_session_end(const char *trace_id,
                                        const char *wake_id,
                                        const char *device_id,
                                        const char *room,
                                        const char *dispatch_id,
                                        const char *job_id,
                                        const char *end_reason,
                                        const char *end_result,
                                        bool room_kept,
                                        const char *capturer);

void p2_direct_dispatch_log_failure(const char *stage,
                                    const char *trace_id,
                                    const char *wake_id,
                                    const char *device_id,
                                    const char *room,
                                    const char *identity,
                                    const char *dispatch_id,
                                    const char *failure_reason,
                                    uint32_t retry_count,
                                    uint32_t timeout_ms,
                                    unsigned long elapsed_ms);

#ifdef __cplusplus
}
#endif
