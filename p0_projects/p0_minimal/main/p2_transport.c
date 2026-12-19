#include <stdio.h>
#include <stdbool.h>
#include <string.h>

#include "p2_transport.h"

typedef struct {
    char session_id[64];
    char wake_id[64];
    char room[128];
} p2_current_session_t;

static p2_current_session_t current_session;

void p2_transport_state_init(p2_transport_state_t *state,
                             p2_transport_type_t configured,
                             uint64_t trace_id)
{
    if (state == NULL) {
        return;
    }
    state->configured = configured;
    state->active = configured;
    state->fallback_reason = P2_TRANSPORT_REASON_NONE;
    state->capturer = P2_CAPTURER_SILENT;
    state->room_kept = false;
    state->ready_seen = false;
    state->trace_id = trace_id;
}

void p2_transport_session_init(p2_transport_state_t *state,
                               const char *session_id,
                               const char *wake_id,
                               const char *room)
{
    if (state == NULL) {
        return;
    }
    snprintf(current_session.session_id, sizeof(current_session.session_id), "%s",
             session_id != NULL ? session_id : "");
    snprintf(current_session.wake_id, sizeof(current_session.wake_id), "%s",
             wake_id != NULL ? wake_id : "");
    snprintf(current_session.room, sizeof(current_session.room), "%s",
             room != NULL ? room : "");
    state->ready_seen = false;
    state->room_kept = true;
}

bool p2_transport_select_direct(p2_transport_state_t *state)
{
    if (state == NULL) {
        return false;
    }
    state->active = P2_TRANSPORT_DIRECT_LIVEKIT;
    state->fallback_reason = P2_TRANSPORT_REASON_NONE;
    state->room_kept = true;
    state->capturer = P2_CAPTURER_SILENT;
    return true;
}

bool p2_transport_fallback(p2_transport_state_t *state,
                           p2_transport_fallback_reason_t reason)
{
    if (state == NULL || reason == P2_TRANSPORT_REASON_NONE) {
        return false;
    }
    state->active = P2_TRANSPORT_GATEWAY;
    state->fallback_reason = reason;
    state->capturer = P2_CAPTURER_SILENT;
    state->room_kept = true;
    return true;
}

bool p2_transport_apply_ready(p2_transport_state_t *state,
                              const char *session_id,
                              const char *wake_id,
                              const char *room)
{
    if (state == NULL || session_id == NULL || wake_id == NULL || room == NULL) {
        return false;
    }
    if (state->active != P2_TRANSPORT_DIRECT_LIVEKIT || state->ready_seen) {
        return false;
    }
    if (!p2_transport_ready_fields_match(session_id, wake_id, room,
                                         current_session.session_id,
                                         current_session.wake_id,
                                         current_session.room)) {
        return false;
    }
    state->ready_seen = true;
    state->capturer = P2_CAPTURER_LIVE;
    return true;
}

bool p2_transport_ready_fields_match(const char *session_id,
                                     const char *wake_id,
                                     const char *room,
                                     const char *current_session_id,
                                     const char *current_wake_id,
                                     const char *current_room)
{
    return session_id != NULL && wake_id != NULL && room != NULL &&
           current_session_id != NULL && current_wake_id != NULL && current_room != NULL &&
           strcmp(session_id, current_session_id) == 0 &&
           strcmp(wake_id, current_wake_id) == 0 &&
           strcmp(room, current_room) == 0;
}

bool p2_transport_apply_hangup(p2_transport_state_t *state)
{
    if (state == NULL) {
        return false;
    }
    state->ready_seen = false;
    state->capturer = P2_CAPTURER_SILENT;
    return true;
}

bool p2_transport_apply_ready_timeout(p2_transport_state_t *state)
{
    if (state == NULL) {
        return false;
    }
    return p2_transport_fallback(state, P2_TRANSPORT_REASON_READY_TIMEOUT);
}

const char *p2_transport_name(p2_transport_type_t type)
{
    return type == P2_TRANSPORT_DIRECT_LIVEKIT ? "DIRECT_LIVEKIT" : "GATEWAY";
}

const char *p2_transport_fallback_reason_name(p2_transport_fallback_reason_t reason)
{
    switch (reason) {
    case P2_TRANSPORT_REASON_CONNECT_FAILED:
        return "CONNECT_FAILED";
    case P2_TRANSPORT_REASON_READY_TIMEOUT:
        return "READY_TIMEOUT";
    case P2_TRANSPORT_REASON_TOKEN_FAILED:
        return "TOKEN_FAILED";
    case P2_TRANSPORT_REASON_NONE:
    default:
        return "NONE";
    }
}

const char *p2_capturer_state_name(p2_capturer_state_t state)
{
    return state == P2_CAPTURER_LIVE ? "LIVE" : "SILENT";
}
