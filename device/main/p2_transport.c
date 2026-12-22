#include <stdio.h>
#include <stdbool.h>
#include <string.h>

#include "p2_transport.h"

static void copy_field(char *destination, size_t destination_size, const char *value)
{
    snprintf(destination, destination_size, "%s", value != NULL ? value : "");
}

static bool field_set(const char *value)
{
    return value != NULL && value[0] != '\0';
}

static bool field_equal(const char *left, const char *right)
{
    return field_set(left) && field_set(right) && strcmp(left, right) == 0;
}

static bool begin_transition(p2_transport_state_t *state)
{
    return state != NULL;
}

void p2_transport_state_init(p2_transport_state_t *state,
                             p2_transport_type_t configured,
                             const char *trace_id)
{
    if (!begin_transition(state)) {
        return;
    }
    state->configured = configured;
    state->active = configured;
    state->fallback_reason = P2_TRANSPORT_REASON_NONE;
    state->capturer = P2_CAPTURER_SILENT;
    state->call_state = P2_CALL_STATE_BOOTING;
    state->room_kept = false;
    state->ready_seen = false;
    state->ready_caller_bound = false;
    memset(&state->session, 0, sizeof(state->session));
    copy_field(state->session.trace_id, sizeof(state->session.trace_id),
               trace_id != NULL ? trace_id : "trace-unknown");
}

bool p2_transport_mark_room_connected(p2_transport_state_t *state)
{
    if (!begin_transition(state) || state->room_kept) {
        return false;
    }
    state->room_kept = true;
    state->call_state = P2_CALL_STATE_IDLE;
    return true;
}

bool p2_transport_mark_room_connecting(p2_transport_state_t *state)
{
    if (!begin_transition(state) ||
        (state->call_state != P2_CALL_STATE_BOOTING &&
         state->call_state != P2_CALL_STATE_RECONNECTING)) {
        return false;
    }
    state->call_state = P2_CALL_STATE_CONNECTING_ROOM;
    return true;
}

bool p2_transport_begin_wake(p2_transport_state_t *state,
                             const char *wake_id,
                             const char *wake_trace_id)
{
    if (!begin_transition(state) || !field_set(wake_id) ||
        state->call_state != P2_CALL_STATE_IDLE || !state->room_kept) {
        return false;
    }
    copy_field(state->session.wake_id, sizeof(state->session.wake_id), wake_id);
    copy_field(state->session.trace_id, sizeof(state->session.trace_id), wake_trace_id);
    state->session.session_id[0] = '\0';
    state->session.dispatch_id[0] = '\0';
    state->session.job_id[0] = '\0';
    state->session.room[0] = '\0';
    state->ready_seen = false;
    state->ready_caller_bound = false;
    state->call_state = P2_CALL_STATE_WAKING;
    return true;
}

bool p2_transport_apply_session_grant(p2_transport_state_t *state,
                                      const char *session_id,
                                      const char *dispatch_id,
                                      const char *wake_id,
                                      const char *room,
                                      const char *identity,
                                      const char *agent_identity,
                                      const char *trace_id)
{
    if (!begin_transition(state) || state->call_state != P2_CALL_STATE_WAKING ||
        !field_set(session_id) || !field_set(dispatch_id) ||
        !field_equal(state->session.wake_id, wake_id) ||
        !field_set(room) || !field_set(identity) || state->ready_caller_bound) {
        return false;
    }
    copy_field(state->session.session_id, sizeof(state->session.session_id), session_id);
    copy_field(state->session.dispatch_id, sizeof(state->session.dispatch_id), dispatch_id);
    copy_field(state->session.room, sizeof(state->session.room), room);
    state->session.agent_identity[0] = '\0';
    copy_field(state->session.trace_id, sizeof(state->session.trace_id), trace_id);
    state->ready_caller_bound = false;
    state->call_state = P2_CALL_STATE_WAIT_READY;
    return true;
}

bool p2_transport_apply_direct_dispatch(p2_transport_state_t *state,
                                        const char *wake_id,
                                        const char *room,
                                        const char *identity,
                                        const char *dispatch_id,
                                        const char *job_id,
                                        const char *agent_identity,
                                        const char *trace_id)
{
    if (!begin_transition(state) || state->active != P2_TRANSPORT_DIRECT_LIVEKIT ||
        state->call_state != P2_CALL_STATE_WAKING ||
        !field_equal(state->session.wake_id, wake_id) ||
        !field_set(room) || !field_set(identity) || !field_set(dispatch_id) ||
        !field_equal(state->session.trace_id, trace_id)) {
        return false;
    }
    copy_field(state->session.room, sizeof(state->session.room), room);
    copy_field(state->session.dispatch_id, sizeof(state->session.dispatch_id), dispatch_id);
    copy_field(state->session.job_id, sizeof(state->session.job_id), job_id);
    copy_field(state->session.agent_identity, sizeof(state->session.agent_identity),
               agent_identity);
    copy_field(state->session.trace_id, sizeof(state->session.trace_id), trace_id);
    state->ready_seen = false;
    state->ready_caller_bound = false;
    state->capturer = P2_CAPTURER_LIVE;
    state->call_state = P2_CALL_STATE_IN_CALL;
    return true;
}

