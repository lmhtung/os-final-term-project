"""T20: the checker must reject a damaged log. Run: python -m unittest discover -s tools"""
from pathlib import Path
import unittest

from campaign import accept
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

    def test_w2_profile_and_checksum(self):
        lines = load(RESULTS / "qemu/w2-M6-01.txt")
        accept("w2-M6-01", "qemu", lines)
        for old, new in [("checksum=81eae2c3", "checksum=00000000"),
                         ("slow_ms=600", "slow_ms=0"), ("wait_ms=1000", "wait_ms=50"),
                         ("period_ms=200", "period_ms=100"), ("slow_ms=600", "slow_ms=0,slow_ms=600"),
                         ("FRAME,processed=16,", "FRAME,processed=8,")]:
            edited = [line.replace(old, new) for line in lines]
            self.assertNotEqual(lines, edited)
            self.reject(edited, old)
        # A run with dropped frames need not have the full-stream checksum.
        accept("w2-M0-01", "qemu", load(RESULTS / "qemu/w2-M0-01.txt"))

    def test_t26_coverage_and_stress(self):
        for name, rounds in [("ext-M6-01", 20000), ("stress-M6", 100000)]:
            lines = load(RESULTS / f"qemu/{name}.txt")
            check(lines, suite=name.partition("-")[0])
            for values in ["rounds=1,blocked=1,lost=0", f"rounds={rounds},blocked={rounds // 20},lost=0",
                           f"rounds={rounds},blocked={rounds // 2},lost=1",
                           "rounds=20000,blocked=10000,lost=0" if rounds == 100000
                           else "rounds=100000,blocked=50000,lost=0"]:
                self.reject([f"T26,{values},result=PASS" if line.startswith("T26,") else line
                             for line in lines], values)
        with self.assertRaises(ValueError):
            accept("ext-M6-01", "qemu", load(RESULTS / "qemu/stress-M6.txt"))

    def test_campaign_requires_source(self):
        lines = load(RESULTS / "qemu/ext-M6-01.txt")
        with self.assertRaises(ValueError):
            accept("ext-M6-01", "board", [line.replace(",sensor=emulated", "") for line in lines])


if __name__ == "__main__":
    unittest.main()
