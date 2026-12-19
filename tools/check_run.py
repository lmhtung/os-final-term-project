"""Validate a complete UART run and summarize QoS separately from integrity."""
import argparse
from collections import defaultdict
from pathlib import Path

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


def check_extended(mode, rows):
    """Records of CONFIG_MEMDOM_EXTENDED_TESTS. Older logs do not have them."""
    require(len(rows["EXTENDED"]) == 1 and rows["EXTENDED"][0]["result"] == "PASS", "Extended suite")
    for name, first in EXTENDED.items():
        require(len(rows[name]) == (mode >= first), f"Expected {name} from M{first}")
        require(all(row["result"] == "PASS" for row in rows[name]), name)
    budgets = [row["budget"] for row in rows["T17"]]
    require(budgets == ["free", "tight"][:min(mode, 2)], "Expected T17 with free and tight budget")
    require(all(row["result"] == "PASS" and row["corrupt"] == row["broken"] == "0" for row in rows["T17"]), "T17")
    require(all(row["lost"] == "0" for row in rows["T26"]), "Lost wake-up")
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


def check(lines):
    rows = defaultdict(list)
    for raw in lines:
        line = raw.strip()
        name = line.partition(",")[0]
        if name not in EVENTS:
            continue
        require(not rows["END"], "More than one run")
        require(name != "END" or line == "END,PASS", line)
        rows[name].append(fields(line))

    def one(name):
        require(len(rows[name]) == 1, f"Expected one {name} record")
        return rows[name][0]

    one("END")
    require(not any("FAIL" in row.values() for group in rows.values() for row in group), "A check failed")
    require(not rows["LEAK"] and not rows["ZOMBIE"], "Leaked memory or tasks")
    boot = one("BOOT")
    mode = int(boot["mode"].removeprefix("M"))
    require(0 <= mode <= 6 and int(boot["psram"]) == 8388608, "Unexpected hardware or mode")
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
    require(done == int(image["submitted"]) and done + dropped == n and done > 0, "Image accounting")
    require(0 < int(temp["samples"]) and 0 <= int(temp["on_time"]) <= int(temp["delivered"]) <= int(temp["samples"]),
            "Telemetry accounting")
    one("BURST")
    require(len(rows["FRAME"]) == 1 + done // 8, "Expected one FRAME record per 8 images")
    require(len(rows["CHECK"]) == (mode >= 1) * 2 + (mode >= 4), "Boot checks")
    if mode:
        account = one("ACCOUNT")
        require(account["pending"] == account["live"] == "0", "Domain leak")
        require(any(c.get("objects") == "PASS" for c in rows["CHECK"]), "Dynamic objects")
        require(any(c.get("owner_refund") == "PASS" for c in rows["CHECK"]), "Refund")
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
        check_extended(mode, rows)
    if inv.get("period_ms", "0") != "0" or rows["W2"]:
        slow = one("W2")
        require(int(slow["processed"]) == done and int(slow["dropped"]) == dropped, "W2 accounting")
        require(mode >= 3 or int(slow["blocked_ticks"]) <= n, "A blocked without a waiting allocator")
    if done == n == 96:
        require(image["checksum"] == "542cb83c", "Unexpected Sobel checksum")
    qos = done == n and temp["on_time"] == temp["samples"]
    return (f"M{mode}  frames={done}/{n}  fps={image['fps']}  on_time={temp['on_time']}/{temp['samples']}"
            f"  complete_and_on_time={'yes' if qos else 'no'}"
            + ("  extended=PASS" if rows["EXTENDED"] else "")
            + (f"  recovery_ticks={rows['W2'][0]['recovery_ticks']}" if rows["W2"] else "")
            + ("  [QEMU, timing is not chip timing]" if boot.get("sensor") == "emulated" else ""))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("files", type=Path, nargs="+")
    args = parser.parse_args()
    for path in args.files:
        try:
            print(check(path.read_text(encoding="utf-8", errors="replace").splitlines()))
        except (ValueError, KeyError) as error:
            parser.error(f"{path}: {error}")
