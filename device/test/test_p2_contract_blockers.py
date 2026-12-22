# -*- coding: utf-8 -*-

import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]
MAIN = ROOT / "main"
EXAMPLE = (MAIN / "example.c").read_text(encoding="utf-8")
TRANSPORT_HEADER = (MAIN / "p2_transport.h").read_text(encoding="utf-8")
TRANSPORT_SOURCE = (MAIN / "p2_transport.c").read_text(encoding="utf-8")
GRANT_HEADER = (MAIN / "p2_session_grant.h").read_text(encoding="utf-8")
GRANT_SOURCE = (MAIN / "p2_session_grant.c").read_text(encoding="utf-8")
AFE_SOURCE = (MAIN / "afe_wake.c").read_text(encoding="utf-8")


class FakeGrant:
    def __init__(self, **values):
        self.values = {
            "device_id": "dev-1",
            "wake_id": "W-1",
            "session_id": "S-1",
            "dispatch_id": "D-1",
            "room": "room-a",
            "identity": "dev-1",
            "trace_id": "trace-1",
            "expires_at": 10000,
        }
        self.values.update(values)


def validate_grant(grant, expected_device_id, expected_wake_id,
                   expected_room, expected_identity, now_ms):
    value = grant.values
    required = ("session_id", "wake_id", "dispatch_id", "room", "identity", "trace_id")
    if any(not value.get(field) for field in required):
        return "BAD_PAYLOAD"
    if not value.get("expires_at") or value["expires_at"] <= now_ms:
        return "BAD_PAYLOAD"
    if value["device_id"] != expected_device_id:
        return "DEVICE_MISMATCH"
    if value["wake_id"] != expected_wake_id:
        return "WAKE_MISMATCH"
    if value["room"] != expected_room:
        return "ROOM_MISMATCH"
    if value["identity"] != expected_identity:
        return "IDENTITY_MISMATCH"
    return "OK"


class TransportState:
    def __init__(self):
        self.call_state = "IDLE"
        self.room_kept = False
        self.capturer = "SILENT"
        self.grant = None

    def mark_connected(self):
        self.room_kept = True
        self.call_state = "IDLE"

    def begin_wake(self):
        if self.call_state != "IDLE" or not self.room_kept:
            return False
        self.call_state = "WAKING"
        return True

    def apply_grant(self):
        if self.call_state != "WAKING":
            return False
        self.grant = True
        self.call_state = "WAIT_READY"
        return True

    def apply_ready(self, valid):
        if self.call_state != "WAIT_READY" or not valid:
            return False
        self.call_state = "IN_CALL"
        self.capturer = "LIVE"
        return True

    def hangup(self):
        self.call_state = "IDLE"
        self.capturer = "SILENT"
        self.grant = None
        return self.room_kept


