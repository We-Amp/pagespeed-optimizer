# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

"""Gate evaluator: reads a gate spec and an analysis (stats.analyze output)
and returns PASS/FAIL with one reason per failed check.

A gate spec is JSON:

    {
      "name": "font preload default",
      "profiles": ["mobile", "desktop"],      # optional; default: every
                                              # profile in the analysis.
                                              # A listed profile with no
                                              # data fails the gate.
      "rules": [ {"type": ..., ...}, ... ]
    }

Rule types (every rule is checked for each profile; ``id`` is optional and
only names the rule in the report; ``hard: true`` marks it as a hard gate in
the report, all failing rules fail the gate either way):

  no_double_fetch
      No URL fetched from the network more than once in a run.
      ``count``: "network" (default; requests answered from the browser
      cache do not count) or "requests" (every request counts);
      ``arms`` (default ["on"]); ``ignore_url_regex`` (optional);
      ``new_only`` (default false): only count URLs that are double-fetched
      in an ON run of a page and in no OFF run of that page.
  max_unused_preload_warnings
      At most ``max`` (default 0) "preloaded but not used" console warnings
      over all runs of ``arms`` (default ["on"]).
  pooled_ci_upper_max
      Pooled ``metric`` CI upper bound <= ``max`` (in ``unit``).
  pooled_estimate_max
      Pooled ``metric`` point estimate <= ``max`` (in ``unit``).
  page_ci_lower_max
      No page whose ``metric`` CI lower bound is above ``max`` (that is, a
      regression CI entirely above ``max``).
  any_improvement
      At least one of ``metrics`` has a pooled CI entirely below 0.
      ``scope``: "per_profile" (default; every profile needs one) or
      "any_profile" (one improvement in any profile suffices). The relaxed
      scope is recorded in the result (``relaxations``) and the report.
  min_pairs_per_page
      Every page measured in the profile has at least ``min`` valid ON/OFF
      pairs (the smallest count over LCP, FCP and CLS). A gate that wants a
      fixed number of runs uses this: fewer runs than ``min`` FAIL.
  data_complete
      No page was left out of the statistics (under the analysis'
      ``min_pairs``), and at most ``max_errors`` (default 0) runs in the
      profile errored. Runs flagged ``throttle_suspect`` count as errors
      unless ``count_throttle_suspect`` is false.

``unit`` is "pct" or "abs"; the default is "pct" for lcp/fcp and "abs" for
cls (a CLS baseline of 0 makes a relative change undefined). Lower is
better for every metric, so negative values are improvements.

A rule whose data is missing (no pages, no CI) FAILS: the gate never passes
on absent evidence.
"""

from __future__ import annotations

import json
import re

DEFAULT_UNIT = {"lcp": "pct", "fcp": "pct", "cls": "abs"}
RULE_TYPES = (
    "no_double_fetch",
    "max_unused_preload_warnings",
    "pooled_ci_upper_max",
    "pooled_estimate_max",
    "page_ci_lower_max",
    "any_improvement",
    "min_pairs_per_page",
    "data_complete",
)


class GateSpecError(ValueError):
    pass


def load_spec(path: str) -> dict:
    with open(path, encoding="utf-8") as fh:
        spec = json.load(fh)
    validate_spec(spec)
    return spec