bool p2_transport_ready_caller_authorized(p2_transport_state_t *state,
                                          const char *caller_identity,
                                          const char *ready_agent_identity)
{
    if (state == NULL || !field_set(caller_identity) ||
        !field_set(ready_agent_identity) ||
        strcmp(caller_identity, ready_agent_identity) != 0) {
        return false;
    }
    if (state->ready_caller_bound) {
        return strcmp(caller_identity, state->session.agent_identity) == 0;
    }
    copy_field(state->session.agent_identity, sizeof(state->session.agent_identity), caller_identity);
    state->ready_caller_bound = true;
    return true;
}

bool p2_transport_fallback(p2_transport_state_t *state,
                           p2_transport_fallback_reason_t reason)
{
    if (!begin_transition(state) || reason == P2_TRANSPORT_REASON_NONE) {
        return false;
    }
    state->active = P2_TRANSPORT_GATEWAY;
    state->fallback_reason = reason;
    state->capturer = P2_CAPTURER_SILENT;
    state->ready_seen = false;
    state->ready_caller_bound = false;
    if (state->call_state != P2_CALL_STATE_RECONNECTING) {
        state->call_state = P2_CALL_STATE_IDLE;
    }
    return true;
}

bool p2_transport_ready_fields_match(const char *ready_session_id,
                                     const char *ready_wake_id,
                                     const char *ready_room,
                                     const char *ready_dispatch_id,
                                     const char *ready_job_id,
                                     const char *ready_agent_identity,
                                     const char *ready_trace_id,
                                     const p2_current_session_t *expected,
                                     const char *expected_agent_identity)
{
    return field_set(ready_session_id) && field_set(ready_wake_id) &&
           field_set(ready_room) && field_set(ready_dispatch_id) &&
           field_set(ready_job_id) && field_set(ready_agent_identity) &&
           field_set(ready_trace_id) && expected != NULL &&
           field_equal(ready_session_id, expected->session_id) &&
           field_equal(ready_wake_id, expected->wake_id) &&
           field_equal(ready_room, expected->room) &&
           field_equal(ready_dispatch_id, expected->dispatch_id) &&
           field_set(ready_job_id) &&
           field_equal(ready_trace_id, expected->trace_id) &&
           (expected_agent_identity == NULL || expected_agent_identity[0] == '\0' ||
            field_equal(ready_agent_identity, expected_agent_identity));
}

bool p2_transport_apply_ready(p2_transport_state_t *state,
                              const char *session_id,
                              const char *wake_id,
                              const char *room,
                              const char *dispatch_id,
                              const char *job_id,
                              const char *agent_identity,
                              const char *trace_id)
{
    if (!begin_transition(state) ||
        state->active != P2_TRANSPORT_DIRECT_LIVEKIT ||
        state->call_state != P2_CALL_STATE_WAIT_READY ||
        state->ready_seen ||
        state->session.agent_identity[0] == '\0' ||
        !p2_transport_ready_fields_match(session_id, wake_id, room,
                                         dispatch_id, job_id, agent_identity,
                                         trace_id, &state->session,
                                         state->session.agent_identity)) {
        return false;
    }
    state->call_state = P2_CALL_STATE_READY;
    state->ready_seen = true;
    copy_field(state->session.job_id, sizeof(state->session.job_id), job_id);
    copy_field(state->session.agent_identity, sizeof(state->session.agent_identity), agent_identity);
    state->capturer = P2_CAPTURER_LIVE;
    state->call_state = P2_CALL_STATE_IN_CALL;
    return true;
}

bool p2_transport_apply_hangup(p2_transport_state_t *state)
{
    if (!begin_transition(state) || state->call_state == P2_CALL_STATE_IDLE) {
        return false;
    }
    state->call_state = P2_CALL_STATE_HANGING_UP;
    state->ready_seen = false;
    state->ready_caller_bound = false;
    state->capturer = P2_CAPTURER_SILENT;
    state->call_state = P2_CALL_STATE_IDLE;
    state->session.session_id[0] = '\0';
    state->session.wake_id[0] = '\0';
    state->session.dispatch_id[0] = '\0';
    state->session.job_id[0] = '\0';
    state->session.agent_identity[0] = '\0';
    return true;
}

bool p2_transport_mark_room_disconnected(p2_transport_state_t *state)
{
    if (!begin_transition(state)) {
        return false;
    }
    state->room_kept = false;
    return true;
}

bool p2_transport_mark_room_reconnecting(p2_transport_state_t *state)
{
    if (!begin_transition(state)) {
        return false;
    }
    state->room_kept = false;
    state->capturer = P2_CAPTURER_SILENT;
    state->call_state = P2_CALL_STATE_RECONNECTING;
    return true;
}

bool p2_transport_apply_ready_timeout(p2_transport_state_t *state)
{
    if (!begin_transition(state) || state->call_state != P2_CALL_STATE_WAIT_READY) {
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

const char *p2_call_state_name(p2_call_state_t state)
{
    switch (state) {
    case P2_CALL_STATE_BOOTING:
        return "BOOTING";
    case P2_CALL_STATE_CONNECTING_ROOM:
        return "CONNECTING_ROOM";
    case P2_CALL_STATE_WAKING:
        return "WAKING";
    case P2_CALL_STATE_WAIT_READY:
        return "WAIT_READY";
    case P2_CALL_STATE_READY:
        return "READY";
    case P2_CALL_STATE_IN_CALL:
        return "IN_CALL";
    case P2_CALL_STATE_HANGING_UP:
        return "HANGING_UP";
    case P2_CALL_STATE_RECONNECTING:
        return "RECONNECTING";
    case P2_CALL_STATE_IDLE:
    default:
        return "IDLE";
    }
}
