"""Validate a complete UART run and summarize QoS separately from integrity."""
import argparse
from collections import defaultdict
from pathlib import Path
import re

CHECKSUMS = {96: "542cb83c", 144: "81eae2c3"}

EVENTS = {"BOOT", "KERNEL", "BENCH", "CHECK", "T04", "T24", "T27", "MEMTOP", "POOL",
          "INVENTORY", "BURST", "FRAME", "ACCOUNT", "IMAGE", "TEMP", "END",
          "GUARD", "KBENCH", "RECORDS", "CAPS", "NOBLOCK", "T23", "T25", "T28", "STALL", "INVERSION",
          "MIX", "LOAN", "W1", "W2", "HOARD", "W3", "TASK", "DOMAIN", "KEY", "LEAK", "ZOMBIE", "EXTENDED",
          "T01", "T02", "T03", "T04B", "T05", "T06", "T07", "T09", "T10", "T11", "T12", "T15", "T16",
          "T17", "T19", "T26"}

# First mode of every record in the extended suite, and how many of them one run prints.
EXTENDED = {"RECORDS": 1, "NOBLOCK": 2, "T23": 3, "T25": 3, "T28": 3, "STALL": 3, "INVERSION": 3, "MIX": 3,
            "LOAN": 6, "T01": 1, "T02": 1, "T03": 2, "T04B": 2, "T05": 1, "T06": 1, "T07": 2, "T09": 1,
            "T10": 1, "T11": 1, "T12": 4, "T15": 1, "T16": 1, "T19": 5, "T26": 3}


def fields(line):
    return dict(item.split("=", 1) for item in line.split(",")[1:] if "=" in item)


def require(ok, detail):
    if not ok:
        raise ValueError(detail)


