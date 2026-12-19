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

typedef struct {
    p2_transport_type_t active;
    p2_transport_type_t configured;
    p2_transport_fallback_reason_t fallback_reason;
    p2_capturer_state_t capturer;
    bool room_kept;
    bool ready_seen;
    uint64_t trace_id;
} p2_transport_state_t;

void p2_transport_session_init(p2_transport_state_t *state,
                               const char *session_id,
                               const char *wake_id,
                               const char *room);

bool p2_transport_ready_fields_match(const char *session_id,
                                     const char *wake_id,
                                     const char *room,
                                     const char *current_session_id,
                                     const char *current_wake_id,
                                     const char *current_room);

void p2_transport_state_init(p2_transport_state_t *state,
                             p2_transport_type_t configured,
                             uint64_t trace_id);

bool p2_transport_select_direct(p2_transport_state_t *state);

bool p2_transport_fallback(p2_transport_state_t *state,
                           p2_transport_fallback_reason_t reason);

bool p2_transport_apply_ready(p2_transport_state_t *state,
                              const char *session_id,
                              const char *wake_id,
                              const char *room);

bool p2_transport_apply_hangup(p2_transport_state_t *state);

bool p2_transport_apply_ready_timeout(p2_transport_state_t *state);

const char *p2_transport_name(p2_transport_type_t type);

const char *p2_transport_fallback_reason_name(p2_transport_fallback_reason_t reason);

const char *p2_capturer_state_name(p2_capturer_state_t state);

#ifdef __cplusplus
}
#endif
