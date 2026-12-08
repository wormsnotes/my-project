"""Reproduce savings, individual stocks, stock basket and mixed-portfolio checks."""

import argparse
import csv
import json
import math
from pathlib import Path
import subprocess


def metrics(path):
    with path.open(encoding="utf-8", newline="") as stream:
        rows = list(csv.DictReader(stream))
    n = len(rows)
    errors = [float(row["predicted_mean_usd"]) - float(row["actual_usd"]) for row in rows]
    baselines = [float(row["current_usd"]) - float(row["actual_usd"]) for row in rows]
    return {
        "observations": n,
        "first": rows[0],
        "last_date": rows[-1]["target_date"],
        "mae_usd": math.fsum(map(abs, errors)) / n,
        "rmse_usd": math.sqrt(math.fsum(e * e for e in errors) / n),
        "baseline_mae_usd": math.fsum(map(abs, baselines)) / n,
        "baseline_rmse_usd": math.sqrt(math.fsum(e * e for e in baselines) / n),
        "relative_mae_percent": math.fsum(
            abs(e) / float(row["current_usd"]) * 100 for e, row in zip(errors, rows)) / n,
        "baseline_relative_mae_percent": math.fsum(
            abs(e) / float(row["current_usd"]) * 100 for e, row in zip(baselines, rows)) / n,
        "covered": sum(int(row["covered"]) for row in rows),
        "coverage_percent": sum(int(row["covered"]) for row in rows) / n * 100,
        "brier_score": math.fsum(
            (float(row["loss_probability"]) - int(row["actual_loss"])) ** 2 for row in rows) / n,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", default="build/portfolio-risk")
    parser.add_argument("--output-dir", default="build/historical_suite")
    parser.add_argument("--samples", type=int, default=10000)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    binary = (root / args.binary).resolve()
    output = (root / args.output_dir).resolve()
    output.mkdir(parents=True, exist_ok=True)
    cases = {
        "savings": ["--rub", "100000", "--usd", "1000", "--eur", "500"],
        "sber": ["--stock", "SBER=100"],
        "gazp": ["--stock", "GAZP=100"],
        "stocks": ["--stock", "SBER=100", "--stock", "GAZP=100"],
        "mixed": ["--rub", "100000", "--usd", "1000", "--eur", "500",
                  "--stock", "SBER=100", "--stock", "GAZP=100"],
    }
    results = {}
    for case, holdings in cases.items():
        modes = ["independent"] if case == "savings" else ["fx-only", "independent"]
        for mode in modes:
            name = case + "_" + mode.replace("-", "_")
            path = output / (name + ".csv")
            command = [str(binary)] + holdings + [
                "--history-in", str(root / "data/moex_stocks_fx_2023_2025.csv"),
                "--train-end", "2024-12-31", "--samples", str(args.samples),
                "--seed", "42", "--stock-mode", mode, "--backtest-out", str(path)]
            completed = subprocess.run(command, cwd=root, capture_output=True,
                                       text=True, encoding="utf-8", check=True)
            (output / (name + ".txt")).write_text(completed.stdout, encoding="utf-8")
            results[name] = metrics(path)
            print(name, "MAE =", round(results[name]["mae_usd"], 6),
                  "coverage =", round(results[name]["coverage_percent"], 4), flush=True)
    summary = {"samples": args.samples, "seed": 42, "training_end": "2024-12-31",
               "data": "data/moex_stocks_fx_2023_2025.csv", "cases": results}
    (output / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