def validate_spec(spec: dict) -> None:
    if not isinstance(spec, dict) or not isinstance(spec.get("rules"), list):
        raise GateSpecError("gate spec needs a 'rules' list")
    for i, rule in enumerate(spec["rules"]):
        t = rule.get("type")
        if t not in RULE_TYPES:
            raise GateSpecError(f"rule {i}: unknown type {t!r}")
        if t in ("pooled_ci_upper_max", "pooled_estimate_max", "page_ci_lower_max"):
            if rule.get("metric") not in DEFAULT_UNIT:
                raise GateSpecError(f"rule {i}: 'metric' must be one of lcp, fcp, cls")
            if not isinstance(rule.get("max"), (int, float)):
                raise GateSpecError(f"rule {i}: numeric 'max' required")
        if t == "any_improvement":
            ms = rule.get("metrics")
            if not ms or any(m not in DEFAULT_UNIT for m in ms):
                raise GateSpecError(f"rule {i}: 'metrics' must list lcp/fcp/cls")
            if rule.get("scope", "per_profile") not in ("per_profile", "any_profile"):
                raise GateSpecError(f"rule {i}: bad scope")
        if t == "no_double_fetch" and rule.get("count", "network") not in (
            "network",
            "requests",
        ):
            raise GateSpecError(f"rule {i}: count must be 'network' or 'requests'")
        if t == "min_pairs_per_page" and not (
            isinstance(rule.get("min"), int) and rule["min"] >= 1
        ):
            raise GateSpecError(f"rule {i}: integer 'min' >= 1 required")
        if t == "data_complete" and not (
            isinstance(rule.get("max_errors", 0), int)
            and rule.get("max_errors", 0) >= 0
        ):
            raise GateSpecError(f"rule {i}: 'max_errors' must be an integer >= 0")
        unit = rule.get("unit")
        if unit is not None and unit not in ("pct", "abs"):
            raise GateSpecError(f"rule {i}: unit must be 'pct' or 'abs'")


def _rule_name(i: int, rule: dict) -> str:
    return rule.get("id") or f"{rule['type']}#{i}"


def _unit(rule: dict, metric: str) -> str:
    return rule.get("unit") or DEFAULT_UNIT[metric]


def _fmt(v: float | None, unit: str) -> str:
    if v is None:
        return "n/a"
    return f"{v:+.2f}%" if unit == "pct" else f"{v:+.4g}"


def _fmt_ci(ci, unit: str) -> str:
    if not ci:
        return "[n/a]"
    return f"[{_fmt(ci[0], unit)}, {_fmt(ci[1], unit)}]"


def _check_double_fetch(rule, profile, net) -> tuple[bool, str]:
    arms = rule.get("arms", ["on"])
    ignore = (
        re.compile(rule["ignore_url_regex"]) if rule.get("ignore_url_regex") else None
    )
    new_only = bool(rule.get("new_only", False))
    key = "double_requested" if rule.get("count") == "requests" else "double_fetched"
    what = "requested" if key == "double_requested" else "fetched"
    off_pages = (net.get("off") or {}).get("pages", {})
    hits = []
    for arm in arms:
        for page, pd in sorted(((net.get(arm) or {}).get("pages") or {}).items()):
            off_urls = set((off_pages.get(page) or {}).get(key, {}))
            for url, count in sorted(pd.get(key, {}).items()):
                if ignore and ignore.search(url):
                    continue
                if new_only and arm != "off" and url in off_urls:
                    continue
                hits.append(f"{arm}: {page}: {url} {what} {count}x")
    if hits:
        shown = "; ".join(hits[:5]) + (
            f" (+{len(hits) - 5} more)" if len(hits) > 5 else ""
        )
        return (
            False,
            f"[{profile}] double fetch ({rule.get('count', 'network')}): {shown}",
        )
    return (
        True,
        f"[{profile}] no double fetch ({rule.get('count', 'network')}) in arms {','.join(arms)}",
    )


def _check_unused_preload(rule, profile, net) -> tuple[bool, str]:
    arms = rule.get("arms", ["on"])
    limit = rule.get("max", 0)
    total = sum((net.get(a) or {}).get("unused_preload_warnings", 0) for a in arms)
    if total > limit:
        examples = []
        for a in arms:
            for page, pd in sorted(((net.get(a) or {}).get("pages") or {}).items()):
                for w in pd.get("unused_preload_warnings", []):
                    examples.append(f"{a}: {page}: {w}")
        return False, (
            f"[{profile}] {total} unused-preload warning(s) (max {limit}): "
            + "; ".join(examples[:3])
        )
    return True, f"[{profile}] {total} unused-preload warning(s) (max {limit})"


