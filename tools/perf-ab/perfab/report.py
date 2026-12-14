# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

"""JSON and markdown reports from an analysis plus a gate result."""

from __future__ import annotations

import json

from .stats import METRICS

MAX_LISTED = 50


def _fmt(v, unit: str) -> str:
    if v is None:
        return "n/a"
    return f"{v:+.2f}%" if unit == "pct" else f"{v:+.4g}"


def _ci(ci, unit: str) -> str:
    if not ci:
        return "n/a"
    return f"[{_fmt(ci[0], unit)}, {_fmt(ci[1], unit)}]"


def _unit(metric: str) -> str:
    return "abs" if metric == "cls" else "pct"


def build_json(meta: dict, analysis: dict, gate_result: dict | None) -> dict:
    return {"meta": meta, "gate": gate_result, "analysis": analysis}


def write_json(path: str, report: dict) -> None:
    with open(path, "w", encoding="utf-8") as fh:
        json.dump(report, fh, indent=2, sort_keys=True)
        fh.write("\n")


def render_markdown(meta: dict, analysis: dict, gate_result: dict | None) -> str:
    out: list[str] = []
    option = meta.get("option") or "option"
    out.append(f"# A/B: {option} ON vs OFF")
    out.append("")
    if gate_result:
        out.append(
            f"**Gate `{gate_result.get('gate', '')}`: {gate_result['verdict']}**"
        )
        out.append("")
        for c in gate_result["checks"]:
            mark = "PASS" if c["pass"] else "FAIL"
            hard = " (hard)" if c["hard"] else ""
            out.append(f"- {mark}{hard} `{c['rule']}`: {c['detail']}")
        out.append("")
        for r in gate_result.get("relaxations") or []:
            out.append(f"Relaxed option in use: {r}")
            out.append("")
    bs = analysis.get("bootstrap", {})
    out.append(
        f"Runs per arm per page: {meta.get('runs', 'n/a')}; cache: "
        f"{meta.get('cache', 'cold')}; bootstrap: {bs.get('iterations')} "
        f"iterations, seed {bs.get('seed')}, {int(bs.get('level', 0.95) * 100)}% CI. "
        "Differences are ON minus OFF; negative is better. LCP/FCP in percent "
        "of the OFF median, CLS absolute."
    )
    out.append("")
    for profile, prof in sorted((analysis.get("profiles") or {}).items()):
        out.append(f"## Profile: {profile}")
        out.append("")
        out.append("| Metric | Pages | Pooled | 95% CI |")
        out.append("|---|---|---|---|")
        for m in METRICS:
            p = (prof.get("pooled") or {}).get(m) or {}
            u = _unit(m)
            pu = p.get(u) or {}
            out.append(
                f"| {m.upper()} | {p.get('pages', 0)} | {_fmt(pu.get('estimate'), u)} "
                f"| {_ci(pu.get('ci'), u)} |"
            )
        out.append("")
        out.append(
            "| Page | Pairs | LCP OFF ms | LCP diff | LCP CI | FCP diff | FCP CI | CLS diff | CLS CI |"
        )
        out.append("|---|---|---|---|---|---|---|---|---|")
        for page, entry in sorted((prof.get("pages") or {}).items()):
            cells = [
                page,
                str((entry.get("lcp") or entry.get("fcp") or {}).get("pairs", 0)),
            ]
            lcp = entry.get("lcp") or {}
            cells.append(f"{lcp['median_off']:.0f}" if "median_off" in lcp else "n/a")
            for m in METRICS:
                u = _unit(m)
                e = (entry.get(m) or {}).get(u) or {}
                cells.append(_fmt(e.get("estimate"), u))
                cells.append(_ci(e.get("ci"), u))
            out.append("| " + " | ".join(cells) + " |")
        if prof.get("excluded_pages"):
            out.append("")
            out.append(
                "Excluded (fewer than "
                f"{analysis.get('min_pairs')} valid pairs): "
                + ", ".join(
                    f"{pg} {v}" for pg, v in sorted(prof["excluded_pages"].items())
                )
            )
        out.append("")
        net = (analysis.get("network") or {}).get(profile) or {}
        out.append(
            "| Arm | Runs | Runs with a double fetch | Unused-preload warnings |"
        )
        out.append("|---|---|---|---|")
        for arm, a in sorted(net.items()):
            out.append(
                f"| {arm} | {a['runs']} | {a['runs_with_double_fetch']} "
                f"| {a['unused_preload_warnings']} |"
            )
        out.append("")
        q = (analysis.get("data_quality") or {}).get(profile) or {}
        errs = q.get("errors") or []
        suspect = q.get("throttle_suspect") or []
        if errs or suspect:
            out.append(
                f"Dropped or suspect runs: {len(errs)} errored, "
                f"{len(suspect)} throttle_suspect"
            )
            out.append("")
            for e in errs[:MAX_LISTED]:
                out.append(
                    f"- error: {e['page']} {e['arm']} run {e['run']}: {e['error']}"
                )
            for t in suspect[:MAX_LISTED]:
                out.append(f"- throttle_suspect: {t['page']} {t['arm']} run {t['run']}")
            if max(len(errs), len(suspect)) > MAX_LISTED:
                out.append(f"- (lists capped at {MAX_LISTED}; all in report.json)")
            out.append("")
    if meta.get("errors"):
        out.append(f"Runs with errors: {meta['errors']}")
        out.append("")
    return "\n".join(out)
