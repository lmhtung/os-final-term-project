#!/usr/bin/env python3
"""Figures and tables of the report, computed from the raw logs (slides: slides/make_figures.py).

    python report/make_figures.py        (needs matplotlib)

Sources: results/qemu/ (10 runs per mode, pass or fail only) and results/kernel-M?.txt (one
run per mode on the board, with the kernel before the extension). The two are never mixed.
"""
import json
import statistics
import sys
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import matplotlib  # noqa: E402

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
from check_run import fields  # noqa: E402

TABLES = ROOT / "report/tables"
GRAY, NAVY, RED, BLUE = "#8593A3", "#003366", "#C02034", "#4E79A7"
MODES = [f"M{m}" for m in range(7)]
NAMES = ["gốc", "ghi sổ", "hạn mức", "chờ", "dự trữ", "thích nghi", "kế thừa"]
NUMBERS = {}
LABEL = {"facecolor": "white", "edgecolor": "none", "pad": 0.8}  # keeps grid lines off the numbers

REPORT = {
    "font.family": "serif", "font.serif": ["Times New Roman", "Liberation Serif"], "mathtext.fontset": "stix",
    "font.size": 10, "axes.titlesize": 10, "legend.fontsize": 8.5, "xtick.labelsize": 9, "ytick.labelsize": 9,
    "xtick.direction": "in", "ytick.direction": "in", "xtick.top": True, "ytick.right": True,
    "axes.grid": True, "grid.color": "#c8c8c8", "grid.linestyle": ":", "grid.linewidth": 0.6,
    "axes.axisbelow": True, "legend.fancybox": False, "legend.edgecolor": "black", "legend.framealpha": 1.0,
    "lines.linewidth": 1.3, "savefig.bbox": "tight", "savefig.pad_inches": 0.02, "pdf.fonttype": 42,
}
SLIDES = {
    "font.family": ["Noto Sans", "DejaVu Sans"], "mathtext.fontset": "dejavusans", "font.size": 8.5,
    "axes.titlesize": 9, "legend.fontsize": 8, "xtick.labelsize": 8, "ytick.labelsize": 8,
    "axes.spines.top": False, "axes.spines.right": False, "axes.grid": True, "axes.grid.axis": "y",
    "grid.color": "#d9d9d9", "grid.linewidth": 0.5, "axes.axisbelow": True, "legend.frameon": False,
    "lines.linewidth": 1.5, "savefig.bbox": "tight", "savefig.pad_inches": 0.03, "pdf.fonttype": 42,
}


def vn(value, digits=None):
    """Vietnamese number: 12.345,6"""
    text = f"{value:,}" if digits is None else f"{value:,.{digits}f}"
    return text.translate(str.maketrans(",.", ".,"))


def span(values, digits=None):
    low, high = min(values), max(values)
    return vn(low, digits) if low == high else f"{vn(low, digits)}--{vn(high, digits)}"


def read(path):
    rows = defaultdict(list)
    for line in path.read_text().splitlines():
        rows[line.partition(",")[0]].append(fields(line))
    return rows


def load_qemu():
    folder = ROOT / "results/qemu"
    manifest = json.loads((folder / "manifest.json").read_text())
    runs = {"ext": defaultdict(list), "w2": defaultdict(list)}
    for name in manifest["order"]:
        assert manifest["runs"][name] == "PASS", name
        suite, mode, _ = name.split("-")
        runs[suite][mode].append(read(folder / f"{name}.txt"))
    return runs


def numbers(runs, record, key):
    return [int(row[key]) for run in runs for row in run[record]]


def write(name, rows):
    (TABLES / name).write_text("\n".join(" & ".join(row) + r" \\" for row in rows) + "\n")


def hoard(runs, by, b):
    rows = [r for run in runs for r in run["HOARD"] if (r["by"], r["b"]) == (by, b)]
    failed, total = sum(int(r["b_failed"]) for r in rows), sum(int(r["b_samples"]) for r in rows)
    return f"{failed}/{total}"


def cell(text):
    failed, _ = text.split("/")
    return rf"\bad{{{text}}}" if failed != "0" else rf"\good{{{text}}}"


