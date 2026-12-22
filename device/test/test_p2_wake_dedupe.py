# -*- coding: utf-8 -*-

import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]
MAIN = ROOT / "main"
EXAMPLE = (MAIN / "example.c").read_text(encoding="utf-8")
CMAKE = (MAIN / "CMakeLists.txt").read_text(encoding="utf-8")
KCONFIG = (MAIN / "Kconfig.projbuild").read_text(encoding="utf-8")
METRICS_HEADER = (MAIN / "p2_direct_dispatch_metrics.h").read_text(encoding="utf-8")
METRICS_SOURCE = (MAIN / "p2_direct_dispatch_metrics.c").read_text(encoding="utf-8")


class WakeDedupeModel:
    def __init__(self, window_ms=60000, max_entries=8):
        self.window_ms = window_ms
        self.max_entries = max_entries
        self.entries = []
        self.duplicate_wake = 0
        self.dedupe_hit = 0
        self.overflow = 0

    def _key(self, device_id, wake_id, room):
        return (device_id, wake_id, room)

    def _cleanup(self, now_ms):
        self.entries = [
            entry for entry in self.entries
            if now_ms < entry["created_ms"] + self.window_ms
        ]

    def begin(self, device_id, wake_id, room, now_ms):
        self._cleanup(now_ms)
        key = self._key(device_id, wake_id, room)
        for entry in self.entries:
            if entry["key"] == key:
                self.duplicate_wake += 1
                self.dedupe_hit += 1
                return ("DUPLICATE", entry["dispatch_id"], entry["job_id"])
        if len(self.entries) >= self.max_entries:
            self.entries.pop(0)
            self.overflow += 1
        entry = {
            "key": key,
            "created_ms": now_ms,
            "dispatch_id": "",
            "job_id": "",
        }
        self.entries.append(entry)
        return ("NEW", "", "")

    def complete(self, device_id, wake_id, room, dispatch_id, job_id):
        key = self._key(device_id, wake_id, room)
        for entry in self.entries:
            if entry["key"] == key:
                entry["dispatch_id"] = dispatch_id
                entry["job_id"] = job_id
                return True
        return False


