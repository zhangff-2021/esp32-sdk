#include <stdbool.h>
#include <string.h>

#include "p2_session_grant.h"

static bool grant_string_set(const char *value)
{
    return value != NULL && value[0] != '\0';
}

static bool grant_string_equal(const char *left, const char *right)
{
    return grant_string_set(left) && grant_string_set(right) && strcmp(left, right) == 0;
}

void p2_session_grant_clear(p2_session_grant_t *grant)
{
    if (grant == NULL) {
        return;
    }
    memset(grant, 0, sizeof(*grant));
    strcpy(grant->trace_id, "trace-unknown");
}

bool p2_session_grant_is_valid(const p2_session_grant_t *grant, uint32_t now_sec)
{
    if (grant == NULL || !grant->valid) {
        return false;
    }
    if (!grant_string_set(grant->session_id) || !grant_string_set(grant->wake_id) ||
        !grant_string_set(grant->dispatch_id) || !grant_string_set(grant->room) ||
        !grant_string_set(grant->identity) || !grant_string_set(grant->trace_id)) {
        return false;
    }
    return now_sec <= grant->expires_at;
}

p2_session_grant_reason_t p2_session_grant_apply(p2_session_grant_t *grant,
                                                  const p2_session_grant_t *candidate,
                                                  const char *expected_device_id,
                                                  const char *expected_wake_id,
                                                  const char *expected_room,
                                                  const char *expected_identity,
                                                  uint32_t now_sec)
{
    if (grant == NULL || candidate == NULL) {
        return P2_SESSION_GRANT_REASON_BAD_PAYLOAD;
    }
    if (!grant_string_set(candidate->session_id) ||
        !grant_string_set(candidate->wake_id) ||
        !grant_string_set(candidate->dispatch_id) ||
        !grant_string_set(candidate->room) ||
        !grant_string_set(candidate->identity) ||
        !grant_string_set(candidate->trace_id) || candidate->expires_at == 0) {
        return P2_SESSION_GRANT_REASON_BAD_PAYLOAD;
    }
    if (candidate->expires_at <= now_sec) {
        return P2_SESSION_GRANT_REASON_EXPIRED;
    }
    if (!grant_string_equal(candidate->device_id, expected_device_id)) {
        return P2_SESSION_GRANT_REASON_DEVICE_MISMATCH;
    }
    if (!grant_string_equal(candidate->wake_id, expected_wake_id)) {
        return P2_SESSION_GRANT_REASON_WAKE_MISMATCH;
    }
    if (!grant_string_equal(candidate->room, expected_room)) {
        return P2_SESSION_GRANT_REASON_ROOM_MISMATCH;
    }
    if (!grant_string_equal(candidate->identity, expected_identity)) {
        return P2_SESSION_GRANT_REASON_IDENTITY_MISMATCH;
    }
    if (grant->valid && grant_string_equal(grant->session_id, candidate->session_id) &&
        grant_string_equal(grant->wake_id, candidate->wake_id)) {
        return P2_SESSION_GRANT_REASON_DUPLICATE;
    }

    *grant = *candidate;
    grant->received_at_sec = now_sec;
    grant->valid = true;
    return P2_SESSION_GRANT_REASON_OK;
}

const char *p2_session_grant_reason_name(p2_session_grant_reason_t reason)
{
    switch (reason) {
    case P2_SESSION_GRANT_REASON_OK:
        return "OK";
    case P2_SESSION_GRANT_REASON_NOT_RECEIVED:
        return "NOT_RECEIVED";
    case P2_SESSION_GRANT_REASON_BAD_PAYLOAD:
        return "BAD_PAYLOAD";
    case P2_SESSION_GRANT_REASON_DEVICE_MISMATCH:
        return "DEVICE_MISMATCH";
    case P2_SESSION_GRANT_REASON_WAKE_MISMATCH:
        return "WAKE_MISMATCH";
    case P2_SESSION_GRANT_REASON_ROOM_MISMATCH:
        return "ROOM_MISMATCH";
    case P2_SESSION_GRANT_REASON_IDENTITY_MISMATCH:
        return "IDENTITY_MISMATCH";
    case P2_SESSION_GRANT_REASON_EXPIRED:
        return "EXPIRED";
    case P2_SESSION_GRANT_REASON_DUPLICATE:
        return "DUPLICATE";
    default:
        return "UNKNOWN";
    }
}