class P2ContractBlockerTest(unittest.TestCase):
    @staticmethod
    def function_body(signature):
        start = EXAMPLE.index(signature)
        opening = EXAMPLE.index("{", start)
        depth = 0
        for index in range(opening, len(EXAMPLE)):
            if EXAMPLE[index] == "{":
                depth += 1
            elif EXAMPLE[index] == "}":
                depth -= 1
                if depth == 0:
                    return EXAMPLE[opening:index + 1]
        raise AssertionError("unterminated function: " + signature)

    def test_no_local_session_fabrication(self):
        self.assertNotIn("current_session_id", EXAMPLE)
        self.assertNotIn("S-%lu", EXAMPLE)
        self.assertIn('livekit_room_rpc_register(room_handle, "session_grant", on_session_grant)', EXAMPLE)
        self.assertIn("p2_session_grant_apply", EXAMPLE)

    def test_ready_requires_grant_before_validation(self):
        ready_body = self.function_body(
            "static void on_agent_ready(const livekit_rpc_invocation_t *invocation, void *ctx)\n{"
        )
        self.assertIn("NO_SESSION_GRANT", ready_body)
        self.assertIn("p2_transport_ready_fields_match", EXAMPLE)
        for field in ("dispatch_id", "agent_identity", "trace_id"):
            self.assertIn(field, EXAMPLE)

    def test_grant_expiry_uses_server_unix_seconds(self):
        body = self.function_body(
            "static bool apply_platform_session_grant(const char *payload, size_t length,\n"
            "                                         const char *caller,\n"
            "                                         char *reason_out, size_t reason_size)\n{"
        )
        self.assertIn('"expires_at"', body)
        self.assertIn("time(NULL)", body)
        self.assertNotIn("p2_session_grant_apply", body.split("time(NULL)", 1)[0].split('"expires_at"', 1)[0])
        self.assertIn("now_sec", body)
        self.assertNotIn('"job_id"', body)

    def test_ready_uses_separate_server_expiry_and_monotonic_window(self):
        ready_body = self.function_body("static void on_agent_ready(const livekit_rpc_invocation_t *invocation, void *ctx)\n{")
        self.assertIn("p2_session_grant_is_valid(&session_grant, (uint32_t)time(NULL))", ready_body)
        self.assertIn(".received_at_ms = (uint32_t)esp_log_timestamp()", ready_body)
        self.assertNotIn("session_grant.received_at_ms", ready_body)
        self.assertIn('\\"received_at\\"', ready_body)
        self.assertNotIn('"received_at_ms"', ready_body)

    def test_ready_job_id_is_not_dispatch_id(self):
        match_body = TRANSPORT_SOURCE.split("bool p2_transport_ready_fields_match", 1)[1]
        self.assertIn("field_set(ready_job_id)", match_body)
        self.assertNotIn("field_equal(ready_job_id, expected->dispatch_id)", match_body)
        self.assertNotIn("expected->job_id", match_body)

    def test_duplicate_ready_precedes_active_wake_check(self):
        ready_body = self.function_body("static void on_agent_ready(const livekit_rpc_invocation_t *invocation, void *ctx)\n{")
        duplicate = ready_body.index("reason = P1_READY_REASON_DUPLICATE_READY")
        active = ready_body.index("P1_READY_REASON_NO_ACTIVE_WAKE")
        self.assertLess(duplicate, active)

    def test_hangup_does_not_close_room(self):
        self.assertNotIn("livekit_room_close", EXAMPLE)
        self.assertNotIn("livekit_room_destroy", EXAMPLE)
        self.assertIn("end_current_session(P2_SESSION_END_USER_HANGUP, true)", EXAMPLE)

    def test_room_kept_is_runtime_state(self):
        self.assertIn("bool room_kept", TRANSPORT_HEADER)
        self.assertIn("p2_transport_mark_room_connected", TRANSPORT_SOURCE)
        self.assertIn("p2_transport_mark_room_connected(&p2_transport)", EXAMPLE)

    def test_timeout_is_wired(self):
        self.assertIn("handle_ready_timeout();", EXAMPLE)
        self.assertIn("ready_deadline_ms", EXAMPLE)

    def test_timeout_clears_session_without_idling_commit(self):
        timeout_body = self.function_body("void handle_ready_timeout(void)\n{")
        self.assertIn("p2_transport_apply_ready_timeout", timeout_body)
        self.assertIn("end_current_session(P2_SESSION_END_ERROR, false)", timeout_body)
        self.assertNotIn("clear_session_locals();", timeout_body)
        clear_body = self.function_body("static void clear_session_locals(void)\n{")
        for field in ("wake_armed", "session_grant", "pending_grant", "current_wake_id"):
            self.assertIn(field, clear_body)

    def test_grant_validation_rules(self):
        expected = ("dev-1", "W-1", "room-a", "dev-1")
        self.assertEqual(validate_grant(FakeGrant(), *expected, 5000), "OK")
        self.assertEqual(validate_grant(FakeGrant(device_id="dev-2"), *expected, 5000), "DEVICE_MISMATCH")
        self.assertEqual(validate_grant(FakeGrant(wake_id="W-2"), *expected, 5000), "WAKE_MISMATCH")
        self.assertEqual(validate_grant(FakeGrant(room="room-b"), *expected, 5000), "ROOM_MISMATCH")
        self.assertEqual(validate_grant(FakeGrant(identity="other"), *expected, 5000), "IDENTITY_MISMATCH")
        self.assertEqual(validate_grant(FakeGrant(expires_at=1000), *expected, 5000), "BAD_PAYLOAD")

    def test_state_machine_transitions(self):
        state = TransportState()
        self.assertFalse(state.begin_wake())
        state.mark_connected()
        self.assertTrue(state.begin_wake())
        self.assertFalse(state.apply_ready(True))
        self.assertTrue(state.apply_grant())
        self.assertTrue(state.apply_ready(True))
        self.assertEqual(state.capturer, "LIVE")
        self.assertTrue(state.hangup())
        self.assertEqual(state.capturer, "SILENT")
        self.assertEqual(state.call_state, "IDLE")


if __name__ == "__main__":
    unittest.main()
