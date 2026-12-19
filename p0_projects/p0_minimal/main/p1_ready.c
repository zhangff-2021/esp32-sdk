#include <stdbool.h>
#include <string.h>

#include "p1_ready.h"

#define P1_READY_WINDOW_MS 15000U

const uint32_t p1_ready_window_ms = P1_READY_WINDOW_MS;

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
