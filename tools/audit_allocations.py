"""List every linked function that allocates memory, and whether it passes the kernel gate.

Reads the link map (which sections were kept) and the relocations of each kept section
(which allocator it calls). Functions removed by the linker do not appear.
"""
import argparse
from collections import defaultdict
import json
from pathlib import Path
import re
import subprocess

GATE = {"pvPortMalloc", "pvMemDomainAlloc", "pvMemDomainAllocCaps"}
BYPASS = {"heap_caps_malloc", "heap_caps_calloc", "heap_caps_realloc", "heap_caps_aligned_alloc",
          "heap_caps_aligned_calloc", "heap_caps_malloc_prefer", "heap_caps_calloc_prefer",
          "heap_caps_malloc_default", "heap_caps_realloc_default", "malloc", "calloc", "realloc",
          "memalign", "aligned_alloc", "posix_memalign", "strdup", "asprintf", "vasprintf", "_malloc_r", "_calloc_r",
          "_realloc_r"}
# The allocator itself and the back end of the gate are not customers of the gate.
BACKEND = {"libheap.a"}
GATE_OBJECT = "memdom.c.obj"
SECTION = re.compile(r"^ (\.\S+)\s+(0x[0-9a-f]+)\s+(0x[0-9a-f]+)\s+(\S.*?\.a)\((\S+)\)$", re.M)


def kept_sections(build):
    text = (build / "os-btl.map").read_text(encoding="utf-8", errors="replace")
    text = re.sub(r"^( \.\S+)\n\s+(0x)", r"\1 \2", text[text.index("Linker script and memory map"):], flags=re.M)
    kept = defaultdict(set)
    for name, address, size, archive, member in SECTION.findall(text):
        if int(address, 16) and int(size, 16):
            kept[(build / archive).resolve(), member].add(name)
    return kept


def allocation_calls(objdump, archive):
    """member -> section -> allocators named in its relocations."""
    output = subprocess.run([objdump, "-r", str(archive)], capture_output=True, text=True, check=True).stdout
    calls, member, section = defaultdict(lambda: defaultdict(set)), None, None
    for line in output.splitlines():
        if match := re.match(r"^(\S+):\s+file format", line):
            member = match[1]
        elif match := re.match(r"^RELOCATION RECORDS FOR \[(.+)\]", line):
            section = match[1]
        elif match := re.match(r"^[0-9a-f]+\s+\S+\s+(\w+)", line):
            if match[1] in GATE | BYPASS:
                calls[member][section].add(match[1])
    return calls


def function_of(section):
    for prefix in (".literal.", ".text.", ".iram1.", ".rodata.", ".data.", ".flash.text."):
        if section.startswith(prefix):
            return section[len(prefix):]
    return section


def audit(build):
    compiler = json.loads((build / "compile_commands.json").read_text(encoding="utf-8"))[0]["command"].split()[0]
    objdump = re.sub(r"gcc(\.exe)?$", r"objdump\1", compiler)
    by_archive = defaultdict(dict)
    for (archive, member), sections in kept_sections(build).items():
        by_archive[archive][member] = sections
    rows = defaultdict(set)
    for archive, members in sorted(by_archive.items()):
        if archive.name in BACKEND or not archive.exists():
            continue
        for member, sections in allocation_calls(objdump, archive).items():
            if member == GATE_OBJECT:
                continue
            for section, names in sections.items():
                # A literal can be merged into its text section, so accept either one as kept.
                function = function_of(section)
                if any(function_of(kept) == function for kept in members.get(member, ())):
                    for name in names:
                        rows[archive.name, member, function].add(name)
    return rows


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    args = parser.parse_args()
    rows = audit(args.build)
    for title, group in [("Through the kernel gate", GATE), ("Below the gate, not charged to A or B", BYPASS)]:
        chosen = {key: names & group for key, names in rows.items() if names & group}
        print(f"\n### {title}: {len(chosen)} functions\n\n| Library | Object | Function | Allocator |\n|---|---|---|---|")
        for (archive, member, function), names in sorted(chosen.items()):
            print(f"| {archive} | {member} | {function} | {', '.join(sorted(names))} |")
