#!/usr/bin/env python3
"""Figures and tables of the report and the slides, computed from the raw logs.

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
GRAY, RED, BLUE, GREEN, AMBER = "#9A9A9A", "#C02034", "#0072BD", "#2E8B3E", "#D89A00"
MODES = [f"M{m}" for m in range(7)]
NUMBERS = {}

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
    names = ["gốc", "ghi sổ", "hạn mức", "chờ", "dự trữ", "thích nghi"]
    rows = []
    for mode, name in zip(MODES, names):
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


def fig_frames(qemu, size):
    fig, axes = plt.subplots(1, 2, figsize=size, sharey=True)
    for ax, suite, total, title in [(axes[0], "ext", 96, "Đợt 96 ảnh dồn dập"),
                                    (axes[1], "w2", 144, "Bên nhận chậm rồi hồi phục, 144 ảnh")]:
        for i, mode in enumerate(MODES):
            share = [100 * v / total for v in numbers(qemu[suite][mode], "IMAGE", "processed")]
            mean = statistics.mean(share)
            full = min(share) == 100
            ax.bar(i, mean, 0.66, color=BLUE if full else GRAY)
            if not full:
                ax.errorbar(i, mean, [[mean - min(share)], [max(share) - mean]], color="#333333", lw=0.8, capsize=2)
            ax.text(i, max(share) + 2.5, vn(mean, 0 if full else 1), ha="center", fontsize=8)
        ax.set_xticks(range(7), MODES)
        ax.set_title(title)
        ax.set_ylim(0, 115)
        ax.set_yticks(range(0, 101, 25))
    axes[0].set_ylabel("Ảnh được xử lý (%)")
    fig.tight_layout(w_pad=1.2)
    return fig


def fig_psram(board, size):
    fig, ax = plt.subplots(figsize=size)
    mib = 1024 * 1024
    for mode, color, name in [("M4", GRAY, "M4, trần cố định"), ("M5", RED, "M5, trần thích nghi")]:
        rows = board[mode]["FRAME"]
        t = [int(r["elapsed_ms"]) / 1000 for r in rows]
        ax.plot(t, [int(r["limit"]) / mib for r in rows], color=color, ls="--", label=f"{name}: hạn mức")
        ax.plot(t, [int(r["used"]) / mib for r in rows], color=color, marker="o", ms=3.2, label=f"{name}: đang giữ")
    ax.set_xlabel("Thời gian từ lúc bắt đầu tải (giây)")
    ax.set_ylabel("PSRAM của miền A (MiB)")
    ax.set_ylim(0, 8.4)
    ax.set_xlim(0, 12.8)
    ax.legend(loc="lower center", ncol=2 if size[0] > 4.5 else 1)
    return fig


def fig_inversion(qemu, size):
    fig, ax = plt.subplots(figsize=size)
    modes = MODES[3:]
    for i, mode in enumerate(modes):
        waits = numbers(qemu["ext"][mode], "INVERSION", "high_wait_ticks")
        mean = statistics.mean(waits)
        ax.barh(len(modes) - 1 - i, mean, 0.62, color=BLUE if mode == "M6" else GRAY)
        ax.text(mean + 5, len(modes) - 1 - i, span(waits).replace("--", "–"), va="center", fontsize=8.5)
    ax.axvline(300, color=RED, lw=1, ls="--")
    ax.text(296, 3.48, "tác vụ trung bình chiếm CPU 300 tick", color=RED, ha="right", va="bottom", fontsize=8)
    ax.set_yticks(range(4), modes[::-1])
    ax.set_xlim(0, 360)
    ax.set_ylim(-0.5, 3.95)
    ax.set_xlabel("Thời gian tác vụ ưu tiên cao phải chờ bộ nhớ (tick, QEMU)")
    ax.grid(axis="y", visible=False)
    return fig


def fig_cost(board, size):
    fig, axes = plt.subplots(1, 2, figsize=size, sharey=True)
    for ax, op, title in [(axes[0], "alloc_free", "Cấp và trả 256 byte"), (axes[1], "queue_pair", "Tạo và xóa queue")]:
        for i, mode in enumerate(MODES[:6]):
            row = next(r for r in board[mode]["BENCH"] if r["op"] == op and r["bytes"] == "256")
            for shift, key, color in [(-0.2, "p50", BLUE), (0.2, "p99", AMBER)]:
                ax.bar(i + shift, int(row[key]), 0.38, color=color, label=key.upper() if i == 0 else None)
        ax.set_xticks(range(6), MODES[:6])
        ax.set_title(title)
    axes[0].set_ylabel("Chu kỳ CPU (240 MHz)")
    axes[0].set_ylim(0, 5200)
    axes[0].yaxis.set_major_formatter(matplotlib.ticker.FuncFormatter(lambda v, _: vn(int(v))))
    axes[0].legend(loc="upper left", ncol=2)
    fig.tight_layout(w_pad=1.2)
    return fig


def main():
    qemu = load_qemu()
    board = {m: read(ROOT / f"results/kernel-{m}.txt") for m in MODES[:6]}
    TABLES.mkdir(exist_ok=True)
    tables(qemu, board)
    (TABLES / "numbers.txt").write_text("".join(f"{k}: {v}\n" for k, v in NUMBERS.items()))
    jobs = [("frames", fig_frames, qemu, (6.2, 2.5), (5.6, 2.15)), ("psram", fig_psram, board, (6.0, 2.9), (3.9, 2.45)),
            ("inversion", fig_inversion, qemu, (5.6, 2.1), (3.9, 2.0)), ("cost", fig_cost, board, (6.2, 2.5), (4.4, 2.2))]
    for style, folder, index in [(REPORT, "report", 3), (SLIDES, "slides", 4)]:
        with plt.rc_context(style):
            for job in jobs:
                fig = job[1](job[2], job[index])
                fig.savefig(ROOT / folder / "figures" / f"{job[0]}.pdf", metadata={"CreationDate": None})
                plt.close(fig)
    print((TABLES / "numbers.txt").read_text())


if __name__ == "__main__":
    main()
