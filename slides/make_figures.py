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
    board = base.load("board-01")
    folder = ROOT / "slides/figures"
    folder.mkdir(exist_ok=True)
    jobs = [("frames", base.fig_frames, (5.7, 2.15)), ("psram", base.fig_psram, (5.7, 1.95)),
            ("inversion", base.fig_inversion, (3.1, 1.75)), ("cost", base.fig_cost, (5.0, 2.2))]
    with base.plt.rc_context(base.SLIDES):
        for name, draw, size in jobs:
            fig = draw(board, size)
            fig.savefig(folder / f"{name}.pdf", metadata={"CreationDate": None})
            base.plt.close(fig)


if __name__ == "__main__":
    main()
