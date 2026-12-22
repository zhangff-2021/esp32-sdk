# -*- coding: utf-8 -*-

import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]
MAIN = ROOT / "main"
KCONFIG = (MAIN / "Kconfig.projbuild").read_text(encoding="utf-8")
SDKCONFIG_DEFAULTS = (ROOT / "sdkconfig.defaults").read_text(encoding="utf-8")
EXAMPLE = (MAIN / "example.c").read_text(encoding="utf-8")
HANDSHAKE = (MAIN / "p2_handshake.c").read_text(encoding="utf-8")
HANDSHAKE_HEADER = (MAIN / "p2_handshake.h").read_text(encoding="utf-8")
MEDIA_HEADER = (MAIN / "p2_media_config.h").read_text(encoding="utf-8")
TRANSPORT = (MAIN / "p2_transport.c").read_text(encoding="utf-8")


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
        if not line.endswith(";"):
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


class P2TokenRenewalReconnectTest(unittest.TestCase):

    def test_renewal_config_is_bounded(self):
        for option in (
            "config LK_P2_TOKEN_REFRESH_MARGIN_SEC",
            "config LK_P2_RECONNECT_MAX_ATTEMPTS",
            "config LK_P2_RECONNECT_BACKOFF_MS",
        ):
            self.assertIn(option, KCONFIG)

    def test_handshake_accepts_request_id(self):
        normalized_header = " ".join(HANDSHAKE_HEADER.split())
        self.assertIn(
            "bool p2_handshake_fetch_media_with_request(p2_media_config_t *output, "
            "const char *request_id, const char *trace_id)",
            normalized_header,
        )
        self.assertIn("p2_handshake_fetch_media_with_request", HANDSHAKE)
        self.assertIn('cJSON_AddStringToObject(request, "request_id", request_id)', HANDSHAKE)
        self.assertIn('cJSON_AddStringToObject(request, "trace_id", trace_id)', HANDSHAKE)

    def test_renewal_uses_handshake_not_mqtt(self):
        renewal = function_body(EXAMPLE, "static bool renew_media_token(")
        self.assertIn("p2_handshake_fetch_media_with_request", renewal)
        self.assertNotIn("p2_mqtt", renewal)
        self.assertNotIn("token/grant", renewal)

    def test_renewal_requires_same_room_identity_and_jwt_match(self):
        renewal = function_body(EXAMPLE, "static bool renew_media_token(")
        self.assertIn("strcmp(candidate.room, media_config.room)", renewal)
        self.assertIn("strcmp(candidate.identity, media_config.identity)", renewal)
        self.assertIn("p2_media_config_token_matches(&candidate)", renewal)
        self.assertIn("p2_media_config_cache_save(&media_config)", renewal)

    def test_renewal_events_are_observability_only(self):
        renew_handler = function_body(EXAMPLE, "static void handle_token_renewal(")
        reconnect_handler = function_body(EXAMPLE, "static void handle_reconnect_retry(")
        for body in (renew_handler, reconnect_handler):
            self.assertNotIn("p1_media_set_live", body)
            self.assertNotIn("p2_transport_apply_direct_dispatch", body)
            self.assertNotIn("accepted_ready", body)

    def test_reconnect_uses_backoff_and_same_room_handle(self):
        scheduler = function_body(EXAMPLE, "static bool schedule_reconnect_attempt(")
        reconnect = function_body(EXAMPLE, "static void handle_reconnect_retry(")
        backoff = function_body(EXAMPLE, "static uint64_t bounded_backoff_ms(")
        self.assertIn("reconnect_attempts", scheduler)
        self.assertIn("CONFIG_LK_P2_RECONNECT_MAX_ATTEMPTS", scheduler)
        self.assertIn("CONFIG_LK_P2_RECONNECT_BACKOFF_MS", backoff)
        self.assertIn("bounded_backoff_ms(reconnect_attempts)", scheduler)
        self.assertIn("reconnect_pending", scheduler)
        self.assertIn("reconnect_pending", reconnect)
        self.assertIn("livekit_room_connect", reconnect)
        self.assertNotIn("livekit_room_create", reconnect)
        self.assertNotIn("livekit_room_destroy", reconnect)
        self.assertNotIn("join_room", reconnect)
        self.assertIn("p2_transport_mark_room_reconnecting(&p2_transport)", scheduler)

    def test_reconnect_transition_does_not_require_room_kept(self):
        reconnect = function_body(TRANSPORT, "bool p2_transport_mark_room_reconnecting(")
        self.assertNotIn("state->room_kept)", reconnect)
        self.assertIn("state->room_kept = false", reconnect)
        self.assertIn("state->call_state = P2_CALL_STATE_RECONNECTING", reconnect)

    def test_handshake_does_not_cache_candidate_before_validation(self):
        handshake = function_body(
            HANDSHAKE,
            "bool p2_handshake_fetch_media_with_request(",
        )
        join_room = function_body(EXAMPLE, "void join_room(")
        renewal = function_body(EXAMPLE, "static bool renew_media_token(")
        self.assertNotIn("p2_media_config_cache_save", handshake)
        self.assertIn("p2_media_config_cache_save(&media_config)", join_room)
        self.assertIn("p2_media_config_cache_save(&media_config)", renewal)

    def test_expired_token_can_still_enter_renewal_path(self):
        renewal_handler = function_body(EXAMPLE, "static void handle_token_renewal(")
        self.assertNotIn("token_expires_monotonic_ms == 0", renewal_handler)
        self.assertIn("token_refresh_due(now_ms)", renewal_handler)

    def test_retry_bursts_cooldown_instead_of_stopping_forever(self):
        scheduler = function_body(EXAMPLE, "static bool schedule_reconnect_attempt(")
        renewal_handler = function_body(EXAMPLE, "static void handle_token_renewal(")
        self.assertIn("P2_RETRY_COOLDOWN_MS", scheduler)
        self.assertIn("reconnect_attempts = 0", scheduler)
        self.assertIn("P2_RETRY_COOLDOWN_MS", renewal_handler)
        self.assertIn("token_renewal_attempts = 0", renewal_handler)

    def test_renewal_request_id_is_reused_until_success(self):
        renewal = function_body(EXAMPLE, "static bool renew_media_token(")
        self.assertIn("if (token_request_id[0] == '\\0')", renewal)
        self.assertIn("token_request_id[0] = '\\0'", renewal)
        self.assertIn("token_trace_id[0] = '\\0'", renewal)

    def test_renewal_does_not_derive_deadline_from_wall_clock(self):
        renewal = function_body(EXAMPLE, "static bool renew_media_token(")
        self.assertNotIn("time(NULL)", renewal)
        self.assertIn("set_token_deadline_from_expires_in(media_config.expires_in)", renewal)

    def test_ready_cannot_switch_during_reconnect(self):
        ready = function_body(EXAMPLE, "static void on_agent_ready(")
        state = function_body(EXAMPLE, "static void on_state_changed(")
        self.assertIn("LIVEKIT_CONNECTION_STATE_RECONNECTING", state)
        self.assertIn("end_current_session(P2_SESSION_END_DISCONNECTED, false)", state)
        self.assertIn("p2_transport_mark_room_reconnecting(&p2_transport)", state)
        self.assertIn("p2_transport.call_state == P2_CALL_STATE_RECONNECTING", ready)
        self.assertIn("ROOM_NOT_CONNECTED", ready)

    def test_bad_token_forces_renewal_before_reconnect(self):
        state = function_body(EXAMPLE, "static void on_state_changed(")
        reconnect = function_body(EXAMPLE, "static void handle_reconnect_retry(")
        self.assertIn("LIVEKIT_FAILURE_REASON_BAD_TOKEN", state)
        self.assertIn("LIVEKIT_FAILURE_REASON_UNAUTHORIZED", state)
        self.assertIn("force_token_renewal = true", state)
        self.assertIn("force_token_renewal || token_refresh_due(now_ms)", reconnect)

    def test_sdk_internal_retry_is_disabled_for_app_owned_reconnect(self):
        self.assertIn("CONFIG_LK_MAX_RETRIES=0", SDKCONFIG_DEFAULTS)

    def test_token_deadline_uses_monotonic_clock(self):
        renewal = function_body(EXAMPLE, "static bool renew_media_token(")
        renewal_handler = function_body(EXAMPLE, "static void handle_token_renewal(")
        deadline = function_body(EXAMPLE, "static void update_token_deadline(")
        self.assertIn("set_token_deadline_from_expires_in", renewal)
        self.assertIn("token_refresh_due(now_ms)", renewal_handler)
        self.assertIn("token_expires_monotonic_ms", deadline)
        self.assertIn("monotonic_ms64()", deadline)
        self.assertNotIn("token_renewal_due_sec", EXAMPLE)

    def test_logs_are_redacted_and_have_request_trace_fields(self):
        source = EXAMPLE + HANDSHAKE
        for field in ("request_id", "trace_id", "token_remaining_s", "reconnect_count"):
            self.assertIn(field, source)
        log_lines = "\n".join(
            line for line in source.splitlines()
            if "ESP_LOG" in line or "printf(" in line and "snprintf(" not in line
        )
        for forbidden in ('token=%s', 'jwt=%s', 'authorization=%s', 'P2_DEVICE_PSK'):
            self.assertNotIn(forbidden, log_lines)

    def test_media_config_has_trace_and_request_metadata(self):
        self.assertIn("char trace_id[64]", MEDIA_HEADER)
        self.assertIn("char last_request_id[64]", MEDIA_HEADER)


if __name__ == "__main__":
    unittest.main()
