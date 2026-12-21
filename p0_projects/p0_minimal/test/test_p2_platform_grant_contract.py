# -*- coding: utf-8 -*-

import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]
MAIN = ROOT / "main"
EXAMPLE = (MAIN / "example.c").read_text(encoding="utf-8")
MQTT_SOURCE = (MAIN / "p2_mqtt.c").read_text(encoding="utf-8")
GRANT_SOURCE = (MAIN / "p2_session_grant.c").read_text(encoding="utf-8")


class P2PlatformGrantTest(unittest.TestCase):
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

    def test_mqtt_topic_dispatch_is_exact(self):
        self.assertNotIn('strstr(event->topic, "session/grant")', MQTT_SOURCE)
        self.assertNotIn('strstr(event->topic, "session/end")', MQTT_SOURCE)
        self.assertIn("p2_mqtt_topic_matches", MQTT_SOURCE)
        self.assertIn("P2_MQTT_TOPIC_SESSION_GRANT", MQTT_SOURCE)
        self.assertIn("P2_MQTT_TOPIC_SESSION_END", MQTT_SOURCE)

    def test_grant_callback_consumes_platform_grant(self):
        body = self.function_body(
            EXAMPLE,
            "static void on_mqtt_session_grant(const char *payload, size_t length, void *ctx)\n{",
        )
        self.assertIn("apply_platform_session_grant", body)
        self.assertNotIn("RPC grant remains canonical", body)

    def test_shared_grant_application_stays_platform_authored(self):
        body = self.function_body(
            EXAMPLE,
            "static bool apply_platform_session_grant(const char *payload, size_t length,\n"
            "                                         const char *caller,\n"
            "                                         char *reason_out, size_t reason_size)\n{",
        )
        for field in (
            "device_id",
            "wake_id",
            "session_id",
            "dispatch_id",
            "room",
            "identity",
            "trace_id",
            "expires_at",
        ):
            self.assertIn('"' + field + '"', body)
        self.assertIn("p2_session_grant_apply", body)
        self.assertIn("p2_transport_apply_session_grant", body)
        self.assertIn("time(NULL)", body)
        self.assertIn("ready_deadline_ms", body)
        self.assertNotIn("p2_transport_apply_ready", body)
        self.assertNotIn("p1_media_set_live", body)
        self.assertIn("reject_platform_session_grant", body)
        self.assertIn("Invalid grant JSON", body)
        self.assertIn("Invalid session grant", body)
        reject_body = self.function_body(
            EXAMPLE,
            "static void reject_platform_session_grant(const char *reason, const char *trace_id,\n"
            "                                          char *reason_out, size_t reason_size)\n{",
        )
        self.assertIn("session grant rejected reason=%s trace_id=%s", reject_body)
        self.assertIn("parse_iso8601_utc_epoch", body)
        self.assertIn("cJSON_IsString(expires_at)", body)
        self.assertIn("cJSON_IsNumber(expires_at)", body)

    def test_grant_accepts_platform_iso8601_expiry(self):
        body = self.function_body(
            EXAMPLE,
            "static bool parse_iso8601_utc_epoch(const char *value, uint32_t *out)\n{",
        )
        self.assertIn('"%4u-%2u-%2uT%2u:%2u:%2u"', body)
        self.assertIn("value[19] != 'Z' && value[19] != '.'", body)
        self.assertIn("epoch > UINT32_MAX", body)

    def test_expired_grant_reports_explicit_reason(self):
        self.assertIn("P2_SESSION_GRANT_REASON_EXPIRED", GRANT_SOURCE)
        self.assertIn("P2_SESSION_GRANT_REASON_BAD_PAYLOAD", GRANT_SOURCE)
        body = self.function_body(
            GRANT_SOURCE,
            "p2_session_grant_reason_t p2_session_grant_apply(p2_session_grant_t *grant,\n"
            "                                                  const p2_session_grant_t *candidate,\n"
            "                                                  const char *expected_device_id,\n"
            "                                                  const char *expected_wake_id,\n"
            "                                                  const char *expected_room,\n"
            "                                                  const char *expected_identity,\n"
            "                                                  uint32_t now_sec)\n{",
        )
        self.assertIn("P2_SESSION_GRANT_REASON_EXPIRED", body)

    def test_wake_payload_never_carries_platform_session_fields(self):
        body = self.function_body(
            MQTT_SOURCE,
            "bool p2_mqtt_wake_payload(char *out, size_t out_size, const char *device_id,\n"
            "                          const char *wake_id, uint32_t wake_ts_ms, const char *trace_id)\n{",
        )
        for field in ("session_id", "dispatch_id", "room", "identity"):
            self.assertNotIn('"' + field + '"', body)
        for field in ("device_id", "wake_id", "wake_ts", "trace_id"):
            self.assertIn('"' + field + '"', body)


if __name__ == "__main__":
    unittest.main()