def tables(qemu, board):
    ext, w2 = qemu["ext"], qemu["w2"]
    write("hoard.tex", [[m, cell(hoard(ext[m], "A", "dynamic")), cell(hoard(ext[m], "SYSTEM", "dynamic")),
                         cell(hoard(ext[m], "SYSTEM", "static"))] for m in MODES])
    write("w2.tex", [[m, span(numbers(w2[m], "W2", "processed")), span(numbers(w2[m], "W2", "dropped")),
                      span([v / 1000 for v in numbers(w2[m], "W2", "blocked_ticks")], 2)
                      if any(numbers(w2[m], "W2", "blocked_ticks")) else "0",
                      span([v / 1000 for v in numbers(w2[m], "W2", "age_max")], 2),
                      span(numbers(w2[m], "W2", "recovery_ticks"))] for m in MODES])
    rows = []
    for mode, name in zip(MODES[:6], NAMES):
        run = board[mode]
        image, temp = run["IMAGE"][0], run["TEMP"][0]
        waits = run["ACCOUNT"][0]["waits"] if run["ACCOUNT"] else "0"
        rows.append([f"{mode} ({name})", f"{image['processed']}/96", vn(int(image["elapsed_us"]) / 1e6, 2),
                     vn(float(image["fps"]), 2), f"{vn(int(temp['on_time']))}/{vn(int(temp['samples']))}", waits])
    write("board.tex", rows)

    rows = []
    for mode in MODES[:6]:
        bench = {(r["op"], r["bytes"]): r for r in board[mode]["BENCH"]}
        row = [mode]
        for key in [("alloc_free", "256"), ("queue_pair", "256")]:
            row += [vn(int(bench[key]["p50"])), vn(int(bench[key]["p99"]))]
        rows.append(row)
    write("cost.tex", rows)

    every = [run for suite in qemu.values() for mode in suite.values() for run in mode]
    for label, record, key in [("t26_rounds", "T26", "rounds"), ("t26_blocked", "T26", "blocked"),
                               ("t26_lost", "T26", "lost"), ("t17_served", "T17", "served"),
                               ("t17_denied", "T17", "denied"), ("t17_corrupt", "T17", "corrupt"),
                               ("t17_broken", "T17", "broken"), ("mix_rounds", "MIX", "rounds"),
                               ("mix_wrong", "MIX", "wrong_priority"), ("w1_ops", "W1", "a_ops")]:
        NUMBERS[label] = sum(numbers(every, record, key))
    NUMBERS["runs"] = len(every)
    for m in MODES:
        NUMBERS[f"ext_processed_{m}"] = span(numbers(ext[m], "IMAGE", "processed"))
        wait = numbers(ext[m], "INVERSION", "high_wait_ticks")
        if wait:
            NUMBERS[f"inversion_{m}"] = span(wait)
        on_time, samples = (sum(numbers(w2[m], "TEMP", k)) for k in ["on_time", "samples"])
        NUMBERS[f"w2_b_on_time_{m}"] = f"{on_time}/{samples}"
    cost = {m: {r["op"] + r["bytes"]: int(r["p50"]) for r in board[m]["BENCH"]} for m in MODES[:6]}
    for op in ["alloc_free256", "queue_pair256"]:
        extra = cost["M5"][op] - cost["M0"][op]
        NUMBERS[f"cost_{op}"] = f"+{extra} cycles = {extra / 240:.2f} us; M0->M1 +{cost['M1'][op] - cost['M0'][op]}"


def rows(ax, modes):
    ax.set_yticks(range(len(modes)), [f"{m}  {NAMES[int(m[1])]}" for m in modes])
    ax.set_ylim(len(modes) - 0.5, -0.5)
    ax.grid(axis="y", visible=False)
    ax.grid(axis="x", visible=True)
    ax.spines["left"].set_visible(False)
    ax.tick_params(axis="y", length=0)


