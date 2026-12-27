#!/usr/bin/env python3
"""Figures of the slides: the drawings of report/make_figures.py in the style of the slides.

    python slides/make_figures.py        (needs matplotlib)
"""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "report"))
import make_figures as base  # noqa: E402


def main():
    qemu = base.load_qemu()
    board = {m: base.read(ROOT / f"results/kernel-{m}.txt") for m in base.MODES[:6]}
    folder = ROOT / "slides/figures"
    folder.mkdir(exist_ok=True)
    jobs = [("frames", base.fig_frames, qemu, (5.7, 2.15)), ("psram", base.fig_psram, board, (5.7, 1.95)),
            ("inversion", base.fig_inversion, qemu, (3.1, 1.75)), ("cost", base.fig_cost, board, (5.0, 2.0))]
    with base.plt.rc_context(base.SLIDES):
        for name, draw, data, size in jobs:
            fig = draw(data, size)
            fig.savefig(folder / f"{name}.pdf", metadata={"CreationDate": None})
            base.plt.close(fig)


if __name__ == "__main__":
    main()
