# -*- coding: utf-8 -*-

import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]
MAIN = ROOT / "main"
HEADER = MAIN / "p2_dispatch_credential.h"
SOURCE = MAIN / "p2_dispatch_credential.c"
CMakeLists = MAIN / "CMakeLists.txt"
KCONFIG = MAIN / "Kconfig.projbuild"
DOC = ROOT.parent / "docs" / "poc-results" / "P2-DIRECT-DISPATCH-CREDENTIALS.md"


class P2DispatchCredentialContractTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.header = HEADER.read_text(encoding="utf-8")
        cls.source = SOURCE.read_text(encoding="utf-8")
        cls.cmake = CMakeLists.read_text(encoding="utf-8")
        cls.kconfig = KCONFIG.read_text(encoding="utf-8")
        cls.doc = DOC.read_text(encoding="utf-8")

    def test_dispatch_credential_module_is_registered_for_build(self):
        self.assertIn("p2_dispatch_credential.c", self.cmake)
        self.assertIn("p2_dispatch_credential_is_configured", self.header)
        self.assertIn("p2_dispatch_credential_allows", self.header)
        self.assertIn("p2_dispatch_credential_log_summary", self.header)

    def test_credential_boundary_is_allowlist_based(self):
        for symbol in (
            "CONFIG_LK_P2_DISPATCH_ALLOWED_ROOM",
            "CONFIG_LK_P2_DISPATCH_ALLOWED_AGENT",
            "P2_DISPATCH_CREDENTIAL_KIND_RESTRICTED",
            "P2_DISPATCH_CREDENTIAL_KIND_ADMIN",
        ):
            self.assertIn(symbol, self.source + self.header)
        self.assertIn("strcmp(room, CONFIG_LK_P2_DISPATCH_ALLOWED_ROOM)", self.source)
        self.assertIn("strcmp(agent, CONFIG_LK_P2_DISPATCH_ALLOWED_AGENT)", self.source)

    def test_admin_secret_is_rejected_as_dispatch_credential(self):
        source_and_header = self.source + self.header
        self.assertIn("P2_DISPATCH_CREDENTIAL_KIND_ADMIN", source_and_header)
        self.assertIn("if (credential_kind == P2_DISPATCH_CREDENTIAL_KIND_ADMIN)", self.source)
        self.assertIn("return false", self.source)
        self.assertIn("credential_kind", self.source)

    def test_log_summary_cannot_leak_secret_or_authorization_header(self):
        self.assertNotIn("token=%s", self.source)
        self.assertNotIn("secret=%s", self.source)
        self.assertNotIn("Authorization", self.source)
        self.assertIn("dispatch_id=%s", self.source)
        self.assertIn("trace_id=%s", self.source)
        self.assertIn("result_code=%s", self.source)
        self.assertIn("elapsed_ms=%lu", self.source)

    def test_kconfig_and_doc_explain_rotation_and_poc_limit(self):
        self.assertIn("LK_P2_DIRECT_DISPATCH", self.kconfig)
        self.assertIn("LK_P2_DISPATCH_ALLOWED_ROOM", self.kconfig)
        self.assertIn("LK_P2_DISPATCH_ALLOWED_AGENT", self.kconfig)
        self.assertIn("轮换", self.doc)
        self.assertIn("撤销", self.doc)
        self.assertIn("PoC", self.doc)
        self.assertIn("不能复用为设备 dispatch 凭据", self.doc)


if __name__ == "__main__":
    unittest.main()
