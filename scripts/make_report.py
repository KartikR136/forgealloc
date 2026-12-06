#!/usr/bin/env python3
"""Turns results.csv (from ff_bench) into a markdown table and, if matplotlib exists, a chart.
Usage: python3 scripts/make_report.py results.csv"""
import csv, sys
from collections import defaultdict

path = sys.argv[1] if len(sys.argv) > 1 else "results.csv"
data = defaultdict(dict)  # (workload, threads) -> {allocator: ops_per_sec}
for r in csv.DictReader(open(path)):
    data[(r["workload"], int(r["threads"]))][r["allocator"]] = float(r["ops_per_sec"])

print("| Workload | Threads | glibc (Mops/s) | ForgeAlloc (Mops/s) | Speedup |")
print("|---|---|---|---|---|")
for (w, n), d in sorted(data.items(), key=lambda kv: (kv[0][0], kv[0][1])):
    g, f = d.get("glibc", 0), d.get("forgealloc", 0)
    print(f"| {w} | {n} | {g/1e6:.2f} | {f/1e6:.2f} | {f/g:.2f}x |")

try:
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
except ImportError:
    print("\n(matplotlib not installed: skipping chart. pip install matplotlib)", file=sys.stderr)
    sys.exit(0)

workloads = sorted({w for w, _ in data})
fig, axes = plt.subplots(1, len(workloads), figsize=(4.2 * len(workloads), 3.6))
if len(workloads) == 1:
    axes = [axes]
for ax, w in zip(axes, workloads):
    threads = sorted(n for ww, n in data if ww == w)
    for alloc in ("glibc", "forgealloc"):
        ax.plot(threads, [data[(w, n)][alloc] / 1e6 for n in threads], marker="o", label=alloc)
    ax.set_title(w); ax.set_xlabel("threads"); ax.set_ylabel("Mops/s")
    ax.set_xticks(threads); ax.grid(alpha=.3)
axes[0].legend()
plt.tight_layout()
plt.savefig("benchmark.png", dpi=130)
print("\nWrote benchmark.png", file=sys.stderr)