def check_extended(mode, rows, cycles):
    """Records of CONFIG_MEMDOM_EXTENDED_TESTS. Older logs do not have them."""
    require(len(rows["EXTENDED"]) == 1 and rows["EXTENDED"][0]["result"] == "PASS", "Extended suite")
    for name, first in EXTENDED.items():
        require(len(rows[name]) == (mode >= first), f"Expected {name} from M{first}")
        require(all(row["result"] == "PASS" for row in rows[name]), name)
    budgets = [row["budget"] for row in rows["T17"]]
    require(budgets == ["free", "tight"][:min(mode, 2)], "Expected T17 with free and tight budget")
    require(all(row["result"] == "PASS" and row["corrupt"] == row["broken"] == "0" for row in rows["T17"]), "T17")
    for race in rows["T26"]:
        # Same lower bound and coverage window as check_t26 on both cores.
        rounds = max(20000, cycles)
        require(int(race["rounds"]) == rounds, "Unexpected T26 round count")
        require(rounds // 20 < int(race["blocked"]) < rounds - rounds // 20, "T26 coverage")
        require(race["lost"] == "0", "Lost wake-up")
    require({row["op"] for row in rows["KBENCH"]} ==
            {"task_pair", "context_switch"} | ({"wake_after_free"} if mode >= 3 else set()), "Kernel benchmarks")
    for name, count in [("KBENCH", 2 + (mode >= 3)), ("CAPS", (mode >= 1) + (mode >= 2)), ("W1", 1), ("W3", 2)]:
        require(len(rows[name]) == count, f"Expected {count} {name} records")
    hoards = {(row["by"], row["b"]): row for row in rows["HOARD"]}
    require(len(rows["HOARD"]) == 3, "Expected three HOARD records")
    # A quota contains a leaking A from M2. Only the reserve of M4 covers an empty heap.
    # In the control B allocates nothing, so a failure there would not come from memory.
    for owner, b, first in [("A", "dynamic", 2), ("SYSTEM", "dynamic", 4), ("SYSTEM", "static", 0)]:
        row = hoards[owner, b]
        require(int(row["b_samples"]) >= 25 and (mode < first or row["b_failed"] == "0"),
                f"B ({b}) starved by {owner}")
    if mode >= 3:
        inversion = rows["INVERSION"][0]
        require((int(inversion["high_wait_ticks"]) < int(inversion["hog_ms"])) == (mode >= 6), "Budget inheritance")


def check(lines, *, suite=None, target=None):
    rows = defaultdict(list)
    for raw in lines:
        line = raw.strip()
        name = line.partition(",")[0]
        if name not in EVENTS:
            continue
        require(not rows["END"], "More than one run")
        require(name != "END" or line == "END,PASS", line)
        row = fields(line)
        require(len(row) == sum("=" in item for item in line.split(",")[1:]), f"Duplicate field in {name}")
        rows[name].append(row)

    def one(name):
        require(len(rows[name]) == 1, f"Expected one {name} record")
        return rows[name][0]

    one("END")
    require(not any("FAIL" in row.values() for group in rows.values() for row in group), "A check failed")
    require(not rows["LEAK"] and not rows["ZOMBIE"], "Leaked memory or tasks")
    boot = one("BOOT")
    mode = int(boot["mode"].removeprefix("M"))
    require(0 <= mode <= 6 and int(boot["psram"]) == 8388608, "Unexpected hardware or mode")
    require(boot["cores"] == "2" and boot["tick_hz"] == "1000", "Expected dual core and 1 ms ticks")
    if target:
        require(boot.get("sensor") == {"board": "chip", "qemu": "emulated"}[target], "Missing or incorrect sensor")
    # A log must carry the marks of its own mode, not only the label.
    require(int(boot["tcb"]) == (108 if mode == 0 else 120 if mode < 6 else 128), "TCB size does not fit the mode")
    for name, first in [("KERNEL", 1), ("ACCOUNT", 1), ("T04", 2), ("T24", 3), ("T27", 3), ("MEMTOP", 3), ("POOL", 4)]:
        require(len(rows[name]) == (mode >= first), f"Expected {name} from M{first}")
    require(len(rows["BENCH"]) == 6, "Incomplete microbenchmarks")
    for bench in rows["BENCH"]:
        require(int(bench["n"]) >= 10000 and 0 < int(bench["p50"]) <= int(bench["p99"]) <= int(bench["max"]),
                "Invalid benchmark sample")
    image, temp, inv = one("IMAGE"), one("TEMP"), one("INVENTORY")
    n, done, dropped = int(inv["frames"]), int(image["processed"]), int(image["dropped"])
    require(done == int(image["submitted"]) and done + dropped == n and 0 < done <= n, "Image accounting")
    require(int(inv["frame_bytes"]) == 524288 and 32 <= n <= 2048, "Unexpected frame configuration")
    require(re.fullmatch("[0-9a-f]{8}", image["checksum"]), "Malformed Sobel checksum")
    # The checksum includes the sequence numbers. A partial run can drop different frames.
    if done == n and n in CHECKSUMS:
        require(image["checksum"] == CHECKSUMS[n], "Unexpected Sobel checksum")
    require(0 < int(temp["samples"]) and 0 <= int(temp["on_time"]) <= int(temp["delivered"]) <= int(temp["samples"]),
            "Telemetry accounting")
    one("BURST")
    require([int(row["processed"]) for row in rows["FRAME"]] == [1, *range(8, done + 1, 8)],
            "Unexpected FRAME sequence")
    require(len(rows["CHECK"]) == (mode >= 1) * 2 + (mode >= 4), "Boot checks")
    cycles = 0
    if mode:
        account = one("ACCOUNT")
        require(account["pending"] == account["live"] == "0", "Domain leak")
        require(any(c.get("objects") == "PASS" for c in rows["CHECK"]), "Dynamic objects")
        refunds = [c for c in rows["CHECK"] if c.get("owner_refund") == "PASS"]
        require(len(refunds) == 1, "Refund")
        cycles = int(refunds[0]["cross_core_cycles"])
        require((1 <= cycles <= 100000) if mode >= 3 else cycles == 0, "Cross-core cycles")
        if suite and mode >= 3:
            require(cycles == (100000 if suite == "stress" else 100), "Wrong cross-core profile")
    if mode >= 2:
        require(one("T04")["result"] == "PASS", "Queue admission")
    if mode >= 3:
        require(one("T24")["result"] == one("T27")["delete_blocked"] == "PASS", "Wait lifecycle")
        require(one("MEMTOP")["reason"] == "MEMWAIT_QUOTA", "No observable blocked task")
    if mode >= 4:
        require(one("POOL")["peak"] == "16" and one("POOL")["fallbacks"] == "1", "Pool boundary")
    if 0 < mode < 5:
        require(account["grow"] == account["shrink"] == "0", "The limit moved without the adaptive mode")
    if mode >= 5:
        require(int(account["grow"]) and int(account["shrink"]) and int(account["limit_final"]) == 2097152,
                "Adaptive target not exercised")
    if any(rows[name] for name in ["EXTENDED", "KBENCH", "W1", "HOARD", *EXTENDED]):
        check_extended(mode, rows, cycles)
    if suite:
        require(bool(rows["EXTENDED"]) == (suite in {"ext", "stress"}), "Wrong extended profile")
        require(n == (144 if suite == "w2" else 96), "Wrong frame count for profile")
        require(bool(rows["W2"]) == (suite == "w2"), "Wrong W2 profile")
        require(suite != "stress" or mode >= 3, "Stress requires M3 or higher")
    if inv.get("period_ms", "0") != "0" or rows["W2"]:
        slow = one("W2")
        require(n == 144 and inv["period_ms"] == slow["period_ms"] == "200"
                and slow["slow_ms"] == "600" and slow["wait_ms"] == "1000", "Unexpected W2 profile")
        require(int(slow["processed"]) == done and int(slow["dropped"]) == dropped, "W2 accounting")
        require(0 <= int(slow["age_mean"]) <= int(slow["age_max"]) and 0 <= int(slow["backlog_max"]) <= 16
                and int(slow["blocked_ticks"]) >= 0 and int(slow["recovery_ticks"]) >= -1, "W2 timing or backlog")
        require(mode >= 3 or int(slow["blocked_ticks"]) <= n, "A blocked without a waiting allocator")
    qos = done == n and temp["on_time"] == temp["samples"]
    return (f"M{mode}  frames={done}/{n}  fps={image['fps']}  on_time={temp['on_time']}/{temp['samples']}"
            f"  complete_and_on_time={'yes' if qos else 'no'}"
            + ("  extended=PASS" if rows["EXTENDED"] else "")
            + (f"  recovery_ticks={rows['W2'][0]['recovery_ticks']}" if rows["W2"] else "")
            + ("  [QEMU, timing is not chip timing]" if boot.get("sensor") == "emulated" else ""))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("files", type=Path, nargs="+")
    parser.add_argument("--suite", choices=("demo", "ext", "w2", "stress"), help="Require the selected firmware profile")
    parser.add_argument("--target", choices=("board", "qemu"), help="Require an explicit sensor source")
    args = parser.parse_args()
    for path in args.files:
        try:
            print(check(path.read_text(encoding="utf-8", errors="replace").splitlines(),
                        suite=args.suite, target=args.target))
        except (ValueError, KeyError) as error:
            parser.error(f"{path}: {error}")