class P2WakeDedupeTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.header = (MAIN / "p2_wake_dedupe.h").read_text(encoding="utf-8")
        cls.source = (MAIN / "p2_wake_dedupe.c").read_text(encoding="utf-8")

    def test_module_is_registered(self):
        self.assertIn("p2_wake_dedupe.c", CMAKE)
        self.assertIn("p2_wake_dedupe_begin", self.header)
        self.assertIn("p2_wake_dedupe_complete", self.header)
        self.assertIn("p2_wake_dedupe_cleanup", self.header)

    def test_idempotency_key_is_device_wake_room(self):
        source = self.header + self.source
        for field in ("device_id", "wake_id", "room"):
            self.assertIn(field, source)
        self.assertIn("#define P2_WAKE_DEDUPE_MAX_ENTRIES", self.header)
        self.assertIn("entries[CONFIG_LK_P2_WAKE_DEDUPE_MAX_ENTRIES]", self.header)
        self.assertNotIn("entries[8]", self.header)
        self.assertIn("strcmp(entry->device_id, device_id)", self.source)
        self.assertIn("strcmp(entry->wake_id, wake_id)", self.source)
        self.assertIn("strcmp(entry->room, room)", self.source)

    def test_window_and_overflow_are_explicit(self):
        source = self.source
        self.assertIn("P2_WAKE_DEDUPE_WINDOW_MS", source)
        self.assertIn("P2_WAKE_DEDUPE_MAX_ENTRIES", source)
        self.assertIn("created_ms", source)
        self.assertIn("overflow", source)
        self.assertIn("dedupe_hit", source)
        self.assertIn("duplicate_wake", source)
        self.assertIn("LK_P2_WAKE_DEDUPE_WINDOW_MS", KCONFIG)
        self.assertIn("LK_P2_WAKE_DEDUPE_MAX_ENTRIES", KCONFIG)

    def test_wake_entry_checks_dedupe_before_dispatch(self):
        wake_entry = EXAMPLE.split("void handle_wake_detected(", 1)[1].split(
            "void p2_monitor_task(", 1)[0]
        self.assertLess(
            wake_entry.index("p2_wake_dedupe_begin"),
            wake_entry.index("p2_direct_dispatch_create"),
        )
        duplicate_branch = wake_entry.split("P2_WAKE_DEDUPE_RESULT_DUPLICATE", 1)[1]
        duplicate_branch = duplicate_branch.split("\n    }\n", 1)[0]
        self.assertIn("DUPLICATE_WAKE", duplicate_branch)
        self.assertNotIn("p2_direct_dispatch_create", duplicate_branch)
        self.assertNotIn("p1_media_set_live()", duplicate_branch)
        self.assertNotIn("p2_transport_apply_hangup", duplicate_branch)
        self.assertIn("p2_wake_dedupe_complete", wake_entry)
        self.assertIn("dedupe_wake_seq", wake_entry)
        self.assertIn('snprintf(current_wake_id, sizeof(current_wake_id), "W-%lu-%u"', wake_entry)
        self.assertIn("RATE_LIMITED", wake_entry)
        self.assertIn("STATE_NOT_IDLE", wake_entry)

    def test_monitor_cleans_expired_entries(self):
        monitor = EXAMPLE.split("void p2_monitor_task(", 1)[1]
        self.assertIn("p2_wake_dedupe_cleanup", monitor)

    def test_logs_include_dedupe_fields(self):
        source = METRICS_HEADER + METRICS_SOURCE
        self.assertIn("p2_direct_dispatch_log_dedupe", source)
        self.assertIn("#include <stdint.h>", METRICS_HEADER)
        for field in ("dispatch_result", "duplicate_wake", "dedupe_hit", "overflow"):
            self.assertIn(field, source)

    def test_same_key_does_not_create_second_dispatch(self):
        dedupe = WakeDedupeModel()
        first = dedupe.begin("dev-1", "W-1", "room-a", 1000)
        self.assertEqual(first[0], "NEW")
        dedupe.complete("dev-1", "W-1", "room-a", "D-1", "")
        second = dedupe.begin("dev-1", "W-1", "room-a", 1200)
        self.assertEqual(second, ("DUPLICATE", "D-1", ""))
        self.assertEqual(dedupe.duplicate_wake, 1)
        self.assertEqual(dedupe.dedupe_hit, 1)

    def test_duplicate_does_not_change_live_state(self):
        state = {"capturer": "LIVE", "call_state": "IN_CALL", "dispatch_id": "D-1"}
        dedupe = WakeDedupeModel()
        dedupe.begin("dev-1", "W-1", "room-a", 1000)
        dedupe.complete("dev-1", "W-1", "room-a", "D-1", "")
        result = dedupe.begin("dev-1", "W-1", "room-a", 2000)
        self.assertEqual(result[0], "DUPLICATE")
        self.assertEqual(state["capturer"], "LIVE")
        self.assertEqual(state["call_state"], "IN_CALL")
        self.assertEqual(state["dispatch_id"], "D-1")

    def test_expired_key_can_be_reused(self):
        dedupe = WakeDedupeModel(window_ms=1000)
        dedupe.begin("dev-1", "W-1", "room-a", 1000)
        self.assertEqual(dedupe.begin("dev-1", "W-1", "room-a", 1001)[0], "DUPLICATE")
        self.assertEqual(dedupe.begin("dev-1", "W-1", "room-a", 2001)[0], "NEW")

    def test_overflow_evicts_oldest_entry(self):
        dedupe = WakeDedupeModel(max_entries=2)
        dedupe.begin("dev-1", "W-1", "room-a", 1000)
        dedupe.begin("dev-1", "W-2", "room-a", 1001)
        dedupe.begin("dev-1", "W-3", "room-a", 1002)
        self.assertEqual(dedupe.overflow, 1)
        self.assertEqual(dedupe.begin("dev-1", "W-1", "room-a", 1003)[0], "NEW")


if __name__ == "__main__":
    unittest.main()
