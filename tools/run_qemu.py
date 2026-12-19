"""Run a firmware built with kernel/qemu.defaults in Espressif QEMU and save its UART log.

Good for correctness tests on two emulated cores. Cycle counts, frame rate and deadlines
from an emulator say nothing about the chip.
"""
import argparse
import json
from pathlib import Path
import re
import subprocess
import tempfile
import time

from check_run import check

STOP = re.compile(r"^(END,.*|assert failed.*|abort\(\).*|.*Guru Meditation Error.*)$", re.M)


def flash_image(build):
    image = bytearray(b"\xff" * (16 << 20))
    for offset, name in json.loads((build / "flasher_args.json").read_text())["flash_files"].items():
        data = (build / name).read_bytes()
        image[int(offset, 0):int(offset, 0) + len(data)] = data
    return image


def run(qemu, build, out, seconds):
    if "CONFIG_MEMDOM_EMULATED=y" not in (build / "sdkconfig").read_text(encoding="utf-8"):
        raise SystemExit("Build with kernel/qemu.defaults first: QEMU has no temperature sensor.")
    out.parent.mkdir(parents=True, exist_ok=True)
    out.unlink(missing_ok=True)
    with tempfile.TemporaryDirectory() as folder:
        flash = Path(folder) / "flash.bin"
        flash.write_bytes(flash_image(build))
        errors = (Path(folder) / "qemu.log").open("w+")
        process = subprocess.Popen(
            [qemu, "-M", "esp32s3", "-m", "8M", "-smp", "2", "-nographic", "-no-reboot", "-monitor", "none",
             "-drive", f"file={flash},if=mtd,format=raw", "-global", "driver=ssi_psram,property=is_octal,value=true",
             "-serial", f"file:{out}"], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
            stderr=errors)
        try:
            limit = time.monotonic() + seconds
            while time.monotonic() < limit and process.poll() is None:
                text = out.read_text(encoding="utf-8", errors="replace") if out.exists() else ""
                if STOP.search(text):
                    time.sleep(0.5)  # Let the UART finish a panic report.
                    break
                time.sleep(0.25)
        finally:
            process.terminate()
            process.wait()
            errors.seek(0)
            messages = errors.read()
            errors.close()
    if not out.exists():
        raise SystemExit(f"QEMU did not start:\n{messages}")
    lines = out.read_text(encoding="utf-8", errors="replace").splitlines()
    # Keep experiment records and panics. Drop ROM and IDF start-up messages.
    record = re.compile(r"^[A-Z][A-Z0-9]*,|Guru Meditation|Debug exception|^assert failed|^abort\(\)")
    out.write_text("\n".join(line for line in lines if record.search(line)) + "\n", encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--qemu", default="qemu-system-xtensa")
    parser.add_argument("--seconds", type=int, default=120)
    args = parser.parse_args()
    run(args.qemu, args.build, args.out, args.seconds)
    try:
        print(check(args.out.read_text(encoding="utf-8").splitlines()))
    except (ValueError, KeyError) as error:
        raise SystemExit(f"{args.out}: {error}")
