"""Build, run and judge a whole measurement series with one command.

Board:  python tools/campaign.py results/board-01 --port COM7
QEMU:   python tools/campaign.py results/qemu --qemu qemu-system-xtensa

Run it from an activated ESP-IDF environment. The order of the modes is shuffled in every
round with a fixed seed, so a slow drift of the board does not fall on one mode. Logs are
never overwritten and failed runs stay in the manifest. Repeat the command to continue an
interrupted series: the firmware is then not built again.
"""
import argparse
from collections import defaultdict
import datetime as dt
import hashlib
import json
import os
from pathlib import Path
import random
import subprocess
import sys

from check_run import check
from criteria import judge
from run_qemu import keep_records, run as run_qemu
from stats_runs import MIN_RUNS, SEED, metrics
from verify_kernel import verify

PROJECT = Path(__file__).resolve().parents[1]
SUITES = {"ext": ["extended"], "w2": ["w2"], "demo": []}


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def criteria_digest():
    """Git may check the file out with other line ends on another computer."""
    return hashlib.sha256(Path(__file__).with_name("criteria.py").read_bytes().replace(b"\r\n", b"\n")).hexdigest()


def git(*args):
    return subprocess.check_output(["git", "-C", str(PROJECT), *args], text=True).strip()


def source_digest():
    """The firmware sources as tested, whether they were committed or not."""
    total = hashlib.sha256()
    for folder in ["kernel", "main"]:
        # Match the original POSIX manifest even with WindowsPath and CRLF.
        for path in sorted((PROJECT / folder).iterdir(), key=lambda p: p.name):
            if path.is_file():
                total.update(f"{folder}/{path.name}\0".encode() + path.read_bytes().replace(b"\r\n", b"\n"))
    return total.hexdigest()


def idf(folder, *args):
    tool, log = Path(os.environ["IDF_PATH"]) / "tools" / "idf.py", folder / "campaign.log"
    with log.open("w", encoding="utf-8") as output:
        result = subprocess.run([sys.executable, str(tool), "-B", str(folder), *args], cwd=PROJECT,
                                stdout=output, stderr=subprocess.STDOUT)
    text = log.read_text(encoding="utf-8", errors="replace")
    if result.returncode:
        raise SystemExit("\n".join(text.splitlines()[-30:]) + f"\nidf.py {args[-1]} failed. Full log: {log}")
    return text


def build(suite, mode, emulated):
    folder = PROJECT / "build" / f"{'qemu' if emulated else 'board'}-{suite}-M{mode}"
    folder.mkdir(parents=True, exist_ok=True)
    overlay = folder / "mode.defaults"
    overlay.write_text("# CONFIG_FREERTOS_MEMDOM is not set\n" if mode == 0 else f"CONFIG_FREERTOS_MEMDOM_MODE={mode}\n")
    names = SUITES[suite] + (["qemu"] if emulated else [])
    defaults = ["sdkconfig.defaults", *(f"kernel/{name}.defaults" for name in names),
                overlay.relative_to(PROJECT).as_posix()]
    (folder / "sdkconfig").unlink(missing_ok=True)  # Otherwise old options survive.
    warnings = idf(folder, "-D", "SDKCONFIG_DEFAULTS=" + ";".join(defaults), "build").count("warning:")
    verify(folder, mode)
    if warnings:
        print(f"{warnings} compiler warnings in {folder / 'campaign.log'}")
    return {"build": folder.relative_to(PROJECT).as_posix(), "firmware_sha256": digest(folder / "os-btl.bin")}


def start(args, emulated):
    configs = [f"{suite}-M{mode}" for suite in args.suites for mode in args.modes]
    rng, order = random.Random(args.seed), []
    for number in range(1, args.runs + 1):
        shuffled = configs[:]
        rng.shuffle(shuffled)
        order += [f"{name}-{number:02d}" for name in shuffled]
    manifest = {
        "started": dt.datetime.now().astimezone().isoformat(timespec="seconds"),
        "target": "qemu" if emulated else "board", "seed": args.seed, "runs_per_mode": args.runs,
        "commit": git("rev-parse", "HEAD"), "uncommitted_changes": bool(git("status", "--porcelain", "--", "kernel", "main")),
        "source_sha256": source_digest(),
        "criteria_sha256": criteria_digest(), "firmware": {}, "order": order, "runs": {},
    }
    for name in configs:
        suite, mode = name.split("-M")
        print(f"Building {name}", flush=True)
        manifest["firmware"][name] = build(suite, int(mode), emulated)
    revision = PROJECT / manifest["firmware"][configs[0]]["build"] / "kernel_src" / "idf-revision.txt"
    manifest["idf_revision"] = revision.read_text().strip()
    return manifest


