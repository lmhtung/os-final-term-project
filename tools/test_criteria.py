"""The verdict must follow the data. Run: python -m unittest discover -s tools"""
import copy
import unittest

from criteria import BEHAVIOUR, COST, judge


def series(runs=5):
    """Invented numbers that meet every criterion."""
    result = {"ext": {}, "w2": {}}
    for mode in range(7):
        ext = {"b_failed_pct_hoard_A": 100.0 if mode < 2 else 0.0,
               "b_failed_pct_hoard_SYSTEM": 100.0 if mode < 4 else 0.0,
               "b_failed_pct_hoard_SYSTEM_static": 0.0, "frames_done_pct": 18.0 if mode < 3 else 100.0,
               "context_switch_p50_cycles": 1000 + mode, "alloc_free_p50_cycles": 1448 + (1200 if mode else 0),
               "queue_pair_p50_cycles": 1820 + (1200 if mode else 0), "fps": 7.8, "b_on_time_pct": 100.0}
        if mode >= 3:
            ext["inversion_wait_ticks"] = 312 if mode < 6 else 15
        w2 = {"frames_done_pct": 92.0 if mode < 3 else 100.0, "w2_recovery_ticks": 200, "b_on_time_pct": 100.0}
        result["ext"][f"M{mode}"] = [dict(ext, fps=7.8 + i / 100) for i in range(runs)]
        result["w2"][f"M{mode}"] = [dict(w2) for _ in range(runs)]
    return result


def verdicts(runs, chip=True):
    return {row[0]: row[2] for row in judge(runs, chip)}


class Verdicts(unittest.TestCase):
    def test_good_series(self):
        self.assertEqual(set(verdicts(series()).values()), {"MET"})

    def test_emulator_gives_no_timing_verdict(self):
        found = verdicts(series(), chip=False)
        self.assertEqual({found[row[0]] for row in COST} | {found["C5"]}, {"CHIP ONLY"})
        self.assertEqual({found[row[0]] for row in BEHAVIOUR}, {"MET"})

    def test_too_few_runs(self):
        self.assertEqual(set(verdicts(series(4)).values()), {"NOT ENOUGH DATA"})

    def test_one_bad_run_is_enough(self):
        for name, suite, mode, metric, value in [
                ("B1", "ext", "M2", "b_failed_pct_hoard_A", 3.0), ("B1", "ext", "M1", "b_failed_pct_hoard_A", 0.0),
                ("B2", "ext", "M6", "b_failed_pct_hoard_SYSTEM", 3.0), ("B2", "ext", "M3", "b_failed_pct_hoard_SYSTEM", 10.0),
                ("B3", "ext", "M0", "b_failed_pct_hoard_SYSTEM_static", 3.0), ("B4", "ext", "M5", "frames_done_pct", 99.0),
                ("B4", "ext", "M0", "frames_done_pct", 100.0), ("B5", "w2", "M3", "frames_done_pct", 99.0),
                ("B5", "w2", "M0", "frames_done_pct", 100.0), ("B6", "w2", "M4", "w2_recovery_ticks", -1),
                ("B7", "ext", "M6", "inversion_wait_ticks", 300), ("B7", "ext", "M3", "inversion_wait_ticks", 20),
                ("C5", "ext", "M5", "b_on_time_pct", 98.0), ("C5", "w2", "M6", "b_on_time_pct", 98.0)]:
            runs = copy.deepcopy(series())
            runs[suite][mode][2][metric] = value
            found = verdicts(runs)
            self.assertEqual(found.pop(name), "NOT MET", (name, mode, metric))
            self.assertEqual(set(found.values()), {"MET"}, (name, mode, metric))

    def test_cost_uses_the_bound_not_the_mean(self):
        for name, metric, good, bad in [("C1", "context_switch_p50_cycles", [1040] * 5, [1000, 1000, 1000, 1000, 1200]),
                                        ("C2", "alloc_free_p50_cycles", [3800] * 5, [3000, 3000, 3000, 3000, 6000]),
                                        ("C3", "queue_pair_p50_cycles", [4200] * 5, [3000, 3000, 3000, 3000, 8000]),
                                        ("C4", "fps", [7.5] * 5, [7.8, 7.8, 7.8, 7.8, 6.0])]:
            for values, expected in [(good, "MET"), (bad, "NOT MET")]:
                runs = copy.deepcopy(series())
                for run, value in zip(runs["ext"]["M5"], values):
                    run[metric] = value
                self.assertEqual(verdicts(runs)[name], expected, (name, values))


if __name__ == "__main__":
    unittest.main()
