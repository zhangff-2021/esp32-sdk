# -*- coding: utf-8 -*-

import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]
MAIN = ROOT / "main"


class P2DirectDispatchLoopTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.cmake = (MAIN / "CMakeLists.txt").read_text(encoding="utf-8")
        cls.kconfig = (MAIN / "Kconfig.projbuild").read_text(encoding="utf-8")
        cls.example = (MAIN / "example.c").read_text(encoding="utf-8")
        cls.transport_header = (MAIN / "p2_transport.h").read_text(encoding="utf-8")
        cls.transport_source = (MAIN / "p2_transport.c").read_text(encoding="utf-8")

    def test_direct_dispatch_client_module_is_registered(self):
        self.assertIn("p2_direct_dispatch.c", self.cmake)

    def test_direct_dispatch_uses_restricted_credential_boundary(self):
        source = (MAIN / "p2_direct_dispatch.c").read_text(encoding="utf-8")
        source += (MAIN / "p2_direct_dispatch.h").read_text(encoding="utf-8")
        self.assertIn("p2_dispatch_credential_allows", source)
        self.assertIn("P2_DISPATCH_CREDENTIAL_KIND_RESTRICTED", source)
        self.assertIn("CONFIG_LK_P2_DIRECT_DISPATCH", source)
        self.assertIn("AgentDispatchService/CreateDispatch", source)
        self.assertIn("AgentDispatchService/DeleteDispatch", source)
        self.assertIn("p2_direct_dispatch_delete", source)
        self.assertIn("Bearer", source)

    def test_direct_dispatch_default_build_is_safe(self):
        defaults = (ROOT / "sdkconfig.defaults").read_text(encoding="utf-8")
        self.assertNotIn("CONFIG_LK_P2_DIRECT_DISPATCH=y", defaults)
        self.assertNotIn("CONFIG_LK_P2_ALLOW_RESTRICTED_MEDIA_BYPASS=y", defaults)

    def test_direct_dispatch_logs_are_redacted(self):
        source = (MAIN / "p2_direct_dispatch.c").read_text(encoding="utf-8")
        self.assertNotIn("token=%s", source)
        self.assertNotIn("secret=%s", source)
        self.assertNotIn("Authorization=%s", source)
        self.assertNotIn("authorization=%s", source)
        self.assertIn("p2_direct_dispatch_log_stage", source)
        self.assertIn("p2_dispatch_credential_log_summary", source)

    def test_transport_supports_dispatch_result_without_ready(self):
        self.assertIn("p2_transport_apply_direct_dispatch", self.transport_header)
        self.assertIn("p2_transport_apply_direct_dispatch", self.transport_source)
        function = self.transport_source.split("bool p2_transport_apply_direct_dispatch(", 1)[1]
        function = function.split("\n}\n", 1)[0]
        self.assertIn("P2_CALL_STATE_WAKING", function)
        self.assertIn("P2_CAPTURER_LIVE", function)
        self.assertIn("P2_CALL_STATE_IN_CALL", function)
        self.assertNotIn("P2_CALL_STATE_WAIT_READY", function)
        self.assertNotIn("p2_transport_fallback(", function)

    def test_wake_path_calls_dispatch_and_goes_live_without_ready(self):
        function = self.example.split("void handle_wake_detected(", 1)[1]
        function = function.split("#else\n    wake_armed = true;", 1)[0]
        self.assertIn("p2_direct_dispatch_create", function)
        self.assertIn("p2_transport_apply_direct_dispatch", function)
        self.assertIn("p1_media_set_live()", function)
        self.assertNotIn("state=WAIT_GRANT", function)
        self.assertNotIn("p2_mqtt_publish_wake", function)

    def test_agent_ready_is_observability_only(self):
        section = self.example.split("#if defined(CONFIG_LK_P2_DIRECT_DISPATCH)", 1)[1]
        section = section.split("#else\n    wake_armed = true;", 1)[0]
        self.assertNotIn("p2_mqtt_publish_wake", section)
        self.assertIn("p2_direct_dispatch_create", section)
        self.assertIn("state=LIVE", section)

    def test_simulated_wake_stays_poc_only(self):
        self.assertIn("LK_POC_SIMULATED_WAKE", self.kconfig)
        self.assertIn("default n", self.kconfig.split("config LK_POC_SIMULATED_WAKE", 1)[1][:400])
        self.assertIn("CONFIG_LK_POC_SIMULATED_WAKE", self.example)


if __name__ == "__main__":
    unittest.main()
