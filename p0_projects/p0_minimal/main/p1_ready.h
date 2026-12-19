#pragma once

#include <stdbool.h>
#include <stdint.h>

extern const uint32_t p1_ready_window_ms;

typedef enum {
    P1_READY_REASON_OK = 0,
    P1_READY_REASON_DUPLICATE_READY,
    P1_READY_REASON_OLD_SESSION_READY,
    P1_READY_REASON_STALE_READY,
    P1_READY_REASON_UNAUTHORIZED,
    P1_READY_REASON_NO_ACTIVE_WAKE,
    P1_READY_REASON_SESSION_BUSY,
    P1_READY_REASON_BAD_GRANT,
} p1_ready_reason_t;

typedef struct {
    bool ok;
    p1_ready_reason_t reason;
    const char *state;
    uint32_t received_at_ms;
    const char *trace_id;
} p1_ready_ack_t;

const char *p1_ready_reason_name(p1_ready_reason_t reason);

p1_ready_ack_t p1_ready_build_ack(p1_ready_reason_t reason,
                                  const char *state,
                                  uint32_t received_at_ms,
                                  const char *trace_id);

typedef struct {
    const char *session_id;
    const char *wake_id;
    const char *room;
    uint32_t wake_ms;
} p1_session_t;

typedef struct {
    const char *session_id;
    const char *wake_id;
    const char *room;
    uint32_t received_at_ms;
} p1_ready_signal_t;

bool p1_ready_accept(const p1_ready_signal_t *signal,
                     const p1_session_t *session,
                     uint32_t now_ms);

bool p1_ready_is_duplicate(const p1_ready_signal_t *signal,
                           const p1_ready_signal_t *accepted);
