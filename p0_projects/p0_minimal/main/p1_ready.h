#pragma once

#include <stdbool.h>
#include <stdint.h>

extern const uint32_t p1_ready_window_ms;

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