def fig_frames(qemu, size):
    fig, axes = plt.subplots(1, 2, figsize=size, sharey=True)
    for ax, suite, total, title in [(axes[0], "ext", 96, "Ảnh đến dồn dập: 96 ảnh"),
                                    (axes[1], "w2", 144, "Bên nhận chậm lại: 144 ảnh")]:
        for i, mode in enumerate(MODES):
            values = numbers(qemu[suite][mode], "IMAGE", "processed")
            mean, full = statistics.mean(values), min(values) == total
            color = NAVY if full else GRAY
            ax.plot([min(values), max(values)], [i, i], color=color, lw=1.6)
            ax.plot(mean, i, "o", color=color, ms=6)
            left = mean > total * 0.6
            ax.annotate(span(values).replace("--", "–"), (min(values) if left else max(values), i), (-7 if left else 7, 0),
                        textcoords="offset points", bbox=LABEL, ha="right" if left else "left", va="center",
                        fontweight="bold" if full else "normal")
        rows(ax, MODES)
        ax.set_xlim(0, total * 1.05)
        ax.set_xticks([0, total // 3, 2 * total // 3, total])
        ax.set_title(title, fontweight="bold")
        ax.set_xlabel("Số ảnh xử lý được")
    fig.tight_layout(w_pad=1.5)
    return fig


def fig_psram(board, size):
    fig, axes = plt.subplots(1, 2, figsize=size, sharey=True)
    mib = 1024 * 1024
    for ax, mode, title in [(axes[0], "M4", "M4: trần cố định"), (axes[1], "M5", "M5: trần thích nghi")]:
        data = board[mode]["FRAME"]
        t = [int(r["elapsed_ms"]) / 1000 for r in data]
        used, limit = ([int(r[k]) / mib for r in data] for k in ["used", "limit"])
        ax.fill_between(t, used, color=BLUE, alpha=0.3, lw=0)
        ax.plot(t, used, color=BLUE, lw=1.4)
        ax.plot(t, limit, color=RED, lw=1.4, ls="--")
        ax.set_title(title, fontweight="bold")
        ax.set_xlabel("Thời gian (giây)")
        ax.set_xlim(0, 12.8)
        ax.set_xticks([0, 4, 8, 12])
        ax.set_ylim(0, 8.6)
        ax.set_yticks([0, 2, 4, 6, 7.5], ["0", "2", "4", "6", "7,5"])
    axes[0].set_ylabel("PSRAM của A (MiB)")
    fig.tight_layout(w_pad=1.5)
    return fig


def fig_inversion(qemu, size):
    fig, ax = plt.subplots(figsize=size)
    modes = MODES[3:]
    for i, mode in enumerate(modes):
        waits = numbers(qemu["ext"][mode], "INVERSION", "high_wait_ticks")
        good = mode == "M6"
        ax.plot(statistics.mean(waits), i, "o", color=NAVY if good else GRAY, ms=6)
        ax.annotate(span(waits).replace("--", "–"), (statistics.mean(waits), i), (7 if good else -7, 0),
                    textcoords="offset points", bbox=LABEL, ha="left" if good else "right", va="center",
                    fontweight="bold" if good else "normal")
    rows(ax, modes)
    ax.set_xlim(0, 330)
    ax.set_xticks([0, 100, 200, 300])
    ax.set_xlabel("H phải chờ (tick)")
    return fig


def fig_cost(board, size):
    fig, axes = plt.subplots(1, 2, figsize=size, sharey=True)
    for ax, op, title in [(axes[0], "alloc_free", "Cấp và trả 256 byte"), (axes[1], "queue_pair", "Tạo và xóa hàng đợi")]:
        for i, mode in enumerate(MODES[:6]):
            row = next(r for r in board[mode]["BENCH"] if r["op"] == op and r["bytes"] == "256")
            p50, p99 = int(row["p50"]) / 240, int(row["p99"]) / 240
            color = GRAY if i == 0 else NAVY
            ax.plot([p50, p99], [i, i], color=color, lw=1.4)
            ax.plot(p50, i, "o", color=color, ms=6)
            ax.annotate(vn(p50, 1), (p50, i), (-7, 0), textcoords="offset points", bbox=LABEL, ha="right", va="center")
        rows(ax, MODES[:6])
        ax.set_xlim(0, 19)
        ax.set_title(title, fontweight="bold")
        ax.set_xlabel("Micro giây")
    fig.tight_layout(w_pad=1.5)
    return fig


def main():
    qemu = load_qemu()
    board = {m: read(ROOT / f"results/kernel-{m}.txt") for m in MODES[:6]}
    TABLES.mkdir(exist_ok=True)
    tables(qemu, board)
    (TABLES / "numbers.txt").write_text("".join(f"{k}: {v}\n" for k, v in NUMBERS.items()))
    jobs = [("frames", fig_frames, qemu, (6.2, 2.5)), ("psram", fig_psram, board, (6.2, 2.3)),
            ("inversion", fig_inversion, qemu, (4.4, 1.9)), ("cost", fig_cost, board, (6.2, 2.3))]
    with plt.rc_context(REPORT):
        for name, draw, data, size in jobs:
            fig = draw(data, size)
            fig.savefig(ROOT / "report/figures" / f"{name}.pdf", metadata={"CreationDate": None})
            plt.close(fig)
    print((TABLES / "numbers.txt").read_text())


if __name__ == "__main__":
    main()
