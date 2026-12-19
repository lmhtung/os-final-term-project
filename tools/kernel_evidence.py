"""Print the evidence that the kernel itself was changed, from builds of this project.

1. Which files of the FreeRTOS component differ from ESP-IDF, and by how many lines.
2. The size of the real TCB in every build, read from the debug information.
3. With CONFIG_FREERTOS_MEMDOM off, the patched sources compile to the same machine code as
   the original ones. Only __LINE__ and __FILE__ are fixed, because the patch moves lines.
"""
import argparse
import json
from pathlib import Path
import re
import shlex
import subprocess
import tempfile

PROJECT = Path(__file__).resolve().parents[1]


def diffstat(patch):
    rows, name, new = [], None, False
    for line in patch.read_text(encoding="utf-8").splitlines():
        if line.startswith("--- "):
            new = line == "--- /dev/null"
        elif line.startswith("+++ "):
            name = line[4:].removeprefix("b/")
            rows.append([name, 0, 0, new])
        elif rows and line.startswith("+"):
            rows[-1][1] += 1
        elif rows and line.startswith("-"):
            rows[-1][2] += 1
    return rows


def commands(build):
    for entry in json.loads((build / "compile_commands.json").read_text(encoding="utf-8")):
        yield Path(entry["file"]).resolve(), entry


def tcb_size(build):
    compiler = next(commands(build))[1]["command"].split()[0]
    gdb = re.sub(r".*(xtensa-esp32s3-elf-)gcc(\.exe)?$", r"\1gdb\2", compiler)
    output = subprocess.run([gdb, "-batch", "-ex", "print sizeof(TCB_t)", "-ex", "print sizeof(StaticTask_t)",
                             str(build / "os-btl.elf")], capture_output=True, text=True, check=True).stdout
    return [int(value) for value in re.findall(r"\$\d+ = (\d+)", output)]


def machine_code(command, source, folder, replace=()):
    """Compile one file and return its sections with relocations, without debug information."""
    args = shlex.split(re.sub(r'\\(?!")', "/", command))  # Windows paths, but not escaped quotes.
    for old, new in replace:
        args = [arg.replace(old, new) for arg in args]
    output = folder / "unit.o"
    args[args.index("-o") + 1] = str(output)
    args[args.index("-c") + 1] = str(source)
    args += ["-g0", "-D__LINE__=1", '-D__FILE__="unit"', "-w", "-Wno-error"]
    result = subprocess.run(args, cwd=folder, capture_output=True, text=True)
    if result.returncode:
        raise SystemExit(f"{source.name} does not compile on its own:\n{result.stderr[-3000:]}")
    objdump = re.sub(r"gcc(\.exe)?$", r"objdump\1", args[0])
    text = subprocess.run([objdump, "-s", "-r", "-d", str(output)], capture_output=True, text=True, check=True).stdout
    return text.partition("file format")[2]  # The text before it is the path of the object.


def compare_native(build, idf):
    patched_root = (build / "kernel_src" / "freertos").resolve()
    original_root = (idf / "components" / "freertos").resolve()
    files = [row[0] for row in diffstat(PROJECT / "kernel" / "freertos.patch") if row[0].endswith(".c") and not row[3]]
    table = dict(commands(build))
    for name in files:
        entry = table[patched_root / name]
        with tempfile.TemporaryDirectory() as first, tempfile.TemporaryDirectory() as second:
            ours = machine_code(entry["command"], patched_root / name, Path(first))
            theirs = machine_code(entry["command"], original_root / name, Path(second),
                                     [(patched_root.as_posix(), original_root.as_posix())])
        functions = len(re.findall(r"^[0-9a-f]{8} <\w+>:", ours, re.M))
        yield name, functions, ours == theirs


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--native", type=Path, required=True, help="build directory of mode M0")
    parser.add_argument("--idf", type=Path, required=True, help="unmodified ESP-IDF used for that build")
    parser.add_argument("builds", type=Path, nargs="*", help="other builds whose TCB size to print")
    args = parser.parse_args()
    revision = (args.native / "kernel_src" / "idf-revision.txt").read_text().strip()
    print(f"ESP-IDF {revision}\n\n| File in components/freertos | Added | Removed | |\n|---|---:|---:|---|")
    rows = diffstat(PROJECT / "kernel" / "freertos.patch")
    for name, added, removed, new in rows:
        print(f"| {name} | {added} | {removed} | {'new file' if new else 'patched'} |")
    print(f"| Total | {sum(row[1] for row in rows)} | {sum(row[2] for row in rows)} | {len(rows)} files |")
    print("\n| Build | Mode | TCB_t | StaticTask_t |\n|---|---|---:|---:|")
    for build in [args.native, *args.builds]:
        config = (build / "sdkconfig").read_text(encoding="utf-8")
        mode = re.search(r"^CONFIG_FREERTOS_MEMDOM_MODE=(\d)", config, re.M)
        tcb, static = tcb_size(build)
        print(f"| {build.name} | M{mode[1] if mode else 0} | {tcb} | {static} |")
    print("\n| Feature off: file | Functions | Machine code equals the original |\n|---|---:|---|")
    same = True
    for name, functions, equal in compare_native(args.native, args.idf):
        same &= equal
        print(f"| {name} | {functions} | {'yes' if equal else 'NO'} |")
    if not same:
        raise SystemExit("The patch changes code even when the feature is off.")


if __name__ == "__main__":
    main()
