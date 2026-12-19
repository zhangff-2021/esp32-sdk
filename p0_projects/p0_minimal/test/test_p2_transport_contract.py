# -*- coding: utf-8 -*-

import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]
MAIN = ROOT / "main"
HEADER = MAIN / "p2_transport.h"
SOURCE = MAIN / "p2_transport.c"
CMAKE = MAIN / "CMakeLists.txt"
EXAMPLE = MAIN / "example.c"
KCONFIG = MAIN / "Kconfig.projbuild"


class P2TransportContractTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.header = HEADER.read_text(encoding="utf-8")
        cls.source = SOURCE.read_text(encoding="utf-8")
        cls.cmake = CMAKE.read_text(encoding="utf-8")
        cls.example = EXAMPLE.read_text(encoding="utf-8")
        cls.kconfig = KCONFIG.read_text(encoding="utf-8")

    def test_transport_skeleton_is_registered_for_build(self):
        self.assertIn("p2_transport.c", self.cmake)
        self.assertIn("p2_transport_state_init", self.header)
        self.assertIn("p2_transport_fallback", self.header)
        self.assertIn("p2_transport_apply_ready", self.header)
        self.assertIn("p2_transport_apply_hangup", self.header)
        self.assertIn("p2_transport_apply_ready_timeout", self.header)
        self.assertIn("p2_transport_session_init", self.header)

    def test_p2_transport_includes_stdio_for_snprintf(self):
        self.assertIn("#include <stdio.h>", self.source)

    def test_gateway_fallback_reasons_are_explicit(self):
        for reason in (
            "P2_TRANSPORT_REASON_CONNECT_FAILED",
            "P2_TRANSPORT_REASON_READY_TIMEOUT",
            "P2_TRANSPORT_REASON_TOKEN_FAILED",
        ):
            self.assertIn(reason, self.header)
            self.assertIn(reason, self.source)

    def test_stage_a_only_has_silent_and_live_capturer(self):
        self.assertIn("P2_CAPTURER_SILENT", self.header)
        self.assertIn("P2_CAPTURER_LIVE", self.header)
        self.assertNotIn("P2_CAPTURER_REPLAY", self.header)
        self.assertNotIn("P2_CAPTURER_REPLAY", self.source)

    def test_hangup_keeps_room_and_returns_capturer_to_silent(self):
        self.assertIn("state->room_kept = true", self.source)
        self.assertIn("state->capturer = P2_CAPTURER_SILENT", self.source)
        hangup_body = self.source.split("bool p2_transport_apply_hangup", 1)[1]
        self.assertNotIn("room_kept = false", hangup_body)

    def test_ready_changes_capturer_only_in_direct_transport(self):
        self.assertIn("state->active != P2_TRANSPORT_DIRECT_LIVEKIT", self.source)
        self.assertIn("state->capturer = P2_CAPTURER_LIVE", self.source)
        self.assertIn("state->ready_seen", self.source)

    def test_ready_field_match_helper_is_available_for_upstream_validation(self):
        self.assertIn("p2_transport_ready_fields_match", self.header)
        self.assertIn("p2_transport_ready_fields_match", self.source)
        self.assertIn("current_session_id", self.header)
        self.assertIn("current_wake_id", self.header)
        self.assertIn("current_room", self.header)
        self.assertIn("p2_transport_ready_fields_match(session_id, wake_id, room", self.source)

    def test_fallback_keeps_room_for_gateway_switch(self):
        self.assertIn("state->active = P2_TRANSPORT_GATEWAY", self.source)
        self.assertIn("state->room_kept = true", self.source)

    def test_feature_flag_defaults_to_gateway_for_rollback(self):
        self.assertIn("config LK_P2_USE_DIRECT_LIVEKIT", self.kconfig)
        self.assertIn("default n", self.kconfig)
        self.assertIn("CONFIG_LK_P2_USE_DIRECT_LIVEKIT", self.example)

    def test_example_wires_transport_lifecycle(self):
        for text in (
            '#include "p2_transport.h"',
            "p2_transport_state_init(&p2_transport",
            "p2_transport_session_init(&p2_transport",
            "p2_transport_apply_ready(&p2_transport",
            "p2_transport_apply_hangup(&p2_transport",
            "p2_transport_fallback(&p2_transport",
        ):
            self.assertIn(text, self.example)

    def test_example_logs_transport_state_transitions(self):
        self.assertIn('"[P2] transport %s active=%s configured=%s fallback_reason=%s room_kept=%d capturer=%s session_id=%s wake_id=%s room=%s trace_id=%s"', self.example)
        self.assertIn("session_id=%s wake_id=%s room=%s trace_id=%s", self.example)
        self.assertIn('log_p2_transport("configured")', self.example)
        self.assertIn('log_p2_transport("ready")', self.example)
        self.assertIn('log_p2_transport("hangup")', self.example)
        self.assertIn('log_p2_transport("ready_timeout")', self.example)

    def test_disconnect_fallback_is_scoped_to_real_failures(self):
        self.assertIn("!leaving_room", self.example)
        self.assertIn("reason != LIVEKIT_FAILURE_REASON_NONE", self.example)

    def test_ready_reasons_are_observable(self):
        self.assertIn("bool stale =", self.example)
        self.assertIn("stale=%d", self.example)
        self.assertIn("P1_READY_REASON_STALE_READY", self.example)
        self.assertIn("P1_READY_REASON_DUPLICATE_READY", self.example)
        self.assertIn("P1_READY_REASON_UNAUTHORIZED", self.example)

    def test_direct_transport_controls_ready_to_live_transition(self):
        ready_to_live = self.example.split("if (p2_transport.active == P2_TRANSPORT_DIRECT_LIVEKIT", 1)[1]
        media_live_pos = ready_to_live.find("p1_media_set_live()")
        guard_pos = ready_to_live.find("p2_transport_apply_ready")
        self.assertGreaterEqual(media_live_pos, 0)
        self.assertGreaterEqual(guard_pos, 0)
        self.assertLess(guard_pos, media_live_pos)
        self.assertIn("fallback_reason=%s", self.example)
        self.assertIn("capturer=%s", self.example)


if __name__ == "__main__":
    unittest.main()
