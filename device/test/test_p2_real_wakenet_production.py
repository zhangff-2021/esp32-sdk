# -*- coding: utf-8 -*-

import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]
MAIN = ROOT / "main"
EXAMPLE = (MAIN / "example.c").read_text(encoding="utf-8")
MAIN_C = (MAIN / "main.c").read_text(encoding="utf-8")
SDKCONFIG = (ROOT / "sdkconfig").read_text(encoding="utf-8")
SDKCONFIG_DEFAULTS = (ROOT / "sdkconfig.defaults").read_text(encoding="utf-8")


class P2RealWakeNetProductionTest(unittest.TestCase):
    @staticmethod
    def wake_entry():
        return EXAMPLE.split("void handle_wake_detected(", 1)[1].split("void p2_monitor_task(", 1)[0]

    def test_real_wakenet_uses_same_wake_entry(self):
        self.assertIn("afe_wake_set_callback(handle_wake_detected)", MAIN_C)
        self.assertIn("void handle_wake_detected(", EXAMPLE)

    def test_wake_entry_never_switches_live_directly(self):
        wake_entry = self.wake_entry()
        self.assertNotIn("p1_media_set_live()", wake_entry)
        self.assertIn("p2_transport_begin_wake", wake_entry)

    def test_wake_entry_publishes_mqtt_wake(self):
        wake_entry = self.wake_entry()
        self.assertIn("p2_mqtt_publish_wake", wake_entry)

    def test_production_sdkconfig_enables_mqtt_control(self):
        self.assertIn("CONFIG_LK_P2_USE_MQTT_CONTROL=y", SDKCONFIG)

    def test_production_sdkconfig_disables_simulated_wake(self):
        self.assertIn("# CONFIG_LK_POC_SIMULATED_WAKE is not set", SDKCONFIG_DEFAULTS)
        self.assertIn("# CONFIG_LK_POC_READY_CALLER_TOFU is not set", SDKCONFIG_DEFAULTS)

    def test_metrics_separate_device_server_and_agent_clocks(self):
        self.assertIn("device_monotonic", EXAMPLE)
        self.assertIn("server_utc", EXAMPLE)
        self.assertIn("agent_monotonic", EXAMPLE)
        self.assertIn('server_utc[0] != \'\\0\' ? server_utc : model_ready_at', EXAMPLE)
        self.assertIn('agent_monotonic[0] != \'\\0\' ? agent_monotonic : "unknown"', EXAMPLE)

    def test_ready_metric_extensions_are_optional(self):
        self.assertNotIn(
            'copy_json_string(root, "server_utc", server_utc, sizeof(server_utc)) &&',
            EXAMPLE,
        )
        self.assertNotIn(
            'copy_json_string(root, "agent_monotonic", agent_monotonic, sizeof(agent_monotonic)) &&',
            EXAMPLE,
        )
        self.assertIn("char server_utc[64] = {0};", EXAMPLE)
        self.assertIn("char agent_monotonic[64] = {0};", EXAMPLE)


if __name__ == "__main__":
    unittest.main()