def run_board(build_dir, log, port, seconds):
    idf(build_dir, "-p", port, "flash")
    raw = log.with_suffix(".part")
    raw.unlink(missing_ok=True)
    subprocess.run([sys.executable, str(Path(__file__).with_name("capture_serial.py")), "--reset", "--port", port,
                    "--seconds", str(seconds), "--out", str(raw)], stdout=subprocess.DEVNULL)
    if not raw.exists():
        raise SystemExit(f"No data from {port}. Close IDF Monitor and check the cable, then repeat the command.")
    log.write_text(keep_records(raw.read_text(encoding="utf-8", errors="replace")), encoding="utf-8")
    raw.unlink()


def accept(name, target, lines):
    """Check a log and that it belongs to this run. Returns the summary line and the metrics."""
    suite, expected, _ = name.split("-")
    detail = check(lines, suite=suite, target=target)
    mode, (source, workload), values = metrics(lines)
    if (suite, expected) != (workload, mode) or (source == "emulated") != (target == "qemu"):
        raise ValueError(f"Log is {workload} {mode} from {source}, expected {suite} {expected} from {target}")
    return detail, values


def report(out, manifest):
    runs, failed = defaultdict(lambda: defaultdict(list)), []
    for name in manifest["order"]:
        state = manifest["runs"].get(name)
        if state == "PASS":
            log = (out / f"{name}.txt").read_text(encoding="utf-8").splitlines()
            # Raises when a kept log was changed, or the checker became stricter.
            _, values = accept(name, manifest["target"], log)
            suite, mode, _ = name.split("-")
            runs[suite][mode].append(values)
        elif state:
            failed.append(f"{name}: {state}")
    done = len(manifest["runs"])
    lines = [f"Target: {manifest['target']}. Commit {manifest['commit'][:12]}"
             + (" with uncommitted changes" if manifest["uncommitted_changes"] else "")
             + f". {done}/{len(manifest['order'])} runs done, {len(failed)} failed.", ""]
    if manifest["source_sha256"] != source_digest():
        lines += ["NOTE: kernel/ or main/ changed after this series. The verdict is for the older sources.", ""]
    if manifest["criteria_sha256"] != criteria_digest():
        lines += ["WARNING: criteria.py changed after the first run of this series.", ""]
    lines += [f"- {text}" for text in failed] + [""] * bool(failed)
    lines += ["| Id | Criterion | Verdict | Detail |", "|---|---|---|---|"]
    valid = "NOT MET" if failed else "MET" if done == len(manifest["order"]) else "NOT ENOUGH DATA"
    lines.append(f"| B0 | Every planned run ends with a valid log | {valid} | {done - len(failed)}/{len(manifest['order'])} |")
    for row in judge(runs, manifest["target"] == "board"):
        lines.append("| " + " | ".join(row) + " |")
    text = "\n".join(lines) + "\n"
    (out / "VERDICT.md").write_text(text, encoding="utf-8")
    print(text)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("out", type=Path, help="folder of this series")
    target = parser.add_mutually_exclusive_group()
    target.add_argument("--port", help="UART port of the board")
    target.add_argument("--qemu", help="path of qemu-system-xtensa")
    parser.add_argument("--suites", nargs="+", choices=SUITES, default=["ext", "w2"])
    parser.add_argument("--modes", nargs="+", type=int, choices=range(7), default=list(range(7)))
    parser.add_argument("--runs", type=int, default=MIN_RUNS)
    parser.add_argument("--seed", type=int, default=SEED)
    parser.add_argument("--seconds", type=int, default=240, help="time limit of one run")
    args = parser.parse_args()
    path = args.out / "manifest.json"
    if not args.port and not args.qemu:
        report(args.out, json.loads(path.read_text(encoding="utf-8")))  # Only judge existing logs again.
        return

    def save():
        path.write_text(json.dumps(manifest, indent=1) + "\n", encoding="utf-8")

    if path.exists():
        manifest = json.loads(path.read_text(encoding="utf-8"))
        if manifest["target"] != ("qemu" if args.qemu else "board"):
            parser.error("This folder belongs to the other target.")
    else:
        args.out.mkdir(parents=True, exist_ok=True)
        manifest = start(args, bool(args.qemu))
        save()
    for firmware in manifest["firmware"].values():
        if digest(PROJECT / firmware["build"] / "os-btl.bin") != firmware["firmware_sha256"]:
            parser.error(f"{firmware['build']} was built again after the series started. Use a new folder.")
    for number, name in enumerate(manifest["order"], 1):
        if name in manifest["runs"]:
            continue
        build_dir = PROJECT / manifest["firmware"][name.rpartition("-")[0]]["build"]
        log = args.out / f"{name}.txt"
        if args.qemu:
            run_qemu(args.qemu, build_dir, log, args.seconds)
        else:
            run_board(build_dir, log, args.port, args.seconds)
        try:
            detail, _ = accept(name, manifest["target"], log.read_text(encoding="utf-8").splitlines())
            manifest["runs"][name] = "PASS"
        except (ValueError, KeyError) as error:
            detail = manifest["runs"][name] = f"FAIL {error}"
        save()
        print(f"[{number}/{len(manifest['order'])}] {name}  {detail}", flush=True)
    report(args.out, manifest)


if __name__ == "__main__":
    main()
