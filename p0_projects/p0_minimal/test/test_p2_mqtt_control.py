# -*- coding: utf-8 -*-

import json
import pathlib
import unittest


MAIN = pathlib.Path(__file__).resolve().parents[1] / "main"
SOURCE = MAIN / "p2_mqtt.c"
HEADER = MAIN / "p2_mqtt.h"
CMAKE = MAIN / "CMakeLists.txt"
COMPONENT = MAIN / "idf_component.yml"


def wake_payload(device_id, wake_id, wake_ts, trace_id):
    return {
        "device_id": device_id,
        "wake_id": wake_id,
        "wake_ts": wake_ts,
        "trace_id": trace_id,
    }


class P2MqttControlTest(unittest.TestCase):
    def test_module_is_registered_with_mqtt_dependency(self):
        cmake = CMAKE.read_text(encoding="utf-8")
        component = COMPONENT.read_text(encoding="utf-8")
        example = (MAIN / "example.c").read_text(encoding="utf-8")
        kconfig = (MAIN / "Kconfig.projbuild").read_text(encoding="utf-8")
        self.assertIn("p2_mqtt.c", cmake)
        self.assertIn("espressif/mqtt", component)
        self.assertIn("config LK_P2_USE_MQTT_CONTROL", kconfig)
        self.assertIn("p2_mqtt_start", example)
        self.assertIn("p2_mqtt_publish_wake", example)
        self.assertTrue((MAIN / "p2_mqtt_ca.pem").exists())

    def test_client_uses_mqtt_311_and_tls_verification(self):
        source = SOURCE.read_text(encoding="utf-8")
        self.assertIn("MQTT_PROTOCOL_V_3_1_1", source)
        self.assertIn(".broker.address.uri = s_config.endpoint", source)
        self.assertIn(".broker.verification.certificate = certificate", source)
        self.assertIn(".broker.verification.skip_cert_common_name_check = false", source)
        self.assertIn(".credentials.client_id = s_config.client_id", source)
        self.assertIn(".credentials.username = s_config.username", source)
        self.assertIn(".credentials.authentication.password = s_config.password", source)
        self.assertNotIn('ESP_LOGI(TAG, "%s", config->password)', source)

    def test_endpoint_must_be_mqtts(self):
        source = SOURCE.read_text(encoding="utf-8")
        self.assertIn('strncmp(endpoint, "mqtts://", 8)', source)

    def test_device_topics_are_exact(self):
        header = HEADER.read_text(encoding="utf-8")
        source = SOURCE.read_text(encoding="utf-8")
        for topic in (
            "platform/{device_id}/session/grant",
            "platform/{device_id}/token/grant",
            "platform/{device_id}/session/ready",
            "platform/{device_id}/session/end",
            "device/{device_id}/wake",
            "device/{device_id}/hangup",
            "device/{device_id}/token/request",
        ):
            self.assertIn(topic, header)
        for constant in (
            "P2_MQTT_TOPIC_SESSION_GRANT",
            "P2_MQTT_TOPIC_TOKEN_GRANT",
            "P2_MQTT_TOPIC_SESSION_READY",
            "P2_MQTT_TOPIC_SESSION_END",
        ):
            self.assertIn(constant, source)
        self.assertIn("SUBSCRIBE_PATTERNS", source)
        self.assertNotIn("esp_mqtt_client_subscribe(s_client, s_config.subscribe_topic, 1)", source)

    def test_wake_payload_only_contains_device_owned_fields(self):
        payload = wake_payload("dev-1", "W-1", 123, "trace-1")
        self.assertEqual(payload, {
            "device_id": "dev-1",
            "wake_id": "W-1",
            "wake_ts": 123,
            "trace_id": "trace-1",
        })
        source = SOURCE.read_text(encoding="utf-8")
        start = source.index("bool p2_mqtt_wake_payload(")
        end = source.index("bool p2_mqtt_publish_hangup(", start)
        wake_body = source[start:end]
        for field in ("device_id", "wake_id", "wake_ts", "trace_id"):
            self.assertIn('"' + field + '"', wake_body)
        for forbidden in ("session_id", "dispatch_id", "room", "identity"):
            self.assertNotIn('"' + forbidden + '"', wake_body)

    def test_suback_rejection_keeps_connection_and_uses_backoff(self):
        source = SOURCE.read_text(encoding="utf-8")
        self.assertIn("SUBACK rejected", source)
        self.assertIn("p2_mqtt_retry_at_ms", source)
        self.assertNotIn("esp_mqtt_client_reconnect", source)

    def test_start_validates_topic_before_copying_config(self):
        source = SOURCE.read_text(encoding="utf-8")
        body = source.split("esp_err_t p2_mqtt_start(", 1)[1].split("esp_err_t p2_mqtt_stop(", 1)[0]
        validation = body.index("p2_mqtt_topic(")
        assignment = body.index("s_config = *config;")
        self.assertLess(validation, assignment)

    def test_connected_logs_subscribed_topic(self):
        source = SOURCE.read_text(encoding="utf-8")
        self.assertIn("subscriptions queued count=%u", source)
        self.assertIn("subscribed topic=%s", source)


if __name__ == "__main__":
    unittest.main()
