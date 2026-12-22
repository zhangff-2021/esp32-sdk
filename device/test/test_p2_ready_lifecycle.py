# -*- coding: utf-8 -*-

import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]
MAIN = ROOT / "main"
DEVICE_SERVER = pathlib.Path(__file__).resolve().parents[3] / "device-server" / "src"
EXAMPLE = (MAIN / "example.c").read_text(encoding="utf-8")
MQTT_SOURCE = (MAIN / "p2_mqtt.c").read_text(encoding="utf-8")
TRANSPORT_SOURCE = (MAIN / "p2_transport.c").read_text(encoding="utf-8")
TRANSPORT_HEADER = (MAIN / "p2_transport.h").read_text(encoding="utf-8")
ORCHESTRATOR_SOURCE = (DEVICE_SERVER / "domain" / "direct-orchestrator.ts").read_text(encoding="utf-8")


class P2ReadyLifecycleTest(unittest.TestCase):
    @staticmethod
    def function_body(source, signature):
        start = source.index(signature)
        opening = source.index("{", start)
        depth = 0
        for index in range(opening, len(source)):
            if source[index] == "{":
                depth += 1
            elif source[index] == "}":
                depth -= 1
                if depth == 0:
                    return source[opening:index + 1]
        raise AssertionError("unterminated function: " + signature)

    def test_mqtt_ready_is_audit_only(self):
        self.assertIn("P2_MQTT_TOPIC_SESSION_READY", MQTT_SOURCE)
        on_ready = self.function_body(
            EXAMPLE,
            "static void on_mqtt_session_ready(const char *payload, size_t length, void *ctx)\n{",
        )
        self.assertIn("audit only", on_ready)
        self.assertNotIn("p2_transport_apply_ready", on_ready)
        self.assertNotIn("p1_media_set_live", on_ready)

    def test_session_end_returns_to_silent_and_keeps_room(self):
        body = self.function_body(
            EXAMPLE,
            "static void on_mqtt_session_end(const char *payload, size_t length, void *ctx)\n{",
        )
        self.assertIn("end_current_session", body)
        self.assertIn("P2_SESSION_END_AGENT_ENDED", body)
        self.assertIn("end_current_session(P2_SESSION_END_AGENT_ENDED, false)", body)
        self.assertIn("room_kept=%d", EXAMPLE)
        hangup_body = self.function_body(TRANSPORT_SOURCE, "bool p2_transport_apply_hangup(p2_transport_state_t *state)\n{")
        self.assertNotIn("room_kept = false", hangup_body)

    def test_mqtt_hangup_payload_uses_contract_fields(self):
        body = self.function_body(
            MQTT_SOURCE,
            "bool p2_mqtt_publish_hangup(const char *device_id, const char *wake_id,\n"
            "                            const char *session_id, const char *reason,\n"
            "                            uint32_t hangup_ts_ms, const char *trace_id)\n{",
        )
        for field in ("device_id", "wake_id", "session_id", "reason", "hangup_ts", "trace_id"):
            self.assertIn('"' + field + '"', body)

    def test_transport_records_ready_job_and_session(self):
        for field in ("session_id", "wake_id", "room", "dispatch_id", "job_id", "agent_identity", "trace_id"):
            self.assertIn("char " + field, TRANSPORT_HEADER)
        ready_body = self.function_body(TRANSPORT_SOURCE, "bool p2_transport_apply_ready(p2_transport_state_t *state,\n")
        self.assertIn("state->session.job_id", ready_body)
        self.assertIn("state->session.agent_identity", ready_body)

    def test_platform_handle_ready_checks_dispatch_and_mirror(self):
        self.assertIn("handleReady(", ORCHESTRATOR_SOURCE)
        self.assertIn("sessionReadyTopic", ORCHESTRATOR_SOURCE)
        self.assertIn("jobId", ORCHESTRATOR_SOURCE)
        self.assertIn("dispatchId", ORCHESTRATOR_SOURCE)

    def test_ready_uses_wake_time_and_validates_model_ready(self):
        ready_body = self.function_body(
            EXAMPLE,
            "static void on_agent_ready(const livekit_rpc_invocation_t *invocation, void *ctx)\n{",
        )
        self.assertIn("current_wake_ts_ms != 0", ready_body)
        self.assertIn("signal.received_at_ms > current_wake_ts_ms + p1_ready_window_ms", ready_body)
        self.assertIn('"model_ready_at"', ready_body)


if __name__ == "__main__":
    unittest.main()
