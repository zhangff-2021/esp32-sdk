# -*- coding: utf-8 -*-

import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]
MAIN = ROOT / "main"
HEADER = MAIN / "p2_direct_dispatch_metrics.h"
SOURCE = MAIN / "p2_direct_dispatch_metrics.c"
CMakeLists = MAIN / "CMakeLists.txt"
DOC = ROOT.parent / "docs" / "poc-results" / "P2-DIRECT-DISPATCH-METRICS-CONTRACT.md"


class P2DirectDispatchMetricsContractTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.header = HEADER.read_text(encoding="utf-8")
        cls.source = SOURCE.read_text(encoding="utf-8")
        cls.cmake = CMakeLists.read_text(encoding="utf-8")
        cls.doc = DOC.read_text(encoding="utf-8")

    def test_module_is_registered_for_build(self):
        self.assertIn("p2_direct_dispatch_metrics.c", self.cmake)
        self.assertIn("p2_direct_dispatch_metric_name", self.header)
        self.assertIn("p2_direct_dispatch_log_stage", self.header)

    def test_trace_and_dispatch_fields_are_frozen(self):
        for field in (
            "trace_id",
            "wake_id",
            "device_id",
            "room",
            "identity",
            "dispatch_id",
            "job_id",
            "agent_identity",
            "dispatch_result",
            "failure_reason",
        ):
            self.assertIn(field, self.source)
            self.assertIn(field, self.doc)

    def test_required_stage_names_are_frozen(self):
        for stage in (
            "WAKE_TO_CREATE_DISPATCH",
            "CREATE_DISPATCH_TO_AGENT_JOINED",
            "AGENT_JOINED_TO_FIRST_UPLINK",
            "WAKE_TO_LIVE",
            "WAKE_TO_FIRST_RESPONSE",
        ):
            self.assertIn(stage, self.source)
            self.assertIn(stage, self.doc)

    def test_job_id_is_optional_from_create_dispatch(self):
        self.assertIn("job_id may be unavailable when CreateDispatch returns", self.doc)
        self.assertIn("job_id", self.source)

    def test_time_sources_are_explicit(self):
        self.assertIn("device monotonic", self.doc)
        self.assertIn("server time", self.doc)
        self.assertIn("do not subtract device and server wall clocks", self.doc)

    def test_operational_fields_are_defined(self):
        for field in (
            "duplicate_wake",
            "dedupe_hit",
            "retry_count",
            "timeout_ms",
            "token_remaining_s",
            "reconnect_count",
            "wifi_rssi",
            "internal_free",
            "psram_free",
            "stack_high_water",
        ):
            self.assertIn(field, self.doc)

    def test_agent_ready_is_observability_only(self):
        self.assertIn("agent_ready is observability only", self.doc)
        self.assertIn("does not gate SILENT to LIVE", self.doc)
        self.assertIn("agent_joined", self.doc)
        self.assertIn("model_ready", self.doc)

    def test_log_summary_is_redacted(self):
        self.assertNotIn("token=%s", self.source)
        self.assertNotIn("secret=%s", self.source)
        self.assertNotIn("Authorization", self.source)
        self.assertIn("trace_id=%s", self.source)
        self.assertIn("dispatch_id=%s", self.source)
        self.assertIn("wake_id=%s", self.source)
        self.assertIn("dispatch_result=%s", self.source)
        self.assertIn("failure_reason=%s", self.source)
        self.assertIn("elapsed_ms=%lu", self.source)


if __name__ == "__main__":
    unittest.main()
