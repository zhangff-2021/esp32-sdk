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
    def test_cache_window_uses_relative_ttl_semantics(self):
        source = SOURCE.read_text(encoding="utf-8")
        self.assertIn("p2_media_config_remaining_sec", source)
        self.assertIn("elapsed >= config->expires_in", source)
        self.assertNotIn("now_sec >= config->expires_in", source)
        self.assertEqual(numeric_define("P2_MEDIA_CACHE_TTL_SEC"), 43200)
        self.assertEqual(numeric_define("P2_MEDIA_CACHE_HARD_LIMIT_SEC"), 46800)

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


if __name__ == "__main__":
    unittest.main()
