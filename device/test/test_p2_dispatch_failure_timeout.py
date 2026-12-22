# -*- coding: utf-8 -*-

import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]
MAIN = ROOT / "main"
KCONFIG = (MAIN / "Kconfig.projbuild").read_text(encoding="utf-8")
EXAMPLE = (MAIN / "example.c").read_text(encoding="utf-8")
DISPATCH_HEADER = (MAIN / "p2_direct_dispatch.h").read_text(encoding="utf-8")
DISPATCH_SOURCE = (MAIN / "p2_direct_dispatch.c").read_text(encoding="utf-8")
METRICS_HEADER = (MAIN / "p2_direct_dispatch_metrics.h").read_text(encoding="utf-8")
METRICS_SOURCE = (MAIN / "p2_direct_dispatch_metrics.c").read_text(encoding="utf-8")


def function_body(source, signature):
    opening = -1
    search_from = 0
    while True:
        start = source.find(signature, search_from)
        if start < 0:
            break
        line_end = source.find("\n", start)
        if line_end < 0:
            line_end = len(source)
        line = source[start:line_end].strip()
        if (line == signature or signature in line) and not line.endswith(";"):
            opening = source.find("{", line_end)
            if opening >= 0:
                break
        search_from = start + len(signature)
    if opening < 0:
        raise AssertionError("function body not found: " + signature)
    depth = 0
    for index in range(opening, len(source)):
        if source[index] == "{":
            depth += 1
        elif source[index] == "}":
            depth -= 1
            if depth == 0:
                return source[opening:index + 1]
    raise AssertionError("unterminated function: " + signature)


class P2DispatchFailureTimeoutTest(unittest.TestCase):

    def test_timeout_and_retry_limits_are_configurable(self):
        for option in (
            "config LK_P2_DIRECT_DISPATCH_TIMEOUT_MS",
            "config LK_P2_DIRECT_DISPATCH_MAX_ATTEMPTS",
            "config LK_P2_AGENT_JOIN_TIMEOUT_MS",
        ):
            self.assertIn(option, KCONFIG)

    def test_dispatch_response_carries_retry_count(self):
        self.assertIn("retry_count", DISPATCH_HEADER)
        self.assertIn("retry_count", DISPATCH_SOURCE)
        self.assertIn("CONFIG_LK_P2_DIRECT_DISPATCH_MAX_ATTEMPTS", DISPATCH_SOURCE)
        self.assertIn("CONFIG_LK_P2_DIRECT_DISPATCH_TIMEOUT_MS", DISPATCH_SOURCE)

    def test_create_uses_finite_retry_with_same_wake_id(self):
        body = function_body(DISPATCH_SOURCE, "bool p2_direct_dispatch_create(")
        self.assertIn("for (uint32_t attempt = 1", body)
        self.assertIn("attempt <= max_attempts", body)
        self.assertIn("wake_id", body)
        self.assertIn("trace_id", body)

    def test_failure_metric_has_retry_and_timeout_fields(self):
        source = METRICS_HEADER + METRICS_SOURCE
        self.assertIn("p2_direct_dispatch_log_failure", source)
        for field in ("failure_reason", "retry_count", "timeout_ms", "dispatch_id", "trace_id",
                      "device_id", "room", "identity"):
            self.assertIn(field, source)

    def test_agent_join_timeout_uses_unified_cleanup(self):
        self.assertIn("void handle_agent_join_timeout(void)", EXAMPLE)
        body = function_body(EXAMPLE, "void handle_agent_join_timeout(void)")
        self.assertIn("CONFIG_LK_P2_AGENT_JOIN_TIMEOUT_MS", EXAMPLE)
        self.assertIn("p2_direct_dispatch_log_failure", body)
        self.assertIn("end_current_session(P2_SESSION_END_ERROR, true)", body)

    def test_agent_join_is_observability_not_live_gate(self):
        body = function_body(EXAMPLE, "static void on_participant_info")
        self.assertIn("LIVEKIT_PARTICIPANT_KIND_AGENT", body)
        self.assertIn("LIVEKIT_PARTICIPANT_STATE_ACTIVE", body)
        self.assertIn("CREATE_DISPATCH_TO_AGENT_JOINED", body)
        self.assertNotIn("p2_transport_apply_ready", body)
        self.assertNotIn("p1_media_set_live", body)

    def test_failed_create_logs_reason_and_cleans_session(self):
        body = function_body(EXAMPLE, "void handle_wake_detected(")
        self.assertNotIn("p2_direct_dispatch_log_failure", body)
        self.assertIn("end_current_session(P2_SESSION_END_ERROR, false)", body)

    def test_clear_session_locals_resets_failure_timeout_state(self):
        body = function_body(EXAMPLE, "static void clear_session_locals")
        for field in (
            "direct_agent_join_deadline_ms",
            "direct_dispatch_created_ms",
            "direct_agent_joined",
            "direct_dispatch_retry_count",
        ):
            self.assertIn(field, body)


if __name__ == "__main__":
    unittest.main()
