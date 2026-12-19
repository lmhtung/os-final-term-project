"""T20: the checker must reject a damaged log. Run: python -m unittest discover -s tools"""
from pathlib import Path
import unittest

from check_run import EVENTS, check

RESULTS = Path(__file__).resolve().parents[1] / "results"
LOGS = [*sorted(RESULTS.glob("kernel-M?.txt")), *sorted(RESULTS.glob("qemu/*-01.txt"))]
OPTIONAL = {"TASK", "DOMAIN", "KEY"}  # memtop tables: how many there are depends on who typed m.


def load(path):
    return path.read_text(encoding="utf-8", errors="replace").splitlines()


class DamagedLogs(unittest.TestCase):
    def reject(self, lines, why):
        with self.assertRaises((ValueError, KeyError), msg=why):
            check(lines)

    def for_each_record(self):
        self.assertTrue(LOGS)
        for path in LOGS:
            lines = load(path)
            check(lines)  # The untouched log passes.
            for i, line in enumerate(lines):
                name = line.partition(",")[0]
                if name in EVENTS - OPTIONAL:
                    yield lines, i, f"{path.name}:{i + 1} {line[:60]}"

    def test_missing_record(self):
        for lines, i, where in self.for_each_record():
            self.reject(lines[:i] + lines[i + 1:], "missing " + where)

    def test_duplicate_record(self):
        for lines, i, where in self.for_each_record():
            self.reject(lines[:i + 1] + lines[i:], "duplicate " + where)

    def test_failed_result(self):
        for lines, i, where in self.for_each_record():
            if "PASS" in lines[i]:
                self.reject([*lines[:i], lines[i].replace("PASS", "FAIL", 1), *lines[i + 1:]], "failed " + where)

    def test_truncated_log(self):
        for lines, i, where in self.for_each_record():
            self.reject(lines[:i], "cut before " + where)

    def test_wrong_mode(self):
        """A log of one mode must not pass as another mode, or a comparison would be mislabelled."""
        for path in LOGS:
            lines = load(path)
            mode = int(path.name.partition("M")[2][0])
            for other in range(7):
                if other != mode:
                    self.reject([line.replace(f"mode=M{mode}", f"mode=M{other}") for line in lines],
                                f"{path.name} relabelled as M{other}")

    def test_wrong_board_or_image(self):
        for path in LOGS:
            lines = load(path)
            self.reject([line.replace("psram=8388608", "psram=2097152") for line in lines], path.name)
            if any("checksum=542cb83c" in line for line in lines):
                self.reject([line.replace("542cb83c", "542cb83d") for line in lines], path.name)

    def test_two_runs_and_reset(self):
        for path in LOGS:
            lines = load(path)
            self.reject(lines + lines, f"two runs in {path.name}")
            self.reject(lines[:len(lines) // 2] + lines, f"reset in the middle of {path.name}")

    def test_leak_records(self):
        for path in LOGS:
            for bad in ["LEAK,domain=1,records=1", "ZOMBIE,step=t17,tasks=1"]:
                self.reject([*load(path)[:-1], bad, "END,PASS"], path.name)


if __name__ == "__main__":
    unittest.main()
