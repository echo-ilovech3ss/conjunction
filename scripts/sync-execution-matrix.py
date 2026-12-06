#!/usr/bin/env python3
"""Synchronize docs/EXECUTION-MATRIX.md from authoritative docs/EXECUTION-MATRIX.csv."""
from __future__ import annotations

import csv
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CSV_PATH = ROOT / "docs" / "EXECUTION-MATRIX.csv"
MD_PATH = ROOT / "docs" / "EXECUTION-MATRIX.md"

REQUIRED_COLUMNS = [
    "ID",
    "Domain",
    "Priority",
    "Task_Title",
    "Target_Files",
    "Exact_Implementation_Spec",
    "Hard_DO_NOT_Guardrails",
    "Build_Deploy_Command",
    "Verification_Test_Command",
    "Pass_Criterion",
    "Status",
    "Notes_Evidence",
]
VALID_STATUSES = {"TODO", "IN_PROGRESS", "VERIFIED_VM", "VERIFIED_CI", "BLOCKED"}


def esc(val: str) -> str:
    return val.replace("|", "\\|").replace("\n", " ").strip()


def main() -> int:
    with CSV_PATH.open("r", encoding="utf-8", newline="") as f:
        reader = csv.DictReader(f)
        if reader.fieldnames != REQUIRED_COLUMNS:
            raise SystemExit(
                f"CSV columns mismatch.\nExpected: {REQUIRED_COLUMNS}\nGot:      {reader.fieldnames}"
            )
        rows = list(reader)

    seen_ids: set[str] = set()
    for idx, row in enumerate(rows, start=2):
        rid = row["ID"].strip()
        if not rid or rid in seen_ids:
            raise SystemExit(f"Duplicate or empty ID on CSV line {idx}: {rid!r}")
        seen_ids.add(rid)
        if row["Status"] not in VALID_STATUSES:
            raise SystemExit(f"Invalid status on {rid}: {row['Status']!r}")

    status_counts = Counter(r["Status"] for r in rows)
    domain_order: list[str] = []
    by_domain: dict[str, list[dict[str, str]]] = {}
    for r in rows:
        d = r["Domain"]
        if d not in by_domain:
            domain_order.append(d)
            by_domain[d] = []
        by_domain[d].append(r)

    lines: list[str] = [
        "# Conjunction OS — Master Execution & Verification Matrix (2026)",
        "",
        "> **Authoritative spreadsheet:** [`docs/EXECUTION-MATRIX.csv`](EXECUTION-MATRIX.csv)  ",
        "> **Master design & guardrails:** [`docs/MASTER-SPEC-2026.md`](MASTER-SPEC-2026.md)  ",
        "> Regenerate this file after editing the CSV via: `python scripts/sync-execution-matrix.py`",
        "",
        "## Live Progress Summary",
        "",
        "| Status | Count |",
        "|---|---:|",
        f"| `VERIFIED_CI` | {status_counts['VERIFIED_CI']} |",
        f"| `VERIFIED_VM` | {status_counts['VERIFIED_VM']} |",
        f"| `IN_PROGRESS` | {status_counts['IN_PROGRESS']} |",
        f"| `TODO` | {status_counts['TODO']} |",
        f"| `BLOCKED` | {status_counts['BLOCKED']} |",
        f"| **Total Tasks** | **{len(rows)}** |",
        "",
        "| Domain | Total | Verified (VM+CI) | Remaining |",
        "|---|---:|---:|---:|",
    ]

    for d in domain_order:
        d_rows = by_domain[d]
        done = sum(1 for r in d_rows if r["Status"] in {"VERIFIED_VM", "VERIFIED_CI"})
        lines.append(f"| `{d}` | {len(d_rows)} | {done} | {len(d_rows) - done} |")

    lines.append("")
    lines.append("---")
    lines.append("")

    for d in domain_order:
        lines.append(f"## Domain: `{d}`")
        lines.append("")
        lines.append(
            "| ID | Priority | Status | Task | Target Files | Exact DO Spec | Hard DO NOT Guardrails | Build / Deploy | Verification Test | Pass Criterion | Evidence |"
        )
        lines.append("|---|---|---|---|---|---|---|---|---|---|---|")
        for r in by_domain[d]:
            lines.append(
                "| "
                + " | ".join(
                    [
                        f"**{esc(r['ID'])}**",
                        f"`{esc(r['Priority'])}`",
                        f"`{esc(r['Status'])}`",
                        esc(r["Task_Title"]),
                        f"`{esc(r['Target_Files'])}`",
                        esc(r["Exact_Implementation_Spec"]),
                        esc(r["Hard_DO_NOT_Guardrails"]),
                        f"`{esc(r['Build_Deploy_Command'])}`",
                        f"`{esc(r['Verification_Test_Command'])}`",
                        esc(r["Pass_Criterion"]),
                        esc(r["Notes_Evidence"]),
                    ]
                )
                + " |"
            )
        lines.append("")

    MD_PATH.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    print(f"Synced {len(rows)} rows across {len(domain_order)} domains -> {MD_PATH}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
