import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
MEDIA_SOURCE = ROOT / "main" / "media.c"
EXAMPLE_SOURCE = ROOT / "main" / "example.c"
READY_WINDOW_MS = 15_000


def ready_accepted(signal, session, now_ms):
    missing = (
        signal["session_id"] != session["session_id"]
        or signal["wake_id"] != session["wake_id"]
        or signal["room"] != session["room"]
    )
    age = signal["received_at_ms"] - session["wake_ms"]
    return not missing and 0 <= age <= READY_WINDOW_MS and now_ms >= signal["received_at_ms"]


def ready_duplicate(signal, accepted):
    return (
        signal["session_id"] == accepted["session_id"]
        and signal["wake_id"] == accepted["wake_id"]
    )


def next_state(current, valid_ready, duplicate_ready):
    if current == "SILENT" and valid_ready and not duplicate_ready:
        return "LIVE"
    return current


class P1LogicTest(unittest.TestCase):
    def setUp(self):
        self.session = {
            "session_id": "S-1",
            "wake_id": "W-1",
            "room": "room-a",
            "wake_ms": 1000,
        }

    def signal(self, **overrides):
        signal = {
            "session_id": "S-1",
            "wake_id": "W-1",
            "room": "room-a",
            "received_at_ms": 2000,
        }
        signal.update(overrides)
        return signal

    def test_matching_ready_is_accepted(self):
        self.assertTrue(ready_accepted(self.signal(), self.session, 5000))

    def test_old_ready_is_rejected(self):
        signal = self.signal(session_id="S-0", wake_id="W-0")
        self.assertFalse(ready_accepted(signal, self.session, 5000))

    def test_wrong_room_is_rejected(self):
        signal = self.signal(room="room-b")
        self.assertFalse(ready_accepted(signal, self.session, 5000))

    def test_late_ready_is_rejected(self):
        signal = self.signal(received_at_ms=20000)
        self.assertFalse(ready_accepted(signal, self.session, 20000))

    def test_duplicate_ready_is_detected(self):
        self.assertTrue(ready_duplicate(self.signal(), self.signal(received_at_ms=3000)))

    def test_valid_unique_ready_switches_silent_to_live(self):
        self.assertEqual(next_state("SILENT", True, False), "LIVE")

    def test_duplicate_ready_does_not_switch(self):
        self.assertEqual(next_state("SILENT", True, True), "SILENT")

    def test_media_has_two_state_capturer_source(self):
        source = MEDIA_SOURCE.read_text(encoding="utf-8")
        self.assertIn("P1_STATE_SILENT", source)
        self.assertIn("P1_STATE_LIVE", source)
        self.assertIn("p1_media_set_live", source)
        self.assertNotIn("P1_STATE_REPLAY", source)
        self.assertIn("memset(frame->data, 0, frame->size)", source)

    def test_example_registers_ready_rpc(self):
        source = EXAMPLE_SOURCE.read_text(encoding="utf-8")
        self.assertIn('livekit_room_rpc_register(room_handle, "agent_ready"', source)
        self.assertIn('livekit_room_rpc_register(room_handle, "session_grant"', source)
        self.assertIn("p1_ready_is_duplicate", source)
        self.assertIn("NO_ACTIVE_WAKE", source)
        self.assertIn("NO_SESSION_GRANT", source)
        self.assertIn("session_id", source)
        self.assertIn("wake_id", source)
        self.assertIn("received_at_ms", source)
        self.assertIn("p1_ready_accept", source)
        self.assertNotIn("on_participant_info", source)

    def test_example_uses_booting_and_connecting_room_states(self):
        source = (ROOT / "main" / "p2_transport.h").read_text(encoding="utf-8")
        self.assertIn("P2_CALL_STATE_BOOTING", source)
        self.assertIn("P2_CALL_STATE_CONNECTING_ROOM", source)


class P2GainContractTest(unittest.TestCase):
    def test_afe_applies_device_microphone_and_reference_gain(self):
        source = (ROOT / "main" / "afe_wake.c").read_text(encoding="utf-8")
        self.assertIn("esp_codec_dev_set_in_channel_gain", source)
        self.assertIn("ESP_CODEC_DEV_MAKE_CHANNEL_MASK(0)", source)
        self.assertIn("ESP_CODEC_DEV_MAKE_CHANNEL_MASK(2)", source)
        self.assertIn("30.0f", source)


if __name__ == "__main__":
    unittest.main()