def _pooled(prof: dict, metric: str, unit: str) -> dict:
    return ((prof.get("pooled") or {}).get(metric) or {}).get(unit) or {}


def _check_pooled_ci_upper(rule, profile, prof) -> tuple[bool, str]:
    m, unit, limit = rule["metric"], _unit(rule, rule["metric"]), rule["max"]
    p = _pooled(prof, m, unit)
    ci = p.get("ci")
    if not ci:
        return False, f"[{profile}] pooled {m.upper()}: no CI (no usable pages)"
    ok = ci[1] <= limit
    return ok, (
        f"[{profile}] pooled {m.upper()} {_fmt(p.get('estimate'), unit)} "
        f"CI {_fmt_ci(ci, unit)}; upper bound {'<=' if ok else '>'} {_fmt(limit, unit)}"
    )


def _check_pooled_estimate(rule, profile, prof) -> tuple[bool, str]:
    m, unit, limit = rule["metric"], _unit(rule, rule["metric"]), rule["max"]
    est = _pooled(prof, m, unit).get("estimate")
    if est is None:
        return False, f"[{profile}] pooled {m.upper()}: no estimate"
    ok = est <= limit
    return ok, (
        f"[{profile}] pooled {m.upper()} {_fmt(est, unit)} "
        f"{'<=' if ok else '>'} {_fmt(limit, unit)}"
    )


def _check_page_ci_lower(rule, profile, prof) -> tuple[bool, str]:
    m, unit, limit = rule["metric"], _unit(rule, rule["metric"]), rule["max"]
    pages = prof.get("pages") or {}
    checked = 0
    bad = []
    for page, entry in sorted(pages.items()):
        e = (entry.get(m) or {}).get(unit) or {}
        ci = e.get("ci")
        if not ci:
            continue
        checked += 1
        if ci[0] > limit:
            bad.append(f"{page} {_fmt(e.get('estimate'), unit)} CI {_fmt_ci(ci, unit)}")
    if checked == 0:
        return False, f"[{profile}] per-page {m.upper()}: no page has a CI"
    if bad:
        return False, (
            f"[{profile}] {len(bad)} page(s) with a {m.upper()} regression CI "
            f"entirely above {_fmt(limit, unit)}: " + "; ".join(bad[:5])
        )
    return True, (
        f"[{profile}] no page (of {checked}) with a {m.upper()} regression CI "
        f"entirely above {_fmt(limit, unit)}"
    )


def _improvements(rule, prof) -> list[str]:
    found = []
    for m in rule["metrics"]:
        unit = _unit(rule, m)
        p = _pooled(prof, m, unit)
        ci = p.get("ci")
        if ci and ci[1] < 0:
            found.append(
                f"{m.upper()} {_fmt(p.get('estimate'), unit)} CI {_fmt_ci(ci, unit)}"
            )
    return found


def _check_min_pairs(rule, profile, prof) -> tuple[bool, str]:
    need = rule["min"]
    counts = prof.get("pair_counts") or {}
    if not counts:
        return False, f"[{profile}] no pages measured"
    short = [f"{pg} ({n})" for pg, n in sorted(counts.items()) if n < need]
    if short:
        return False, (
            f"[{profile}] {len(short)} page(s) with fewer than {need} valid pairs: "
            + "; ".join(short[:10])
            + (f" (+{len(short) - 10} more)" if len(short) > 10 else "")
        )
    return True, f"[{profile}] all {len(counts)} page(s) have >= {need} valid pairs"


def _check_data_complete(rule, profile, prof, quality) -> tuple[bool, str]:
    limit = rule.get("max_errors", 0)
    errors = list(quality.get("errors") or [])
    if rule.get("count_throttle_suspect", True):
        errors += [
            {**t, "error": "throttle_suspect"}
            for t in quality.get("throttle_suspect") or []
        ]
    excluded = prof.get("excluded_pages") or {}
    problems = []
    if excluded:
        problems.append(
            f"{len(excluded)} page(s) excluded from the statistics: "
            + "; ".join(f"{pg} {v}" for pg, v in sorted(excluded.items())[:10])
        )
    if len(errors) > limit:
        shown = "; ".join(
            f"{e['page']} {e['arm']} run {e['run']}: {e['error']}" for e in errors[:5]
        )
        problems.append(f"{len(errors)} errored run(s) (max {limit}): {shown}")
    if problems:
        return False, f"[{profile}] " + " / ".join(problems)
    return True, (
        f"[{profile}] no page excluded; {len(errors)} errored run(s) (max {limit})"
    )


