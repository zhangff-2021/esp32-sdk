# -*- coding: utf-8 -*-

import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]
MAIN = ROOT / "main"
EXAMPLE = (MAIN / "example.c").read_text(encoding="utf-8")
METRICS_HEADER = (MAIN / "p2_direct_dispatch_metrics.h").read_text(encoding="utf-8")
METRICS_SOURCE = (MAIN / "p2_direct_dispatch_metrics.c").read_text(encoding="utf-8")
DEDUP_HEADER = (MAIN / "p2_wake_dedupe.h").read_text(encoding="utf-8")
DIRECT_DISPATCH_HEADER = (MAIN / "p2_direct_dispatch.h").read_text(encoding="utf-8")


def function_body(signature, occurrence=0):
    start = -1
    for _ in range(occurrence + 1):
        start = EXAMPLE.index(signature, start + 1)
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


class P2SessionEndTest(unittest.TestCase):

    def test_end_session_entry_exists(self):
        self.assertIn("p2_session_end_reason_t", EXAMPLE)
        self.assertIn("end_current_session(", EXAMPLE)
        self.assertIn("P2_SESSION_END_USER_HANGUP", EXAMPLE)
        self.assertIn("P2_SESSION_END_AGENT_ENDED", EXAMPLE)
        self.assertIn("P2_SESSION_END_ERROR", EXAMPLE)
        self.assertIn("P2_SESSION_END_DISCONNECTED", EXAMPLE)

    def test_all_end_paths_use_unified_entry(self):
        for signature, reason in (
            ("void leave_room(void)", "P2_SESSION_END_USER_HANGUP"),
        ):
            body = function_body(signature, occurrence=1 if signature == "static void on_mqtt_session_end" else 0)
            self.assertIn("end_current_session(", body)
            self.assertIn(reason, body)
        disconnected = function_body("static void on_state_changed")
        self.assertIn("end_current_session(P2_SESSION_END_DISCONNECTED", disconnected)

    def test_mqtt_session_end_is_audit_only(self):
        body = function_body("static void on_mqtt_session_end(const char *payload, size_t length, void *ctx)", occurrence=1)
        self.assertIn("audit only", body)
        self.assertNotIn("end_current_session", body)

    def test_session_end_terminates_dispatch_before_local_cleanup(self):
        body = function_body("static bool end_current_session(", occurrence=1)
        self.assertIn("p2_direct_dispatch_delete(", body)
        self.assertLess(body.index("p2_direct_dispatch_delete("), body.index("p1_media_set_silent()"))
        self.assertIn("dispatch_delete_result", body)

    def test_delete_dispatch_api_is_declared(self):
        self.assertIn("bool p2_direct_dispatch_delete(", DIRECT_DISPATCH_HEADER)

    def test_direct_dispatch_failures_use_unified_error_cleanup(self):
        body = function_body("void handle_wake_detected(")
        self.assertEqual(body.count("end_current_session(P2_SESSION_END_ERROR, false)"), 2)
        self.assertNotIn("p2_transport_apply_hangup(&p2_transport)", body)

    def test_end_session_stops_mic_and_keeps_room(self):
        body = function_body("static bool end_current_session(", occurrence=1)
        self.assertIn("p1_media_set_silent()", body)
        self.assertIn("p2_transport_apply_hangup(&p2_transport)", body)
        self.assertNotIn("livekit_room_close", body)
        self.assertNotIn("livekit_room_destroy", body)
        self.assertIn("room_kept", body)

    def test_end_session_clears_dedupe_and_session_locals(self):
        body = function_body("static bool end_current_session(", occurrence=1)
        self.assertIn("clear_session_locals()", body)
        self.assertIn("p2_wake_dedupe_clear(&wake_dedupe)", body)

    def test_repeated_hangup_is_idempotent(self):
        body = function_body("static bool end_current_session(", occurrence=1)
        self.assertIn("P2_SESSION_END_ALREADY_IDLE", body)
        self.assertIn("ALREADY_IDLE", body)
        self.assertIn("return false", body)

    def test_end_session_logs_result_and_reason(self):
        source = METRICS_HEADER + METRICS_SOURCE
        self.assertIn("p2_direct_dispatch_log_session_end", source)
        for field in ("end_reason", "end_result", "room_kept", "capturer"):
            self.assertIn(field, source)
        self.assertIn("#include <stdbool.h>", METRICS_HEADER)
        body = function_body("static bool end_current_session(", occurrence=1)
        self.assertIn("p2_direct_dispatch_log_session_end", body)

    def test_dedupe_clear_api_exists(self):
        self.assertIn("void p2_wake_dedupe_clear", DEDUP_HEADER)


if __name__ == "__main__":
    unittest.main()
