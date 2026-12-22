#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    P2_TRANSPORT_GATEWAY = 0,
    P2_TRANSPORT_DIRECT_LIVEKIT,
} p2_transport_type_t;

typedef enum {
    P2_TRANSPORT_REASON_NONE = 0,
    P2_TRANSPORT_REASON_CONNECT_FAILED,
    P2_TRANSPORT_REASON_READY_TIMEOUT,
    P2_TRANSPORT_REASON_TOKEN_FAILED,
} p2_transport_fallback_reason_t;

typedef enum {
    P2_CAPTURER_SILENT = 0,
    P2_CAPTURER_LIVE,
} p2_capturer_state_t;

typedef enum {
    P2_CALL_STATE_BOOTING = 0,
    P2_CALL_STATE_CONNECTING_ROOM,
    P2_CALL_STATE_IDLE,
    P2_CALL_STATE_WAKING,
    P2_CALL_STATE_WAIT_READY,
    P2_CALL_STATE_READY,
    P2_CALL_STATE_IN_CALL,
    P2_CALL_STATE_HANGING_UP,
    P2_CALL_STATE_RECONNECTING,
} p2_call_state_t;

typedef struct {
    char session_id[64];
    char wake_id[64];
    char room[128];
    char dispatch_id[128];
    char job_id[128];
    char agent_identity[128];
    char trace_id[128];
} p2_current_session_t;

typedef struct {
    p2_transport_type_t active;
    p2_transport_type_t configured;
    p2_transport_fallback_reason_t fallback_reason;
    p2_capturer_state_t capturer;
    p2_call_state_t call_state;
    bool room_kept;
    bool ready_seen;
    bool ready_caller_bound;
    p2_current_session_t session;
} p2_transport_state_t;

void p2_transport_state_init(p2_transport_state_t *state,
                             p2_transport_type_t configured,
                             const char *trace_id);

bool p2_transport_mark_room_connected(p2_transport_state_t *state);

bool p2_transport_mark_room_connecting(p2_transport_state_t *state);

bool p2_transport_mark_room_disconnected(p2_transport_state_t *state);

bool p2_transport_mark_room_reconnecting(p2_transport_state_t *state);

bool p2_transport_begin_wake(p2_transport_state_t *state,
                             const char *wake_id,
                             const char *wake_trace_id);

bool p2_transport_apply_session_grant(p2_transport_state_t *state,
                                      const char *session_id,
                                      const char *dispatch_id,
                                      const char *wake_id,
                                      const char *room,
                                      const char *identity,
                                      const char *agent_identity,
                                      const char *trace_id);

bool p2_transport_apply_direct_dispatch(p2_transport_state_t *state,
                                        const char *wake_id,
                                        const char *room,
                                        const char *identity,
                                        const char *dispatch_id,
                                        const char *job_id,
                                        const char *agent_identity,
                                        const char *trace_id);

bool p2_transport_ready_fields_match(const char *ready_session_id,
                                     const char *ready_wake_id,
                                     const char *ready_room,
                                     const char *ready_dispatch_id,
                                     const char *ready_job_id,
                                     const char *ready_agent_identity,
                                     const char *ready_trace_id,
                                     const p2_current_session_t *expected,
                                     const char *expected_agent_identity);

bool p2_transport_ready_caller_authorized(p2_transport_state_t *state,
                                          const char *caller_identity,
                                          const char *ready_agent_identity);

bool p2_transport_fallback(p2_transport_state_t *state,
                           p2_transport_fallback_reason_t reason);

bool p2_transport_apply_ready(p2_transport_state_t *state,
                              const char *session_id,
                              const char *wake_id,
                              const char *room,
                              const char *dispatch_id,
                              const char *job_id,
                              const char *agent_identity,
                              const char *trace_id);

bool p2_transport_apply_hangup(p2_transport_state_t *state);

bool p2_transport_apply_ready_timeout(p2_transport_state_t *state);

const char *p2_transport_name(p2_transport_type_t type);

const char *p2_transport_fallback_reason_name(p2_transport_fallback_reason_t reason);

const char *p2_capturer_state_name(p2_capturer_state_t state);

const char *p2_call_state_name(p2_call_state_t state);

#ifdef __cplusplus
}
#endif
