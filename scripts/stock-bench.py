#!/usr/bin/env python3
"""Read-only benchmark collector and paired bootstrap summary (B02 / E4)."""
from __future__ import annotations

import argparse
import json
import math
import pathlib
import random
import statistics
import sys
from typing import Any


REQUIRED_FIELDS = (
    "run_id",
    "pair_id",
    "order",
    "image_digest",
    "commit",
    "device",
    "profile",
    "scenario",
    "elapsed_s",
    "energy_start_uWh",
    "energy_end_uWh",
    "uncertainty_Wh",
    "completed",
    "errors",
)


def validate_run(run: dict[str, Any]) -> None:
    for field in REQUIRED_FIELDS:
        if field not in run:
            raise ValueError(f"missing required field '{field}' in run {run.get('run_id')}")
    elapsed_s = float(run["elapsed_s"])
    if elapsed_s <= 0:
        raise ValueError(f"elapsed_s must be positive in run {run['run_id']}")
    e_start = run["energy_start_uWh"]
    e_end = run["energy_end_uWh"]
    if e_start is None or e_end is None:
        raise ValueError(f"missing battery sensor reading in run {run['run_id']}")
    e_start_f = float(e_start)
    e_end_f = float(e_end)
    if e_end_f > e_start_f:
        raise ValueError(f"charging or counter reset detected in run {run['run_id']}")
    if not run["completed"]:
        raise ValueError(f"incomplete workload run {run['run_id']}")
    if run["errors"]:
        raise ValueError(f"run {run['run_id']} recorded errors: {run['errors']}")


def compute_run_power(run: dict[str, Any]) -> tuple[float, float]:
    validate_run(run)
    drop_uwh = float(run["energy_start_uWh"]) - float(run["energy_end_uWh"])
    wh = drop_uwh / 1_000_000.0
    hours = float(run["elapsed_s"]) / 3600.0
    watts = wh / hours
    return wh, watts


def paired_bootstrap_ci(
    diffs: list[float],
    resamples: int = 10_000,
    seed: int = 20261221,
) -> tuple[float, float]:
    if not diffs:
        raise ValueError("cannot bootstrap empty diffs")
    rng = random.Random(seed)
    n = len(diffs)
    means: list[float] = []
    for _ in range(resamples):
        sample = [diffs[rng.randrange(n)] for _ in range(n)]
        means.append(statistics.median(sample))
    means.sort()
    lo_idx = max(0, int(math.floor(0.025 * (resamples - 1))))
    hi_idx = min(resamples - 1, int(math.ceil(0.975 * (resamples - 1))))
    return means[lo_idx], means[hi_idx]


def summarize_pairs(runs: list[dict[str, Any]], baseline_label: str, candidate_label: str) -> dict[str, Any]:
    by_pair: dict[str, dict[str, dict[str, Any]]] = {}
    for run in runs:
        validate_run(run)
        pair_id = str(run["pair_id"])
        arm = str(run.get("arm", run["image_digest"]))
        slot = by_pair.setdefault(pair_id, {})
        if arm in slot:
            raise ValueError(f"duplicate arm '{arm}' in pair {pair_id}")
        slot[arm] = run

    watts_diffs: list[float] = []
    wh_pct_diffs: list[float] = []
    pair_summaries: list[dict[str, Any]] = []

    for pair_id, arms in sorted(by_pair.items()):
        if baseline_label not in arms or candidate_label not in arms:
            raise ValueError(f"pair {pair_id} is missing baseline or candidate arm")
        base = arms[baseline_label]
        cand = arms[candidate_label]
        if base["device"] != cand["device"]:
            raise ValueError(f"switched device inside pair {pair_id}: {base['device']} vs {cand['device']}")
        if base["scenario"] != cand["scenario"]:
            raise ValueError(f"mismatched scenario inside pair {pair_id}")
        if base["profile"] != cand["profile"]:
            raise ValueError(f"mismatched power profile inside pair {pair_id}")

        base_wh, base_w = compute_run_power(base)
        cand_wh, cand_w = compute_run_power(cand)
        w_diff = cand_w - base_w
        pct_diff = ((cand_wh - base_wh) / base_wh * 100.0) if base_wh > 0 else 0.0
        watts_diffs.append(w_diff)
        wh_pct_diffs.append(pct_diff)
        pair_summaries.append(
            {
                "pair_id": pair_id,
                "base_Wh": round(base_wh, 6),
                "cand_Wh": round(cand_wh, 6),
                "base_W": round(base_w, 6),
                "cand_W": round(cand_w, 6),
                "delta_W": round(w_diff, 6),
                "delta_Wh_pct": round(pct_diff, 4),
            }
        )

    ci_lo, ci_hi = paired_bootstrap_ci(watts_diffs)
    return {
        "pair_count": len(pair_summaries),
        "median_delta_W": round(statistics.median(watts_diffs), 6),
        "min_delta_W": round(min(watts_diffs), 6),
        "max_delta_W": round(max(watts_diffs), 6),
        "ci95_delta_W": [round(ci_lo, 6), round(ci_hi, 6)],
        "median_delta_Wh_pct": round(statistics.median(wh_pct_diffs), 4),
        "pairs": pair_summaries,
    }


def main() -> int:
    parser = argparse.ArgumentParser(description="Conjunction paired energy benchmark summary")
    sub = parser.add_subparsers(dest="cmd", required=True)
    p_sum = sub.add_parser("summarize", help="Validate raw JSONL runs and emit paired summary")
    p_sum.add_argument("input", type=pathlib.Path)
    p_sum.add_argument("--baseline", required=True)
    p_sum.add_argument("--candidate", required=True)

    args = parser.parse_args()
    if args.cmd == "summarize":
        runs = [
            json.loads(line)
            for line in args.input.read_text(encoding="utf-8").splitlines()
            if line.strip()
        ]
        print(json.dumps(summarize_pairs(runs, args.baseline, args.candidate), indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main())
