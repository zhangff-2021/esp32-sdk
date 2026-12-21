# -*- coding: utf-8 -*-

import pathlib
import re
import unittest


MAIN = pathlib.Path(__file__).resolve().parents[1] / "main"
SOURCE = MAIN / "p2_media_config.c"
HEADER = MAIN / "p2_media_config.h"


def numeric_define(name: str) -> int:
    text = HEADER.read_text(encoding="utf-8")
    match = re.search(rf"#define\s+{name}\s+(\d+)u?", text)
    if match is None:
        raise AssertionError(f"missing define {name}")
    return int(match.group(1))


class P2MediaConfigTest(unittest.TestCase):
    @staticmethod
    def media_source() -> str:
        return SOURCE.read_text(encoding="utf-8")

    def test_direct_response_does_not_require_websocket_and_parses_mqtt(self):
        source = self.media_source()
        self.assertIn("p2_mqtt_configuration_t", source)
        for field in ("endpoint", "client_id", "username", "password", "publish_topic", "subscribe_topic"):
            self.assertIn('"' + field + '"', source)
        direct_parse = source.split("bool p2_media_config_parse(", 1)[1].split("bool p2_media_config_parse_gateway(", 1)[0]
        self.assertNotIn("websocket", direct_parse)
        self.assertIn("parsed.mode = P2_HANDSHAKE_MODE_DIRECT", direct_parse)
        self.assertIn('strcmp(mode, "direct") == 0', direct_parse)
        self.assertIn('strcmp(impl, "sdk") == 0', direct_parse)

    def test_gateway_response_seam_is_preserved_without_media(self):
        source = (MAIN / "p2_handshake.c").read_text(encoding="utf-8")
        config_source = self.media_source()
        header_source = HEADER.read_text(encoding="utf-8")
        self.assertIn('"websocket"', config_source)
        self.assertIn("P2_HANDSHAKE_MODE_GATEWAY", header_source)
        self.assertIn("P2_HANDSHAKE_MODE_DIRECT", header_source)
        self.assertIn("output->mode == P2_HANDSHAKE_MODE_DIRECT", source)
        self.assertNotIn("response.media", source)
        self.assertNotIn("response->media", source)
        gateway_parse = self.media_source().split("bool p2_media_config_parse_gateway(", 1)[1]
        self.assertIn('"expires_in"', gateway_parse)
        self.assertIn('"url"', gateway_parse)

    def test_direct_gateway_shape_conflicts_are_rejected(self):
        source = self.media_source()
        self.assertIn("P2_HANDSHAKE_SHAPE_MIXED", source)
        self.assertIn("websocket_present", source)
        self.assertIn("media_present", source)
        self.assertIn("P2_HANDSHAKE_SHAPE_INVALID", source)

    def test_handshake_logs_never_emit_secret_material(self):
        source = (MAIN / "p2_handshake.c").read_text(encoding="utf-8")
        log_lines = [line for line in source.splitlines() if "ESP_LOG" in line]
        log_source = "\n".join(log_lines)
        for forbidden in (
            'ESP_LOGI(TAG, "%s", response',
            "ESP_LOGI(TAG, \"%s\", body)",
        ):
            self.assertNotIn(forbidden, log_source)
        self.assertNotIn("mqtt.password", log_source)
        self.assertNotIn("P2_DEVICE_PSK", log_source)

    def test_cache_window_uses_relative_ttl_semantics(self):
        source = SOURCE.read_text(encoding="utf-8")
        self.assertIn("p2_media_config_remaining_sec", source)
        self.assertIn("elapsed >= config->expires_in", source)
        self.assertNotIn("now_sec >= config->expires_in", source)
        self.assertEqual(numeric_define("P2_MEDIA_CACHE_TTL_SEC"), 43200)
        self.assertEqual(numeric_define("P2_MEDIA_CACHE_HARD_LIMIT_SEC"), 46800)
        self.assertEqual(numeric_define("P2_MEDIA_SCHEMA_VERSION"), 2)

    def test_static_media_bypass_keeps_direct_mode(self):
        source = self.media_source()
        static_parse = source.split("bool p2_media_config_use_static(", 1)[1]
        self.assertIn("output->mode = P2_HANDSHAKE_MODE_DIRECT", static_parse)
        self.assertIn("#ifndef CONFIG_LK_P2_ALLOW_STATIC_MEDIA_BYPASS", static_parse)
        self.assertIn("return false;", static_parse.split("#ifndef CONFIG_LK_P2_ALLOW_STATIC_MEDIA_BYPASS", 1)[1])

    def test_cache_jwt_room_and_identity_must_match(self):
        source = self.media_source()
        self.assertIn("bool p2_media_config_token_matches", source)
        self.assertIn('jwt_claim_matches(config->token, "video", "room", config->room)', source)
        self.assertIn('jwt_claim_matches(config->token, NULL, "sub", config->identity)', source)
        example = (MAIN / "example.c").read_text(encoding="utf-8")
        self.assertIn("p2_media_config_token_matches(&media_config)", example)
        self.assertIn("[P2] media config cache JWT mismatch; clearing cache", example)
        self.assertIn("p2_media_config_cache_clear();", example)

    def test_cache_persists_through_nvs_blob(self):
        source = SOURCE.read_text(encoding="utf-8")
        self.assertIn("nvs_set_blob(handle, P2_NVS_KEY, config, sizeof(*config))", source)
        self.assertIn("nvs_get_blob(handle, P2_NVS_KEY, output, &length)", source)
        self.assertIn("nvs_commit(handle)", source)
        self.assertIn("nvs_erase_key(handle, P2_NVS_KEY)", source)

    def test_parse_requires_direct_sdk_transport_and_media_fields(self):
        source = SOURCE.read_text(encoding="utf-8")
        for field in ("transport", "media", "endpoint", "room", "identity", "token", "expires_in"):
            self.assertIn(f'"{field}"', source)

    def test_https_handshake_attaches_trusted_certificate_bundle(self):
        source = (MAIN / "p2_handshake.c").read_text(encoding="utf-8")
        self.assertIn('#include "esp_crt_bundle.h"', source)
        self.assertIn(".crt_bundle_attach = esp_crt_bundle_attach", source)

    def test_handshake_collects_body_during_perform(self):
        source = (MAIN / "p2_handshake.c").read_text(encoding="utf-8")
        self.assertIn(".event_handler = handshake_http_event_handler", source)
        self.assertIn("HTTP_EVENT_ON_DATA", source)
        self.assertNotIn("esp_http_client_read(client", source)


if __name__ == "__main__":
    unittest.main()
