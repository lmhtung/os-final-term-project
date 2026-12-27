"""Verify the dashboard data against recorded board traffic without opening a port."""
from importlib.util import find_spec
import unittest
from unittest.mock import patch

if find_spec("serial"):
    import camera_demo as demo


@unittest.skipUnless(find_spec("serial"), "Run with ESP-IDF Python and pyserial")
class Dashboard(unittest.TestCase):
    def test_examples(self):
        for mode, lines in demo.examples().items():
            self.assertIn("mode=" + mode + ",", lines[0])
            self.assertIn("sensor=chip", lines[0])
            self.assertEqual(lines[-1], "END,PASS")
            self.assertTrue(any(line.startswith("HOARD,by=SYSTEM,b=dynamic,") for line in lines))

    def test_reject_mislabeled_reference(self):
        with patch.dict(demo.EXAMPLES, {"M0": demo.EXAMPLES["M5"]}):
            with self.assertRaises(ValueError):
                demo.examples()

    def stream(self, lines, events):
        with patch.object(demo.serial, "Serial") as port, patch.object(demo.time, "sleep"):
            port.return_value.readline.side_effect = [(line + "\r\n").encode() for line in lines]
            demo.stream_run("TEST", 115200, events.append)

    def test_stream_verified_after_end(self):
        record, = (demo.RESULTS / "board-01").glob("restored-M5-*.txt")
        lines = record.read_text(encoding="utf-8").splitlines()
        events = []
        self.stream(lines, events)
        self.assertEqual(events[-2]["line"], "END,PASS")
        self.assertEqual(events[-1], {"event": "verified"})

    def test_pass_without_complete_frames_is_not_verified(self):
        lines = demo.examples()["M5"]
        events = []
        with self.assertRaises(RuntimeError):
            self.stream([s for s in lines if not s.startswith("FRAME,processed=8,")], events)
        self.assertNotIn({"event": "verified"}, events)


if __name__ == "__main__":
    unittest.main()
