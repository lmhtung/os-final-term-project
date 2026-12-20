"""Check the compiled FreeRTOS source paths, mode and linked kernel symbols."""
import argparse
import json
from pathlib import Path
import re


PROJECT = Path(__file__).resolve().parents[1]


def check_fresh(build, compiled):
    """A failed build leaves the old binary behind. Do not verify that one."""
    linked = (build / "os-btl.map").stat().st_mtime
    main = PROJECT / "main"
    sources = [path for path in main.iterdir() if path.suffix == ".h" or path.resolve() in compiled]
    for path in [*sources, build / "kernel_src" / "freertos.patch"]:
        if path.stat().st_mtime > linked:
            raise ValueError(f"{path.name} is newer than the linked firmware. Build again.")
    reviewed = (PROJECT / "kernel" / "freertos.patch").read_text(encoding="utf-8")
    if (build / "kernel_src" / "freertos.patch").read_text(encoding="utf-8") != reviewed:
        raise ValueError(f"Generated patch differs from kernel/freertos.patch. Review {build / 'kernel_src' / 'freertos.patch'} and the ESP-IDF revision before flashing.")


def verify(build, mode):
    root = build / "kernel_src"
    config = (build / "sdkconfig").read_text(encoding="utf-8").splitlines()
    enabled = "CONFIG_FREERTOS_MEMDOM=y" in config
    if enabled != bool(mode) or (enabled and f"CONFIG_FREERTOS_MEMDOM_MODE={mode}" not in config):
        raise ValueError("Requested mode differs from sdkconfig")
    commands = json.loads((build / "compile_commands.json").read_text(encoding="utf-8"))
    compiled = {Path(entry["file"]).resolve() for entry in commands}
    for source in ["FreeRTOS-Kernel/tasks.c", "heap_idf.c", "memdom.c"]:
        expected = enabled or source != "memdom.c"
        if ((root / "freertos" / source).resolve() in compiled) != expected:
            raise ValueError(f"Unexpected source selection for {source}")
    check_fresh(build, compiled)
    symbols = (build / "os-btl.map").read_text(encoding="utf-8", errors="replace")
    addresses = dict((name, address) for address, name in
                     re.findall(r"^\s*(0x[0-9a-f]+)\s+(\w+)\s*$", symbols, re.M))
    print("IDF", (root / "idf-revision.txt").read_text().strip())
    for name, minimum in {"pvPortMalloc": 0, "pvMemDomainAlloc": 1,
                          "xTaskCreatePinnedToCoreInDomain": 1, "vMemDomainBlock": 3}.items():
        if (name in addresses) != (mode >= minimum):
            raise ValueError(f"Unexpected link map for {name}")
        print(name, addresses.get(name, "disabled"))
    print(f"M{mode} verified in {build}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("mode", type=int, choices=range(7))
    args = parser.parse_args()
    verify(args.build, args.mode)
