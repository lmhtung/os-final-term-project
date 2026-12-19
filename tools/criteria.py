"""Pass criteria of the measurement series, fixed before the board runs.

campaign.py stores the SHA256 of this file with the first run. Do not change a limit after
looking at results: change the kernel, then start a new series.
"""
import random

from stats_runs import MIN_RUNS, SEED, interval, mean, resample_mean

ALL, NONE = 100.0, 0.0
TICKS_OF_HOG = 300       # The medium task of INVERSION keeps the CPU for 300 ms.
BUDGET_CYCLES = 2400     # 10 us at 240 MHz, 0.1 % of the 10 ms period of B.


def span(first, last):
    return [f"M{mode}" for mode in range(first, last + 1)]


# Behaviour: every single run must satisfy the test. Valid on the chip and in QEMU.
# (id, claim, suite, metric, [(modes, test, text)])
BEHAVIOUR = [
    ("B1", "A quota keeps B alive when A takes all SRAM", "ext", "b_failed_pct_hoard_A",
     [(span(0, 1), lambda v: v >= 95, "B fails >= 95 %"), (span(2, 6), lambda v: v == NONE, "B never fails")]),
    ("B2", "Only the reserve keeps B alive when SYSTEM takes all SRAM", "ext", "b_failed_pct_hoard_SYSTEM",
     [(span(0, 3), lambda v: v >= 95, "B fails >= 95 %"), (span(4, 6), lambda v: v == NONE, "B never fails")]),
    ("B3", "Control: B without allocations is not disturbed", "ext", "b_failed_pct_hoard_SYSTEM_static",
     [(span(0, 6), lambda v: v == NONE, "B never fails")]),
    ("B4", "Waiting for memory completes the image burst", "ext", "frames_done_pct",
     [(span(0, 2), lambda v: v < 50, "< 50 % of the frames"), (span(3, 6), lambda v: v == ALL, "all frames")]),
    ("B5", "Waiting for memory survives a slow receiver", "w2", "frames_done_pct",
     [(span(0, 2), lambda v: v < ALL, "some frames dropped"), (span(3, 6), lambda v: v == ALL, "all frames")]),
    ("B6", "The frame delay returns to normal after the receiver recovers", "w2", "w2_recovery_ticks",
     [(span(0, 6), lambda v: v >= 0, "recovers before the run ends")]),
    ("B7", "Budget inheritance bounds the priority inversion", "ext", "inversion_wait_ticks",
     [(span(3, 5), lambda v: v >= TICKS_OF_HOG, f">= {TICKS_OF_HOG} ticks"), (["M6"], lambda v: v <= 100, "<= 100 ticks")]),
]

# Cost: the 95 % bootstrap bound of a difference of means must stay within the limit. Chip only.
# (id, claim, suite, metric, reference mode, modes, limit as a function of the reference mean, sign)
COST = [
    ("C1", "Context switch costs at most 5 % more than M0", "ext", "context_switch_p50_cycles", "M0", span(1, 6),
     lambda base: 0.05 * base, +1),
    ("C2", "A 256-byte allocate and free pair costs at most 10 us more than M0", "ext", "alloc_free_p50_cycles",
     "M0", span(1, 6), lambda base: BUDGET_CYCLES, +1),
    ("C3", "A queue create and delete pair costs at most 10 us more than M0", "ext", "queue_pair_p50_cycles",
     "M0", span(1, 6), lambda base: BUDGET_CYCLES, +1),
    ("C4", "M4 to M6 lose at most 5 % of the frame rate of M3", "ext", "fps", "M3", span(4, 6),
     lambda base: 0.05 * base, -1),
]
ON_TIME = ("C5", "B delivers at least 99 % of its samples on time in every run", ["ext", "w2"], "b_on_time_pct",
           span(3, 6), 99.0)


def judge(runs, chip):
    """runs[suite][mode] is a list of metric dictionaries. Yields (id, claim, verdict, detail)."""
    def values(suite, mode, metric):
        return [run[metric] for run in runs.get(suite, {}).get(mode, []) if metric in run]

    def every(suite, metric, parts):
        seen = []
        for modes, test, text in parts:
            for mode in modes:
                found = values(suite, mode, metric)
                if len(found) < MIN_RUNS:
                    return "NOT ENOUGH DATA", f"{suite} {mode} has {len(found)} runs, needs {MIN_RUNS}"
                bad = [value for value in found if not test(value)]
                if bad:
                    return "NOT MET", f"{suite} {mode}: {metric} = {bad[0]:g}, expected {text}"
            seen.append(f"{modes[0]}-{modes[-1]}: {text}" if len(modes) > 1 else f"{modes[0]}: {text}")
        return "MET", "; ".join(seen)

    for name, claim, suite, metric, parts in BEHAVIOUR:
        yield name, claim, *every(suite, metric, parts)
    if not chip:
        for name, claim, *_ in [*COST, ON_TIME]:
            yield name, claim, "CHIP ONLY", "timing of an emulator is not evidence"
        return
    rng = random.Random(SEED)
    for name, claim, suite, metric, reference, modes, limit, sign in COST:
        base, verdict, detail = values(suite, reference, metric), "MET", []
        for mode in modes:
            found = values(suite, mode, metric)
            if min(len(base), len(found)) < MIN_RUNS:
                verdict, detail = "NOT ENOUGH DATA", [f"{suite} {mode} or {reference} has fewer than {MIN_RUNS} runs"]
                break
            low, high = interval(lambda r: sign * (resample_mean(found, r) - resample_mean(base, r)), rng)
            detail.append(f"{mode} {sign * (mean(found) - mean(base)):+.1f} (bound {high:+.1f}, limit {limit(mean(base)):.1f})")
            if high > limit(mean(base)):
                verdict = "NOT MET"
        yield name, claim, verdict, "; ".join(detail)
    name, claim, suites, metric, modes, least = ON_TIME
    results = [every(suite, metric, [(modes, lambda v: v >= least, f">= {least:g} %")]) for suite in suites]
    worst = next((result for result in results if result[0] != "MET"), results[0])
    yield name, claim, *worst
