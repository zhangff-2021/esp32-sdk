#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define P2_SESSION_GRANT_FIELD_SIZE 128U

typedef struct {
    char device_id[P2_SESSION_GRANT_FIELD_SIZE];
    char wake_id[P2_SESSION_GRANT_FIELD_SIZE];
    char session_id[P2_SESSION_GRANT_FIELD_SIZE];
    char dispatch_id[P2_SESSION_GRANT_FIELD_SIZE];
    char room[P2_SESSION_GRANT_FIELD_SIZE];
    char identity[P2_SESSION_GRANT_FIELD_SIZE];
    char trace_id[P2_SESSION_GRANT_FIELD_SIZE];
    uint32_t expires_at;
    uint32_t received_at_sec;
    bool valid;
} p2_session_grant_t;

typedef enum {
    P2_SESSION_GRANT_REASON_OK = 0,
    P2_SESSION_GRANT_REASON_NOT_RECEIVED,
    P2_SESSION_GRANT_REASON_BAD_PAYLOAD,
    P2_SESSION_GRANT_REASON_DEVICE_MISMATCH,
    P2_SESSION_GRANT_REASON_WAKE_MISMATCH,
    P2_SESSION_GRANT_REASON_ROOM_MISMATCH,
    P2_SESSION_GRANT_REASON_IDENTITY_MISMATCH,
    P2_SESSION_GRANT_REASON_EXPIRED,
    P2_SESSION_GRANT_REASON_DUPLICATE,
} p2_session_grant_reason_t;

void p2_session_grant_clear(p2_session_grant_t *grant);
bool p2_session_grant_is_valid(const p2_session_grant_t *grant, uint32_t now_sec);
p2_session_grant_reason_t p2_session_grant_apply(p2_session_grant_t *grant,
                                                  const p2_session_grant_t *candidate,
                                                  const char *expected_device_id,
                                                  const char *expected_wake_id,
                                                  const char *expected_room,
                                                  const char *expected_identity,
                                                  uint32_t now_sec);
const char *p2_session_grant_reason_name(p2_session_grant_reason_t reason);

#ifdef __cplusplus
}
#endif
