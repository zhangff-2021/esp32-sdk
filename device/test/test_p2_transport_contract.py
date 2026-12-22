# -*- coding: utf-8 -*-

import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]
MAIN = ROOT / "main"
HEADER = MAIN / "p2_transport.h"
SOURCE = MAIN / "p2_transport.c"
GRANT_HEADER = MAIN / "p2_session_grant.h"
GRANT_SOURCE = MAIN / "p2_session_grant.c"
CMAKE = MAIN / "CMakeLists.txt"
EXAMPLE = MAIN / "example.c"
KCONFIG = MAIN / "Kconfig.projbuild"
MAIN_SOURCE = MAIN / "main.c"


class P2WakeContractTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.source = (ROOT / "main" / "afe_wake.c").read_text(encoding="utf-8")

    def test_wake_diagnostics_cover_mic_and_ref_peaks(self):
        self.assertIn("mic_peak=%d", self.source)
        self.assertIn("ref_peak=%d", self.source)
        self.assertIn("AEC_MODE_FD_LOW_COST", self.source)
        self.assertIn("aec_filter_length = 4", self.source)


class P2TransportContractTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.header = HEADER.read_text(encoding="utf-8")
        cls.source = SOURCE.read_text(encoding="utf-8")
        cls.grant_header = GRANT_HEADER.read_text(encoding="utf-8")
        cls.grant_source = GRANT_SOURCE.read_text(encoding="utf-8")
        cls.cmake = CMAKE.read_text(encoding="utf-8")
        cls.example = EXAMPLE.read_text(encoding="utf-8")
        cls.kconfig = KCONFIG.read_text(encoding="utf-8")
        cls.main_source = MAIN_SOURCE.read_text(encoding="utf-8")

    def test_transport_skeleton_is_registered_for_build(self):
        self.assertIn("p2_transport.c", self.cmake)
        self.assertIn("p2_session_grant.c", self.cmake)
        self.assertIn("p2_transport_state_init", self.header)
        self.assertIn("p2_transport_begin_wake", self.header)
        self.assertIn("p2_transport_apply_session_grant", self.header)
        self.assertIn("p2_transport_fallback", self.header)
        self.assertIn("p2_transport_apply_ready", self.header)
        self.assertIn("p2_transport_apply_hangup", self.header)
        self.assertIn("p2_transport_apply_ready_timeout", self.header)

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

    def test_explicit_call_states_cover_the_contract(self):
        for state in (
            "P2_CALL_STATE_WAKING",
            "P2_CALL_STATE_WAIT_READY",
            "P2_CALL_STATE_READY",
            "P2_CALL_STATE_IN_CALL",
            "P2_CALL_STATE_HANGING_UP",
            "P2_CALL_STATE_RECONNECTING",
        ):
            self.assertIn(state, self.header)
            self.assertIn(state, self.source)

    def test_hangup_keeps_room_and_returns_capturer_to_silent(self):
        hangup_body = self.source.split("bool p2_transport_apply_hangup", 1)[1]
        hangup_body = hangup_body.split("\n}\n", 1)[0]
        self.assertIn("state->capturer = P2_CAPTURER_SILENT", hangup_body)
        self.assertNotIn("room_kept = false", hangup_body)

    def test_room_kept_only_set_after_connected(self):
        body = self.source.split("bool p2_transport_mark_room_connected", 1)[1]
        self.assertIn("state->room_kept = true", body)
        self.assertIn("p2_transport_mark_room_connected(&p2_transport)", self.example)

    def test_disconnected_clears_room_kept(self):
        body = self.source.split("bool p2_transport_mark_room_disconnected", 1)[1]
        self.assertIn("state->room_kept = false", body)
        self.assertIn("p2_transport_mark_room_disconnected(&p2_transport)", self.example)

    def test_ready_changes_capturer_only_in_wait_ready_direct_transport(self):
        ready_body = self.source.split("bool p2_transport_apply_ready", 1)[1]
        self.assertIn("state->active != P2_TRANSPORT_DIRECT_LIVEKIT", ready_body)
        self.assertIn("state->call_state != P2_CALL_STATE_WAIT_READY", ready_body)
        self.assertIn("state->capturer = P2_CAPTURER_LIVE", ready_body)
        self.assertIn("state->ready_seen", ready_body)

    def test_ready_fields_cover_full_contract(self):
        params = (
            "ready_session_id",
            "ready_wake_id",
            "ready_room",
            "ready_dispatch_id",
            "ready_job_id",
            "ready_agent_identity",
            "ready_trace_id",
        )
        for param in params:
            self.assertIn(param, self.header)
            self.assertIn(param, self.source)
        match_body = self.source.split("bool p2_transport_ready_fields_match", 1)[1]
        self.assertIn("field_set(ready_job_id)", match_body)
        self.assertNotIn("field_equal(ready_job_id, expected->dispatch_id)", match_body)
        self.assertNotIn("expected->job_id", match_body)

    def test_poc_tofu_binding_is_explicit_and_restricted(self):
        self.assertIn("bool ready_caller_bound", self.header)
        self.assertIn("p2_transport_ready_caller_authorized", self.header)
        self.assertIn("config LK_POC_READY_CALLER_TOFU", self.kconfig)
        self.assertIn("[P2][TOFU_BIND]", self.example)
        self.assertIn("POC_ONLY_NOT_PRODUCTION", self.example)
        caller_body = self.source.split("bool p2_transport_ready_caller_authorized", 1)[1]
        self.assertIn("strcmp(caller_identity, ready_agent_identity) != 0", caller_body)

    def test_session_grant_is_platform_authored(self):
        for field in (
            "device_id", "wake_id", "session_id", "dispatch_id",
            "room", "identity", "expires_at", "trace_id",
        ):
            self.assertIn(field, self.grant_header)
        self.assertIn("P2_DEVICE_ID", self.example)
        self.assertNotIn("snprintf(current_session_id", self.example)
        self.assertNotIn("S-%lu", self.example)
        self.assertIn('livekit_room_rpc_register(room_handle, "session_grant", on_session_grant)', self.example)

    def test_ready_without_grant_is_rejected(self):
        self.assertIn("!p2_session_grant_is_valid", self.example)
        self.assertIn("NO_SESSION_GRANT", self.example)

    def test_timeout_is_wired_to_monitor(self):
        self.assertIn("handle_ready_timeout();", self.example)
        self.assertIn("ready_deadline_ms", self.example)
        self.assertIn("P2_READY_TIMEOUT_MS", self.example)

    def test_no_false_disabled_handshake(self):
        self.assertNotIn("if (false &&", self.example)
        self.assertIn("p2_handshake_fetch_media(&media_config)", self.example)
        self.assertIn("static-poc-bypass", self.example)

    def test_fallback_keeps_room_for_gateway_switch(self):
        self.assertIn("state->active = P2_TRANSPORT_GATEWAY", self.source)

    def test_feature_flag_defaults_to_gateway_for_rollback(self):
        self.assertIn("config LK_P2_USE_DIRECT_LIVEKIT", self.kconfig)
        self.assertIn("default n", self.kconfig)
        self.assertIn("CONFIG_LK_P2_USE_DIRECT_LIVEKIT", self.example)

    def test_example_wires_transport_lifecycle(self):
        for text in (
            '#include "p2_transport.h"',
            "p2_transport_state_init(&p2_transport",
            "p2_transport_mark_room_connected(&p2_transport)",
            "p2_transport_begin_wake(&p2_transport",
            "p2_transport_apply_session_grant(&p2_transport",
            "p2_transport_apply_ready(&p2_transport",
            "p2_transport_apply_hangup(&p2_transport)",
            "p2_transport_fallback(&p2_transport",
        ):
            self.assertIn(text, self.example)

    def test_example_logs_transport_state_transitions(self):
        self.assertIn("call_state=%s", self.example)
        self.assertIn("room_kept=%d capturer=%s session_id=%s wake_id=%s room=%s trace_id=%s", self.example)
        self.assertIn('log_p2_transport("configured")', self.example)
        self.assertIn('log_p2_transport("session_grant")', self.example)
        self.assertIn('log_p2_transport("ready")', self.example)
        self.assertIn('end_current_session(P2_SESSION_END_USER_HANGUP, true)', self.example)
        self.assertIn("end_current_session(P2_SESSION_END_ERROR, false)", self.example)

    def test_disconnect_fallback_is_scoped_to_real_failures(self):
        self.assertIn("!leaving_room", self.example)
        self.assertIn("reason != LIVEKIT_FAILURE_REASON_NONE", self.example)

    def test_ready_reasons_are_observable(self):
        self.assertIn("bool stale =", self.example)
        self.assertIn("reason=%s", self.example)
        self.assertIn("P1_READY_REASON_STALE_READY", self.example)
        self.assertIn("P1_READY_REASON_DUPLICATE_READY", self.example)
        self.assertIn("P1_READY_REASON_UNAUTHORIZED", self.example)

    def test_direct_transport_controls_ready_to_live_transition(self):
        ready_to_live = self.example.split("bool transport_accepted = p2_transport_apply_ready", 1)[1]
        media_live_pos = ready_to_live.find("p1_media_set_live()")
        self.assertGreaterEqual(media_live_pos, 0)
        self.assertIn("fallback_reason=%s", self.example)
        self.assertIn("capturer=%s", self.example)


if __name__ == "__main__":
    unittest.main()
