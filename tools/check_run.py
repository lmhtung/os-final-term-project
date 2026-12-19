"""Validate a complete UART run and summarize QoS separately from integrity."""
import argparse
from collections import defaultdict
from pathlib import Path

EVENTS = {"BOOT", "KERNEL", "BENCH", "CHECK", "T04", "T24", "T27", "MEMTOP", "POOL",
          "INVENTORY", "BURST", "FRAME", "ACCOUNT", "IMAGE", "TEMP", "END"}


def fields(line):
    return dict(item.split("=", 1) for item in line.split(",")[1:] if "=" in item)


def require(ok, detail):
    if not ok:
        raise ValueError(detail)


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
    boot = one("BOOT")
    mode = int(boot["mode"].removeprefix("M"))
    require(0 <= mode <= 5 and int(boot["psram"]) == 8388608, "Unexpected hardware or mode")
    require(len(rows["BENCH"]) == 6, "Incomplete microbenchmarks")
    for bench in rows["BENCH"]:
        require(int(bench["n"]) >= 10000 and 0 < int(bench["p50"]) <= int(bench["p99"]) <= int(bench["max"]),
                "Invalid benchmark sample")
    image, temp, inv = one("IMAGE"), one("TEMP"), one("INVENTORY")
    n, done, dropped = int(inv["frames"]), int(image["processed"]), int(image["dropped"])
    require(done == int(image["submitted"]) and done + dropped == n and done > 0, "Image accounting")
    require(0 < int(temp["samples"]) and 0 <= int(temp["on_time"]) <= int(temp["delivered"]) <= int(temp["samples"]),
            "Telemetry accounting")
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
    if mode == 5:
        require(int(account["grow"]) and int(account["shrink"]) and int(account["limit_final"]) == 2097152,
                "Adaptive target not exercised")
    if done == n == 96:
        require(image["checksum"] == "542cb83c", "Unexpected Sobel checksum")
    qos = done == n and temp["on_time"] == temp["samples"]
    return (f"M{mode}  frames={done}/{n}  fps={image['fps']}  on_time={temp['on_time']}/{temp['samples']}"
            f"  complete_and_on_time={'yes' if qos else 'no'}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("files", type=Path, nargs="+")
    args = parser.parse_args()
    for path in args.files:
        try:
            print(check(path.read_text(encoding="utf-8", errors="replace").splitlines()))
        except (ValueError, KeyError) as error:
            parser.error(f"{path}: {error}")
