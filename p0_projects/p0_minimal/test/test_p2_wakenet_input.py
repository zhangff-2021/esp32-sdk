# -*- coding: utf-8 -*-

import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]
MAIN = ROOT / "main"
AFE_SOURCE = (MAIN / "afe_wake.c").read_text(encoding="utf-8")
BOARD_SOURCE = (MAIN / "board.c").read_text(encoding="utf-8")
KCONFIG = (MAIN / "Kconfig.projbuild").read_text(encoding="utf-8")
EXAMPLE_SOURCE = (MAIN / "example.c").read_text(encoding="utf-8")
SDKCONFIG_DEFAULTS = (ROOT / "sdkconfig.defaults").read_text(encoding="utf-8")


class P2WakeNetInputTest(unittest.TestCase):
    def test_board_initializes_vocat_tdm_codec(self):
        self.assertIn("CODEC_I2S_MODE_TDM", BOARD_SOURCE)
        self.assertIn(".in_use_tdm = true", BOARD_SOURCE)
        self.assertIn("Codec probe ES8311", BOARD_SOURCE)
        self.assertIn("BOARD_ES7210_ADDR", BOARD_SOURCE)
        self.assertIn("i2c_master_probe(bus, BOARD_ES7210_ADDR, 50)", BOARD_SOURCE)
        self.assertIn('CONFIG_LK_EXAMPLE_CODEC_BOARD_TYPE="ESP_VOCAT_V12"', SDKCONFIG_DEFAULTS)
        self.assertIn("CONFIG_SR_WN_WN9S_NIHAOXIAOZHI=y", SDKCONFIG_DEFAULTS)

    def test_afe_reuses_initialized_codec_record_path(self):
        self.assertIn("get_record_handle()", AFE_SOURCE)
        self.assertIn("esp_codec_dev_open(record, &fs)", AFE_SOURCE)
        self.assertIn("esp_codec_dev_close(record)", AFE_SOURCE)
        self.assertIn("esp_codec_dev_read(record", AFE_SOURCE)

    def test_afe_geometry_matches_old_vocat_path(self):
        self.assertIn('AFE_WAKE_INPUT_FORMAT     "MR"', AFE_SOURCE)
        self.assertIn("#define AFE_WAKE_INPUT_CHANNELS   2", AFE_SOURCE)
        self.assertIn("CODEC_I2S_MODE_TDM", BOARD_SOURCE)
        self.assertIn(".in_use_tdm = true", BOARD_SOURCE)
        self.assertIn(".channel = 4", AFE_SOURCE)
        self.assertIn("ESP_CODEC_DEV_MAKE_CHANNEL_MASK(0) | ESP_CODEC_DEV_MAKE_CHANNEL_MASK(1)", AFE_SOURCE)
        self.assertIn("buffer[2 * sample_index]", AFE_SOURCE)
        self.assertIn("buffer[2 * sample_index + 1]", AFE_SOURCE)

    def test_afe_logs_input_and_wakenet_configuration(self):
        self.assertIn("AFE ready: feed_chunksize=%d channels=%d fetch_chunksize=%d", AFE_SOURCE)
        self.assertIn("AFE configured for MR input: TDM slot0=mic slot1=hardware reference", AFE_SOURCE)
        self.assertIn("slot0=mic slot1=hardware reference", AFE_SOURCE)
        self.assertIn("WakeNet model: %s", AFE_SOURCE)
        self.assertIn("raw wakeup_state=%d", AFE_SOURCE)
        self.assertIn(">>> WakeWord DETECTED", AFE_SOURCE)

    def test_raw_wake_counter_is_logged(self):
        self.assertIn("++s_raw_wake_hits", AFE_SOURCE)
        self.assertIn("raw_wake=%lu", AFE_SOURCE)

    def test_reference_gain_mask_is_configurable(self):
        self.assertIn("config LK_P2_AFE_REF_CHANNEL_MASK", KCONFIG)
        self.assertIn("default 2", KCONFIG)
        self.assertIn("CONFIG_LK_P2_AFE_REF_CHANNEL_MASK", AFE_SOURCE)

    def test_simulated_wake_remains_poc_only(self):
        self.assertIn("config LK_POC_SIMULATED_WAKE", KCONFIG)
        self.assertIn("default n", KCONFIG)
        self.assertNotIn("SIMULATED_WAKE", AFE_SOURCE)


if __name__ == "__main__":
    unittest.main()
