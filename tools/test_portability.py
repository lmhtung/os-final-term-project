"""Stable source fingerprints and FreeRTOS patch order across Windows and Linux."""
import hashlib
import importlib.util
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

import campaign

spec = importlib.util.spec_from_file_location("prepare", campaign.PROJECT / "kernel/prepare.py")
prepare = importlib.util.module_from_spec(spec)
spec.loader.exec_module(prepare)


class SourcePortability(unittest.TestCase):
    def test_source_digest(self):
        expected = hashlib.sha256(b"kernel/Kconfig\0test\nkernel/aaa.c\0test\nmain/app.c\0test\n")
        with TemporaryDirectory() as temp, patch.object(campaign, "PROJECT", Path(temp)):
            for ending in (b"\r\n", b"\n"):
                for name in ("kernel/aaa.c", "kernel/Kconfig", "main/app.c"):
                    path = Path(temp) / name
                    path.parent.mkdir(exist_ok=True)
                    path.write_bytes(b"test" + ending)
                self.assertEqual(expected.hexdigest(), campaign.source_digest())

    def test_patch_uses_posix_order_and_lf(self):
        with TemporaryDirectory() as temp, patch.object(prepare, "HERE", Path(temp)):
            root = Path(temp)
            sdk = root / "components/freertos"
            for name in ("esp_additions/idf_additions.c", "FreeRTOS-Kernel/tasks.c"):
                (sdk / name).parent.mkdir(parents=True)
                (sdk / name).write_bytes(b"old\r\n")
            for name in ("memdom_tasks.inc", "memdom.c", "memdom.h"):
                (root / name).write_bytes(b"new\r\n")
            with patch.object(prepare.subprocess, "check_output", side_effect=[next(iter(prepare.AUDITED)), b""]), \
                    patch.object(prepare, "patch", return_value="new\n"):
                prepare.prepare(root, root / "generated/freertos")
            diff = (root / "generated/freertos.patch").read_bytes()
            self.assertNotIn(b"\r", diff)
            self.assertLess(diff.index(b"+++ b/FreeRTOS-Kernel/tasks.c"),
                            diff.index(b"+++ b/esp_additions/idf_additions.c"))
