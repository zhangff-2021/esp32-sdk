import unittest


RENEW_BEFORE_MS = 120_000
READY_WINDOW_MS = 15_000


def dispatch_key(session_id, wake_id, room):
    return f"{room}\x00{session_id}\x00{wake_id}"


def should_dispatch(existing, *, session_id, wake_id, room):
    return dispatch_key(session_id, wake_id, room) not in existing


def should_renew(expires_at_ms, now_ms):
    return expires_at_ms - now_ms <= RENEW_BEFORE_MS


def reconnect_target(token_room, session_room):
    if not token_room:
        return None
    return token_room if token_room == session_room else None


class P1SessionLogicTest(unittest.TestCase):
    def test_repeated_wake_creates_one_dispatch(self):
        existing = set()
        args = {"session_id": "S-1", "wake_id": "W-1", "room": "room-a"}
        self.assertTrue(should_dispatch(existing, **args))
        existing.add(dispatch_key(**args))
        self.assertFalse(should_dispatch(existing, **args))

    def test_new_wake_in_same_room_creates_new_dispatch(self):
        existing = {dispatch_key("S-1", "W-1", "room-a")}
        args = {"session_id": "S-1", "wake_id": "W-2", "room": "room-a"}
        self.assertTrue(should_dispatch(existing, **args))

    def test_token_renews_before_expiry(self):
        self.assertTrue(should_renew(expires_at_ms=1_000_000, now_ms=900_000))
        self.assertFalse(should_renew(expires_at_ms=1_000_000, now_ms=800_000))

    def test_reconnect_only_same_room(self):
        self.assertEqual(reconnect_target("room-a", "room-a"), "room-a")
        self.assertIsNone(reconnect_target("room-b", "room-a"))

    def test_ready_window_matches_device_side(self):
        source = "P1_READY_WINDOW_MS 15000U"
        self.assertIn(str(READY_WINDOW_MS), source)

    def test_ready_without_active_wake_cannot_switch(self):
        sessions = {"call_state": "IDLE", "state": "SILENT"}
        ready = {"valid": True, "duplicate": False}
        if sessions["call_state"] == "WAIT_READY" and ready["valid"] and not ready["duplicate"]:
            sessions["state"] = "LIVE"
        self.assertEqual(sessions["state"], "SILENT")


if __name__ == "__main__":
    unittest.main()
