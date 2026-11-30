#!/usr/bin/env python3
"""Сводка CSV без внешних зависимостей."""
import csv
import statistics
import sys
from collections import defaultdict
from pathlib import Path


def table(rows, headers):
    return "\n".join([
        "| " + " | ".join(headers) + " |",
        "| " + " | ".join("---" for _ in headers) + " |",
        *("| " + " | ".join(map(str, row)) + " |" for row in rows),
    ])


def main():
    if len(sys.argv) != 2:
        raise SystemExit("запуск: python3 tools/summary.py runs/имя_опыта")
    root = Path(sys.argv[1])
    lines = ["# Сводка эксперимента", ""]
    found = False
    for name in ("poisson", "paths", "network"):
        path = root / name / (name + ".csv")
        if not path.exists():
            path = root / (name + ".csv")
        if not path.exists():
            continue
        found = True
        with path.open(newline="", encoding="utf-8") as stream:
            rows = list(csv.DictReader(stream))
        lines += ["## " + name, ""]
        if name == "poisson":
            grouped = defaultdict(list)
            for r in rows:
                grouped[(int(r["n"]), r["method"], int(r["threads"]))].append(r)
            output = []
            for (n, method, threads), group in sorted(grouped.items()):
                time = statistics.median(float(r["seconds"]) for r in group)
                seq = statistics.median(float(r["seconds"]) for r in grouped[(n, "seq", 1)])
                output.append([n, method, threads, f"{time:.6g}", f"{seq/time:.3g}",
                               f"{max(float(r['max_error']) for r in group):.4g}",
                               f"{max(float(r['max_residual']) for r in group):.4g}"])
            lines += [table(output, ["n", "метод", "потоки", "медиана, с", "ускорение", "ошибка", "невязка"])]
        elif name == "paths":
            grouped = defaultdict(list)
            for r in rows:
                grouped[(int(r["vertices"]), r["mode"], int(r["threads"]))].append(r)
            output = []
            for (n, mode, p), group in sorted(grouped.items()):
                output.append([n, mode, p, f"{statistics.median(float(r['total_seconds']) for r in group):.6g}",
                               sum(int(r["overlapped"]) for r in group), len(group)])
            lines += [table(output, ["вершин", "режим", "потоки", "медиана, с", "с перекрытием", "повторов"])]
        else:
            output = []
            for p in sorted({int(r["workers"]) for r in rows}):
                for mode in ("ideal", "blocking", "queued"):
                    group = [r for r in rows if int(r["workers"]) == p and r["mode"] == mode]
                    best = min(group, key=lambda r: float(r["model_seconds"]))
                    output.append([p, mode, best["batch"], best["capacity"],
                                   f"{float(best['model_seconds']):.6g}", f"{100*float(best['utilization']):.2f}%"])
            lines += [table(output, ["p", "режим", "m", "q", "время модели, с", "занятость"]), "",
                      "Выбраны лучшие параметры среди исследованных; глобальный оптимум не утверждается."]
        lines.append("")
    if not found:
        raise SystemExit("в папке не найдены CSV лабораторных")
    result = root / "summary.md"
    result.write_text("\n".join(lines), encoding="utf-8")
    print(result)


if __name__ == "__main__":
    main()
