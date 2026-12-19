"""Summarize repeated runs per mode: mean, 95% bootstrap interval, difference between modes.

Every log must pass check_run. Chip and emulator logs, and different workloads, are never mixed.
"""
import argparse
from collections import defaultdict
from pathlib import Path
import random

from check_run import check, fields

RESAMPLES = 10000
SEED = 20261219
MIN_RUNS = 5


def metrics(lines):
    rows = defaultdict(list)
    for line in lines:
        rows[line.partition(",")[0]].append(fields(line))
    image, temp, boot = rows["IMAGE"][0], rows["TEMP"][0], rows["BOOT"][0]
    frames = int(image["processed"]) + int(image["dropped"])
    result = {
        "frames_done_pct": 100 * int(image["processed"]) / frames,
        "fps": float(image["fps"]),
        "b_on_time_pct": 100 * int(temp["on_time"]) / int(temp["samples"]),
    }
    for bench in rows["BENCH"]:
        if bench["op"] == "queue_pair" or bench["bytes"] == "256":
            result[bench["op"] + "_p50_cycles"] = int(bench["p50"])
    for bench in rows["KBENCH"]:
        result[bench["op"] + "_p50_cycles"] = int(bench["p50"])
    for hoard in rows["HOARD"]:
        name = f"b_failed_pct_hoard_{hoard['by']}" + ("_static" if hoard.get("b") == "static" else "")
        result[name] = 100 * int(hoard["b_failed"]) / int(hoard["b_samples"])
    for inversion in rows["INVERSION"]:
        result["inversion_wait_ticks"] = int(inversion["high_wait_ticks"])
    for slow in rows["W2"]:
        for field in ["blocked_ticks", "age_mean", "age_max", "recovery_ticks"]:
            result["w2_" + field] = int(slow[field])
    workload = "w2" if rows["W2"] else "ext" if rows["EXTENDED"] else "demo"
    return boot["mode"], (boot.get("sensor", "chip"), workload), result


def mean(values):
    return sum(values) / len(values)


def interval(statistic, rng):
    draws = sorted(statistic(rng) for _ in range(RESAMPLES))
    return draws[int(0.025 * RESAMPLES)], draws[int(0.975 * RESAMPLES) - 1]


def resample_mean(values, rng):
    return mean(rng.choices(values, k=len(values)))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("files", type=Path, nargs="+")
    args = parser.parse_args()
    # PowerShell hands patterns over as they are.
    files = [found for path in args.files
             for found in (sorted(path.parent.glob(path.name)) if set("*?") & set(path.name) else [path])]
    runs, sources = defaultdict(lambda: defaultdict(list)), set()
    for path in files:
        lines = [line.strip() for line in path.read_text(encoding="utf-8", errors="replace").splitlines()]
        try:
            check(lines)
        except (ValueError, KeyError) as error:
            parser.error(f"{path}: {error}")
        mode, source, values = metrics(lines)
        sources.add(source)
        for name, value in values.items():
            runs[name][mode].append(value)
    if not files:
        parser.error("No log found.")
    if len(sources) != 1:
        parser.error("Do not mix chip logs with emulator logs, or logs of different workloads.")
    if sources.pop()[0] == "emulated":
        print("QEMU logs: use them for pass/fail behaviour only, not for time or cycles.\n")
    rng = random.Random(SEED)
    print("| Metric | Mode | Runs | Mean | 95% interval | Change from previous mode |\n|---|---|---:|---:|---|---|")
    for name, modes in runs.items():
        previous = None
        for mode in sorted(modes):
            values = modes[mode]
            enough = len(values) >= MIN_RUNS
            span = change = f"needs {MIN_RUNS} runs"
            if enough:
                span = "{:.2f} to {:.2f}".format(*interval(lambda r: resample_mean(values, r), rng))
            if previous is None:
                change = "-"
            elif enough and len(previous) >= MIN_RUNS:
                low, high = interval(lambda r: resample_mean(values, r) - resample_mean(previous, r), rng)
                change = f"{mean(values) - mean(previous):+.2f} ({low:+.2f} to {high:+.2f})"
            print(f"| {name} | {mode} | {len(values)} | {mean(values):.2f} | {span} | {change} |")
            previous = values


if __name__ == "__main__":
    main()
