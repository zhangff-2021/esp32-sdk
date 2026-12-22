#include "p2_direct_dispatch_metrics.h"

#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>

static const char *const kStageNames[P2_DIRECT_DISPATCH_STAGE_COUNT] = {
    "WAKE_TO_CREATE_DISPATCH",
    "CREATE_DISPATCH_TO_AGENT_JOINED",
    "AGENT_JOINED_TO_FIRST_UPLINK",
    "WAKE_TO_LIVE",
    "WAKE_TO_FIRST_RESPONSE",
};

const char *p2_direct_dispatch_metric_name(p2_direct_dispatch_stage_t stage)
{
    if (stage < 0 || stage >= P2_DIRECT_DISPATCH_STAGE_COUNT) {
        return "UNKNOWN";
    }
    return kStageNames[stage];
}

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
                                 unsigned long elapsed_ms)
{
    printf("[P2][DIRECT_METRIC] stage=%s trace_id=%s wake_id=%s device_id=%s room=%s "
           "identity=%s dispatch_id=%s job_id=%s agent_identity=%s dispatch_result=%s "
           "failure_reason=%s elapsed_ms=%lu\n",
           p2_direct_dispatch_metric_name(stage),
           trace_id == NULL ? "" : trace_id,
           wake_id == NULL ? "" : wake_id,
           device_id == NULL ? "" : device_id,
           room == NULL ? "" : room,
           identity == NULL ? "" : identity,
           dispatch_id == NULL ? "" : dispatch_id,
           job_id == NULL ? "" : job_id,
           agent_identity == NULL ? "" : agent_identity,
           dispatch_result == NULL ? "" : dispatch_result,
           failure_reason == NULL ? "" : failure_reason,
           elapsed_ms);
}

void p2_direct_dispatch_log_dedupe(const char *trace_id,
                                   const char *wake_id,
                                   const char *device_id,
                                   const char *room,
                                   const char *dispatch_id,
                                   const char *job_id,
                                   const char *dispatch_result,
                                   uint32_t duplicate_wake,
                                   uint32_t dedupe_hit,
                                   uint32_t overflow)
{
    printf("[P2][DIRECT_METRIC] stage=WAKE_DEDUPE trace_id=%s wake_id=%s device_id=%s room=%s "
           "dispatch_id=%s job_id=%s dispatch_result=%s duplicate_wake=%u dedupe_hit=%u "
           "overflow=%u\n",
           trace_id == NULL ? "" : trace_id,
           wake_id == NULL ? "" : wake_id,
           device_id == NULL ? "" : device_id,
           room == NULL ? "" : room,
           dispatch_id == NULL ? "" : dispatch_id,
           job_id == NULL ? "" : job_id,
           dispatch_result == NULL ? "" : dispatch_result,
           (unsigned)duplicate_wake,
           (unsigned)dedupe_hit,
           (unsigned)overflow);
}

void p2_direct_dispatch_log_session_end(const char *trace_id,
                                        const char *wake_id,
                                        const char *device_id,
                                        const char *room,
                                        const char *dispatch_id,
                                        const char *job_id,
                                        const char *end_reason,
                                        const char *end_result,
                                        bool room_kept,
                                        const char *capturer)
{
    printf("[P2][DIRECT_METRIC] stage=SESSION_END trace_id=%s wake_id=%s device_id=%s room=%s "
           "dispatch_id=%s job_id=%s end_reason=%s end_result=%s room_kept=%d capturer=%s\n",
           trace_id == NULL ? "" : trace_id,
           wake_id == NULL ? "" : wake_id,
           device_id == NULL ? "" : device_id,
           room == NULL ? "" : room,
           dispatch_id == NULL ? "" : dispatch_id,
           job_id == NULL ? "" : job_id,
           end_reason == NULL ? "" : end_reason,
           end_result == NULL ? "" : end_result,
           room_kept ? 1 : 0,
           capturer == NULL ? "" : capturer);
}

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
                                    unsigned long elapsed_ms)
{
    printf("[P2][DIRECT_METRIC] stage=%s trace_id=%s wake_id=%s device_id=%s room=%s "
           "identity=%s dispatch_id=%s "
           "failure_reason=%s retry_count=%u timeout_ms=%u elapsed_ms=%lu\n",
           stage == NULL ? "" : stage,
           trace_id == NULL ? "" : trace_id,
           wake_id == NULL ? "" : wake_id,
           device_id == NULL ? "" : device_id,
           room == NULL ? "" : room,
           identity == NULL ? "" : identity,
           dispatch_id == NULL ? "" : dispatch_id,
           failure_reason == NULL ? "" : failure_reason,
           (unsigned)retry_count,
           (unsigned)timeout_ms,
           elapsed_ms);
}
