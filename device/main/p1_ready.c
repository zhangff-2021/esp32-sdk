#include <stdbool.h>
#include <string.h>

#include "p1_ready.h"

#define P1_READY_WINDOW_MS 15000U

const uint32_t p1_ready_window_ms = P1_READY_WINDOW_MS;

static const char *p1_ready_reason_str(p1_ready_reason_t reason)
{
    switch (reason) {
    case P1_READY_REASON_OK:
        return "OK";
    case P1_READY_REASON_DUPLICATE_READY:
        return "DUPLICATE_READY";
    case P1_READY_REASON_OLD_SESSION_READY:
        return "OLD_SESSION_READY";
    case P1_READY_REASON_STALE_READY:
        return "STALE_READY";
    case P1_READY_REASON_UNAUTHORIZED:
        return "UNAUTHORIZED";
    case P1_READY_REASON_NO_ACTIVE_WAKE:
        return "NO_ACTIVE_WAKE";
    case P1_READY_REASON_SESSION_BUSY:
        return "SESSION_BUSY";
    case P1_READY_REASON_BAD_GRANT:
        return "BAD_GRANT";
    default:
        return "UNKNOWN";
    }
}

const char *p1_ready_reason_name(p1_ready_reason_t reason)
{
    return p1_ready_reason_str(reason);
}

p1_ready_ack_t p1_ready_build_ack(p1_ready_reason_t reason,
                                  const char *state,
                                  uint32_t received_at_ms,
                                  const char *trace_id)
{
    p1_ready_ack_t ack = {
        .ok = reason == P1_READY_REASON_OK,
        .reason = reason,
        .state = state != NULL ? state : "SILENT",
        .received_at_ms = received_at_ms,
        .trace_id = trace_id,
    };
    return ack;
}

static bool p1_equal(const char *left, const char *right)
{
    return left != NULL && right != NULL && strcmp(left, right) == 0;
}

bool p1_ready_accept(const p1_ready_signal_t *signal,
                     const p1_session_t *session,
                     uint32_t now_ms)
{
    if (signal == NULL || session == NULL ||
        !p1_equal(signal->session_id, session->session_id) ||
        !p1_equal(signal->wake_id, session->wake_id) ||
        !p1_equal(signal->room, session->room) ||
        signal->received_at_ms < session->wake_ms ||
        now_ms < signal->received_at_ms) {
        return false;
    }

    uint32_t ready_age_ms = signal->received_at_ms - session->wake_ms;
    return ready_age_ms <= P1_READY_WINDOW_MS;
}

bool p1_ready_is_duplicate(const p1_ready_signal_t *signal,
                           const p1_ready_signal_t *accepted)
{
    if (signal == NULL || accepted == NULL) {
        return false;
    }
    return p1_equal(signal->session_id, accepted->session_id) &&
           p1_equal(signal->wake_id, accepted->wake_id);
}
