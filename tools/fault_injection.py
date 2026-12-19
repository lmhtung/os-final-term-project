"""Test the tests: put one fault at a time into the patched kernel and expect a failed run.

Needs an ESP-IDF environment, QEMU and a build of mode M6 with the extended suite:
  idf.py -B build/faults -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;kernel/m6.defaults;kernel/extended.defaults;kernel/qemu.defaults" build
  python tools/fault_injection.py build/faults --qemu qemu-system-xtensa
Only the copy of the kernel inside the build folder is changed, and it is restored at the end.
"""
import argparse
from pathlib import Path
import re
import subprocess

from check_run import check
from run_qemu import run

ALLOC, TASKS, CORE = "memdom.c", "memdom_tasks.inc", "FreeRTOS-Kernel/tasks.c"
REFUND = "    Domain *domain = &domains[{}];\n    MemBankStats *stats = &domain->stats.bank[old.bank];\n    stats->used -= old.charge;"
FAULTS = [
    ("The refund goes to the task that frees", ALLOC, REFUND.format("old.owner"), REFUND.format("uxMemDomainChargeTarget()")),
    ("A failed allocation keeps its record", ALLOC, "        retire_record_locked(owner, slot);\n        ++stats->no_block;",
     "        ++stats->no_block;"),
    ("A new task always belongs to SYSTEM", CORE, "pxNewTCB->uxMemDomain = uxMemDomainChargeTarget();",
     "pxNewTCB->uxMemDomain = 0;"),
    ("A may create tasks in another domain", TASKS,
     "    if (creator->uxMemDomain != DOMAIN_SYSTEM && domain != creator->uxMemDomain) return pdFAIL;\n", "    (void)creator;\n"),
    ("A pointer into the middle of a pool block is accepted", ALLOC, "offset % MEM_POOL_BYTES == 0 && !(available & bit)",
     "!(available & bit)"),
    ("A pool block can be freed twice", ALLOC, "offset % MEM_POOL_BYTES == 0 && !(available & bit)",
     "offset % MEM_POOL_BYTES == 0"),
    ("The pool of B also serves A", ALLOC, "MEMDOM_MODE >= 4 && owner == DOMAIN_B", "MEMDOM_MODE >= 4 && owner != DOMAIN_SYSTEM"),
    ("The charge is not rounded up", ALLOC, "(bytes + 15u) & ~(size_t)15u", "bytes"),
    ("A and B share all records", ALLOC, "domain->stats.records >= domain->stats.record_limit", "!free_head"),
    ("A free does not wake the waiters", ALLOC, "    vMemDomainWake(old.owner, old.bank);\n", "    ;\n"),
    ("A lent priority is never returned", TASKS, "    domain->boosted = ceiling != 0;", "    domain->boosted = false;"),
    ("The adaptive limit shrinks without a margin", ALLOC, "stats->used + stats->pending <= stats->limit / 2",
     "stats->used + stats->pending < stats->limit"),
    ("Admission ignores pending bytes", ALLOC, "const size_t committed = stats->used + stats->pending;",
     "const size_t committed = stats->used;"),
    ("PSRAM is charged as SRAM", ALLOC, "(caps & MALLOC_CAP_SPIRAM) ? MEM_PSRAM : MEM_SRAM", "MEM_SRAM"),
    ("The wait reason is not published", TASKS, "    current->ucMemWaitReason = MEMWAIT_QUOTA;\n", ""),
    ("The lock is released between the check and the wait", ALLOC, "        vMemDomainBlock(owner, bank, wait);",
     "        vMemDomainUnlock();\n        extern void esp_rom_delay_us(uint32_t);\n        esp_rom_delay_us(20);\n"
     "        vMemDomainLock();\n        vMemDomainBlock(owner, bank, wait);"),
]


def link(build, jobs):
    result = subprocess.run(["ninja", "-C", str(build), f"-j{jobs}", "all"], capture_output=True, text=True)
    if result.returncode:
        raise SystemExit("\n".join((result.stdout + result.stderr).splitlines()[-30:]))


def evidence(text, error):
    for line in text.splitlines():
        if re.search(r"=FAIL|^LEAK|^ZOMBIE|Guru Meditation|^assert failed", line) and not line.startswith("EXTENDED"):
            return line[:110]
    return str(error)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("build", type=Path)
    parser.add_argument("--qemu", default="qemu-system-xtensa")
    parser.add_argument("--only", type=int, nargs="+", help="numbers of the faults to inject")
    parser.add_argument("--seconds", type=int, default=90)
    parser.add_argument("--jobs", type=int, default=3)
    args = parser.parse_args()
    if "CONFIG_FREERTOS_MEMDOM_MODE=6\n" not in (args.build / "sdkconfig").read_text(encoding="utf-8"):
        parser.error("Build mode M6: some faults do not exist in lower modes.")
    log, survived = args.build / "fault.txt", 0
    link(args.build, args.jobs)
    run(args.qemu, args.build, log, args.seconds)
    check(log.read_text(encoding="utf-8").splitlines())
    print("| # | Fault | Verdict | First evidence |\n|---|---|---|---|\n| 0 | none (control) | passes | |", flush=True)
    for number, (name, file, before, after) in enumerate(FAULTS, 1):
        if args.only and number not in args.only:
            continue
        path = args.build / "kernel_src" / "freertos" / file
        original = path.read_text(encoding="utf-8")
        if original.count(before) != 1:
            raise SystemExit(f"The kernel changed. Update fault {number}: {name}")
        try:
            path.write_text(original.replace(before, after), encoding="utf-8")
            link(args.build, args.jobs)
            run(args.qemu, args.build, log, args.seconds)
            text = log.read_text(encoding="utf-8")
            try:
                check(text.splitlines())
                verdict, why = "SURVIVED", ""
                survived += 1
            except (ValueError, KeyError) as error:
                verdict, why = "caught", evidence(text, error)
        finally:
            path.write_text(original, encoding="utf-8")
        print(f"| {number} | {name} | {verdict} | {why} |", flush=True)
    link(args.build, args.jobs)
    if survived:
        raise SystemExit(f"{survived} faults were not noticed.")


if __name__ == "__main__":
    main()
