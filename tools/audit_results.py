"""Проверка сохранённых измерений; вычисления программ заново не запускаются."""
import argparse
import csv
import hashlib
import itertools
import json
import math
from collections import Counter, defaultdict
from pathlib import Path


def read_csv(path):
    with path.open(newline="", encoding="utf-8") as stream:
        return list(csv.DictReader(stream))


def require(condition, message):
    if not condition:
        raise ValueError(message)


def near(left, right):
    return math.isclose(left, right, rel_tol=1e-9, abs_tol=1e-9)


def config(path):
    result = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        line = line.split("#", 1)[0].strip()
        if line:
            key, value = line.split("=", 1)
            require(key.strip() not in result, "повтор параметра сценария")
            result[key.strip()] = value.strip()
    return result


def integers(c, key):
    return [int(value) for value in c[key].split(",")]


def complete(actual, expected, label):
    require(Counter(actual) == Counter(expected), label + ": пропуск или повтор конфигурации")


def audit(root, project):
    counts, runs = Counter(), []
    max_balance = 0.0
    for run in sorted(path for path in root.iterdir() if path.is_dir()):
        if not (run / "meta.txt").exists():
            continue
        require((run / "exit-code.txt").read_text().strip() == "0", run.name + ": код завершения")
        meta = (run / "meta.txt").read_text(encoding="utf-8")
        command = next(line[8:] for line in meta.splitlines() if line.startswith("command="))
        hashes = 0
        for line in meta.splitlines():
            fields = line.split(maxsplit=1)
            if len(fields) != 2 or len(fields[0]) != 64:
                continue
            if not all(ch in "0123456789abcdef" for ch in fields[0]):
                continue
            relative = Path(fields[1])
            require(not relative.is_absolute() and ".." not in relative.parts, "путь контрольной суммы")
            if relative.parts[0] == "build":
                continue  # Исполняемый файл в архив результатов не входит.
            source = project / relative
            require(source.is_file(), "нет исходника " + fields[1])
            require(hashlib.sha256(source.read_bytes()).hexdigest() == fields[0],
                    "отличается исходник " + fields[1])
            hashes += 1
        require(hashes > 0, run.name + ": нет контрольных сумм исходников")
        item = {"run": run.name, "command": command, "source_hashes_checked": hashes, "modules": {}}
        for scenario in sorted(run.glob("*/scenario.case")):
            name, directory = scenario.parent.name, scenario.parent
            c = config(scenario)
            rows = read_csv(directory / (name + ".csv"))
            counts[name] += len(rows)
            details = {"rows": len(rows)}
            repeats = range(1, int(c.get("repeats", "3")) + 1) if command.startswith("bench ") else [1]
            if name == "poisson":
                expected = [(n, "seq", 1, r) for n in integers(c, "n") for r in repeats]
                expected += [(n, "async", p, r) for n in integers(c, "n")
                             for p in integers(c, "threads") for r in repeats]
                if int(c.get('block_size', '0')) > 0:
                    expected += [(n, 'block', p, r) for n in integers(c, 'n')
                                 for p in integers(c, 'threads') for r in repeats]
                complete([(int(r["n"]), r["method"], int(r["threads"]), int(r["run"]))
                          for r in rows], expected, name)
                for r in rows:
                    require(float(r["seconds"]) > 0, "неположительное время решения")
                    require(r["converged"] == "1", "критерий не достигнут")
                    criterion = "max_change" if c.get("stop") == "change" else "max_residual"
                    require(float(r[criterion]) <= float(c["tolerance"]), "превышен порог")
                    require(float(r["max_error"]) >= 0, "неверная ошибка решения")
                details["max_residual"] = max(float(r["max_residual"]) for r in rows)
                details["max_error"] = max(float(r["max_error"]) for r in rows)
            elif name == "paths":
                sizes = sorted({int(r["vertices"]) for r in rows}) if "graph_file" in c else integers(c, "vertices")
                expected = list(itertools.product(sizes, ("none", "sync", "async"),
                                                  integers(c, "threads"), repeats))
                complete([(int(r["vertices"]), r["mode"], int(r["threads"]), int(r["run"]))
                          for r in rows], expected, name)
                for r in rows:
                    require(float(r["total_seconds"]) > 0, "неположительное время поиска")
                    require(int(r["records"]) == (0 if r["mode"] == "none" else int(r["vertices"]) ** 2),
                            "неверный счётчик записей")
                    require(0 <= int(r["queue_peak"]) <= int(c.get("queue_capacity", "4")), "вместимость очереди")
                    require(float(r["compute_finished_s"]) <= float(r["total_seconds"]), "порядок времён поиска")
                    if r["mode"] != "none":
                        require(0 <= float(r["first_write_s"]) <= float(r["total_seconds"]), "порядок времён записи")
                selected = [r for r in rows if r["mode"] == "async"]
                details["async_runs"] = len(selected)
                details["active_at_flush"] = sum(int(r["overlapped"]) for r in selected)
                details["first_write_before_last_search"] = sum(
                    float(r["first_write_s"]) < float(r["compute_finished_s"]) for r in selected)
            elif name == "network":
                key = lambda r: (r["mode"], int(r["workers"]), int(r["batch"]), int(r["capacity"]))
                expected = list(itertools.product(("ideal", "blocking", "queued"),
                                                  integers(c, "workers"), integers(c, "batch"), integers(c, "capacity")))
                complete([key(r) for r in rows], expected, name)
                workers = read_csv(directory / "workers.csv")
                counts["workers"] += len(workers)
                grouped = defaultdict(list)
                for worker in workers:
                    grouped[key(worker)].append(worker)
                useful = float(rows[0]["useful_seconds"])
                records = int(c["records"])
                for r in rows:
                    mode, p, batch, capacity = key(r)
                    duration, busy = float(r["model_seconds"]), float(r["useful_seconds"])
                    packets = (records + batch - 1) // batch
                    require(duration > 0 and near(busy, useful), "изменилась полезная работа")
                    require(int(r["completed"]) == records and int(r["packets"]) == packets, "учёт записей и пакетов")
                    require(near(float(r["utilization"]), busy / (p * duration)), "занятость вычислителей")
                    require(near(float(r["idle_fraction"]), 1 - busy / (p * duration)), "доля простоя")
                    require(0 <= int(r["input_peak"]) <= capacity and 0 <= int(r["output_peak"]) <= capacity,
                            "вместимость сетевой очереди")
                    channel = 0 if mode == "ideal" else packets * (float(c.get("latency_in", .002)) + float(c.get("latency_out", .002))) + records * (int(c.get("input_bytes", 64)) / float(c.get("rate_in", 2e6)) + int(c.get("output_bytes", 16)) / float(c.get("rate_out", 2e6)))
                    require(near(float(r["channel_seconds"]), channel), "время общего канала")
                    require(duration + 1e-8 >= channel, "нарушена нижняя граница канала")
                    local = packets * (float(c.get("take_cost", .00001)) + float(c.get("put_cost", .00001))) if mode == "queued" else 0
                    require(near(float(r["queue_seconds"]), local), "стоимость очередных операций")
                    group = grouped[key(r)]
                    complete([int(w["worker"]) for w in group], range(p), "вычислители")
                    require(near(sum(float(w["useful_seconds"]) for w in group), busy), "сумма полезного времени")
                    for w in group:
                        parts = [float(w[k]) for k in ("useful_seconds", "input_wait_s", "output_wait_s", "queue_s", "tail_s")]
                        require(all(value >= -1e-9 for value in parts), "отрицательная часть времени")
                        total = sum(parts)
                        max_balance = max(max_balance, abs(total - duration))
                        require(near(total, duration), "баланс времени вычислителя")
                        require(near(float(w["utilization"]), parts[0] / duration), "занятость отдельного вычислителя")
                details["worker_rows"] = len(workers)
            else:
                raise ValueError("неизвестный модуль " + name)
            item["modules"][name] = details
        require(item["modules"], run.name + ": нет измерений")
        runs.append(item)
    require(runs, "не найдены каталоги запусков")
    return {"status": "passed", "runs": runs, "row_counts": dict(counts),
            "max_worker_balance_difference_seconds": max_balance,
            "limits": ["Маршруты и расстояния не перепроверяются по счётчикам CSV.",
                       "Контрольные суммы не восстанавливают отсутствующую историю Git."]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("runs", type=Path)
    parser.add_argument("--project", type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    report = audit(args.runs, args.project)
    if args.out:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print("проверены запуски:", len(report["runs"]))
    print("строки:", report["row_counts"])
    print("максимальное расхождение баланса, с:", report["max_worker_balance_difference_seconds"])


if __name__ == "__main__":
    main()