def evaluate(spec: dict, analysis: dict) -> dict:
    """Evaluate ``spec`` against ``analysis``. Returns
    {"verdict": "PASS"|"FAIL", "reasons": [...], "relaxations": [...],
    "checks": [...]}, where ``reasons`` lists the failed checks,
    ``relaxations`` the relaxed options in use and ``checks`` every check."""
    validate_spec(spec)
    profiles_data = analysis.get("profiles") or {}
    network = analysis.get("network") or {}
    quality_data = analysis.get("data_quality") or {}
    profiles = spec.get("profiles") or sorted(set(profiles_data) | set(network))
    checks: list[dict] = []
    relaxations: list[str] = []

    def add(rule_name, rule, ok, detail):
        checks.append(
            {
                "rule": rule_name,
                "hard": bool(rule.get("hard", False)),
                "pass": ok,
                "detail": detail,
            }
        )

    if not profiles:
        checks.append(
            {"rule": "data", "hard": True, "pass": False, "detail": "no measurements"}
        )

    for i, rule in enumerate(spec["rules"]):
        name = _rule_name(i, rule)
        t = rule["type"]
        if t == "any_improvement" and rule.get("scope") == "any_profile":
            relaxations.append(
                f"{name}: scope any_profile (one profile with an improvement suffices)"
            )
            found = []
            for profile in profiles:
                found += [
                    f"[{profile}] {f}"
                    for f in _improvements(rule, profiles_data.get(profile) or {})
                ]
            ok = bool(found)
            add(
                name,
                rule,
                ok,
                "improvement: " + "; ".join(found)
                if ok
                else "no metric shows an improvement whose CI excludes 0 in any profile",
            )
            continue
        for profile in profiles:
            prof = profiles_data.get(profile)
            net = network.get(profile)
            if t in ("no_double_fetch", "max_unused_preload_warnings"):
                if not net:
                    add(name, rule, False, f"[{profile}] no runs recorded")
                    continue
                fn = (
                    _check_double_fetch
                    if t == "no_double_fetch"
                    else _check_unused_preload
                )
                add(name, rule, *fn(rule, profile, net))
                continue
            if not prof:
                add(name, rule, False, f"[{profile}] no paired metrics")
                continue
            if t == "min_pairs_per_page":
                add(name, rule, *_check_min_pairs(rule, profile, prof))
            elif t == "data_complete":
                add(
                    name,
                    rule,
                    *_check_data_complete(
                        rule, profile, prof, quality_data.get(profile) or {}
                    ),
                )
            elif t == "pooled_ci_upper_max":
                add(name, rule, *_check_pooled_ci_upper(rule, profile, prof))
            elif t == "pooled_estimate_max":
                add(name, rule, *_check_pooled_estimate(rule, profile, prof))
            elif t == "page_ci_lower_max":
                add(name, rule, *_check_page_ci_lower(rule, profile, prof))
            elif t == "any_improvement":
                found = _improvements(rule, prof)
                ok = bool(found)
                add(
                    name,
                    rule,
                    ok,
                    f"[{profile}] improvement: " + "; ".join(found)
                    if ok
                    else f"[{profile}] no metric shows an improvement whose CI excludes 0",
                )

    reasons = [c["detail"] for c in checks if not c["pass"]]
    return {
        "gate": spec.get("name", ""),
        "verdict": "FAIL" if reasons else "PASS",
        "reasons": reasons,
        "relaxations": relaxations,
        "checks": checks,
    }
