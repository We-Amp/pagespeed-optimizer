# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

"""Unit tests for the gate evaluator, on hand-built analyses."""

import copy
import os

import pytest
from perfab import gate

SPEC_PATH = os.path.join(
    os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
    "gates",
    "font-preload.json",
)


def _metric(est, ci):
    return {"estimate": est, "ci": list(ci) if ci else None}


def _page(lcp_pct, lcp_ci):
    return {
        "lcp": {
            "pairs": 15,
            "median_on": 1000,
            "median_off": 1000,
            "pct": _metric(lcp_pct, lcp_ci),
            "abs": _metric(0, (-1, 1)),
        },
        "fcp": {
            "pairs": 15,
            "median_on": 500,
            "median_off": 500,
            "pct": _metric(-1, (-2, 0.5)),
            "abs": _metric(0, (-1, 1)),
        },
        "cls": {
            "pairs": 15,
            "median_on": 0,
            "median_off": 0,
            "pct": _metric(None, None),
            "abs": _metric(0, (0, 0)),
        },
    }


def _profile():
    return {
        "pages": {"/a": _page(-3, (-6, -1)), "/b": _page(-1, (-4, 2))},
        "pair_counts": {"/a": 15, "/b": 15},
        "pooled": {
            "lcp": {
                "pages": 2,
                "pct": _metric(-2, (-4, -0.5)),
                "abs": _metric(-20, (-40, -5)),
            },
            "fcp": {
                "pages": 2,
                "pct": _metric(-0.5, (-2, 0.8)),
                "abs": _metric(-3, (-9, 4)),
            },
            "cls": {"pages": 2, "pct": _metric(None, None), "abs": _metric(0, (0, 0))},
        },
        "excluded_pages": {},
    }


def _net(dbl=None, warns=0, off_dbl=None, req=None):
    def arm(d, w, r=None):
        return {
            "runs": 30,
            "runs_with_double_fetch": 1 if d else 0,
            "unused_preload_warnings": w,
            "pages": {
                "/a": {
                    "runs": 15,
                    "runs_with_double_fetch": 1 if d else 0,
                    "double_fetched": d or {},
                    "double_requested": {**(d or {}), **(r or {})},
                    "unused_preload_warnings": [
                        "x was preloaded using link preload but not used"
                    ]
                    * min(w, 1),
                }
            },
        }

    return {"on": arm(dbl, warns, req), "off": arm(off_dbl, 0)}


def _analysis():
    return {
        "profiles": {"mobile": _profile(), "desktop": _profile()},
        "network": {"mobile": _net(), "desktop": _net()},
        "data_quality": {
            p: {"pages_seen": ["/a", "/b"], "errors": [], "throttle_suspect": []}
            for p in ("mobile", "desktop")
        },
    }


@pytest.fixture
def spec():
    return gate.load_spec(SPEC_PATH)


def test_font_preload_spec_passes_clean_improvement(spec):
    r = gate.evaluate(spec, _analysis())
    assert r["verdict"] == "PASS", r["reasons"]
    assert r["reasons"] == []
    # 6 rules x 2 profiles
    # 8 rules x 2 profiles
    assert len(r["checks"]) == 16
    assert r["relaxations"] == []
    assert all(
        c["hard"]
        for c in r["checks"]
        if c["rule"] in ("no-double-fetch", "no-unused-preload")
    )


def test_double_fetch_fails(spec):
    a = _analysis()
    a["network"]["mobile"] = _net(dbl={"https://x.test/f.woff2": 2})
    r = gate.evaluate(spec, a)
    assert r["verdict"] == "FAIL"
    assert any("double fetch" in x and "f.woff2" in x for x in r["reasons"])


def test_unused_preload_warning_fails(spec):
    a = _analysis()
    a["network"]["desktop"] = _net(warns=1)
    r = gate.evaluate(spec, a)
    assert r["verdict"] == "FAIL"
    assert any("unused-preload" in x for x in r["reasons"])


def test_lcp_ci_upper_above_one_percent_fails(spec):
    a = _analysis()
    a["profiles"]["mobile"]["pooled"]["lcp"]["pct"] = _metric(-0.2, (-1.5, 1.2))
    r = gate.evaluate(spec, a)
    assert r["verdict"] == "FAIL"
    assert any("pooled LCP" in x and "[mobile]" in x for x in r["reasons"])


def test_ci_upper_exactly_at_limit_passes(spec):
    a = _analysis()
    a["profiles"]["mobile"]["pooled"]["fcp"]["pct"] = _metric(0, (-1, 1.0))
    assert gate.evaluate(spec, a)["verdict"] == "PASS"


def test_no_improvement_fails(spec):
    a = _analysis()
    for p in a["profiles"].values():
        p["pooled"]["lcp"]["pct"] = _metric(0, (-0.5, 0.5))
        p["pooled"]["fcp"]["pct"] = _metric(0, (-0.5, 0.5))
    r = gate.evaluate(spec, a)
    assert r["verdict"] == "FAIL"
    assert any("no metric shows an improvement" in x for x in r["reasons"])


def test_cls_improvement_counts(spec):
    a = _analysis()
    for p in a["profiles"].values():
        p["pooled"]["lcp"]["pct"] = _metric(0, (-0.5, 0.5))
        p["pooled"]["fcp"]["pct"] = _metric(0, (-0.5, 0.5))
        p["pooled"]["cls"]["abs"] = _metric(-0.02, (-0.04, -0.01))
    assert gate.evaluate(spec, a)["verdict"] == "PASS"


def test_single_page_lcp_regression_fails(spec):
    a = _analysis()
    a["profiles"]["desktop"]["pages"]["/b"] = _page(9, (5.5, 12))
    r = gate.evaluate(spec, a)
    assert r["verdict"] == "FAIL"
    assert any("/b" in x and "entirely above" in x for x in r["reasons"])


def test_page_regression_ci_touching_limit_passes(spec):
    a = _analysis()
    a["profiles"]["desktop"]["pages"]["/b"] = _page(7, (4.9, 9))
    assert gate.evaluate(spec, a)["verdict"] == "PASS"


def test_missing_profile_fails(spec):
    a = _analysis()
    del a["profiles"]["desktop"]
    del a["network"]["desktop"]
    r = gate.evaluate(spec, a)
    assert r["verdict"] == "FAIL"
    assert any("[desktop]" in x for x in r["reasons"])


def test_missing_ci_fails(spec):
    a = _analysis()
    a["profiles"]["mobile"]["pooled"]["lcp"]["pct"] = _metric(None, None)
    r = gate.evaluate(spec, a)
    assert r["verdict"] == "FAIL"
    assert any("no CI" in x for x in r["reasons"])


def test_empty_analysis_fails():
    r = gate.evaluate({"rules": []}, {"profiles": {}, "network": {}})
    assert r["verdict"] == "FAIL"


def test_double_fetch_options():
    a = _analysis()
    a["network"]["mobile"] = _net(
        dbl={"/beacon": 2, "/f.woff2": 2}, off_dbl={"/f.woff2": 2}
    )
    base = {"rules": [{"type": "no_double_fetch"}]}
    assert gate.evaluate(base, a)["verdict"] == "FAIL"
    # new_only: /f.woff2 is double-fetched in OFF as well; /beacon is not.
    new_only = {"rules": [{"type": "no_double_fetch", "new_only": True}]}
    r = gate.evaluate(new_only, a)
    assert (
        r["verdict"] == "FAIL"
        and "/beacon" in r["reasons"][0]
        and "f.woff2" not in r["reasons"][0]
    )
    both = {
        "rules": [
            {
                "type": "no_double_fetch",
                "new_only": True,
                "ignore_url_regex": "/beacon$",
            }
        ]
    }
    assert gate.evaluate(both, a)["verdict"] == "PASS"


def test_double_fetch_count_requests():
    # Requested twice, second answered from the browser cache: not a network
    # double fetch, but a double request.
    a = _analysis()
    a["network"]["mobile"] = _net(req={"/f.woff2": 2})
    assert (
        gate.evaluate({"rules": [{"type": "no_double_fetch"}]}, a)["verdict"] == "PASS"
    )
    r = gate.evaluate({"rules": [{"type": "no_double_fetch", "count": "requests"}]}, a)
    assert r["verdict"] == "FAIL" and "requested 2x" in r["reasons"][0]


def test_any_profile_scope():
    a = _analysis()
    a["profiles"]["desktop"]["pooled"]["lcp"]["pct"] = _metric(0, (-1, 1))
    rule = {"type": "any_improvement", "metrics": ["lcp"]}
    assert gate.evaluate({"rules": [rule]}, a)["verdict"] == "FAIL"
    rule["scope"] = "any_profile"
    r = gate.evaluate({"rules": [rule]}, a)
    assert r["verdict"] == "PASS"
    # The relaxed scope is recorded, so a report shows it was used.
    assert len(r["relaxations"]) == 1 and "any_profile" in r["relaxations"][0]
    assert "[mobile]" in r["checks"][0]["detail"]


def test_pooled_estimate_max_abs_unit():
    a = _analysis()
    rule = {"type": "pooled_estimate_max", "metric": "lcp", "unit": "abs", "max": -30}
    r = gate.evaluate({"rules": [rule]}, a)
    assert r["verdict"] == "FAIL"  # estimate -20 ms is not <= -30 ms


@pytest.mark.parametrize(
    "bad",
    [
        {},
        {"rules": [{"type": "nope"}]},
        {"rules": [{"type": "pooled_ci_upper_max", "metric": "tti", "max": 1}]},
        {"rules": [{"type": "pooled_ci_upper_max", "metric": "lcp"}]},
        {"rules": [{"type": "any_improvement", "metrics": []}]},
        {"rules": [{"type": "any_improvement", "metrics": ["lcp"], "scope": "x"}]},
        {
            "rules": [
                {"type": "page_ci_lower_max", "metric": "lcp", "max": 5, "unit": "ms"}
            ]
        },
        {"rules": [{"type": "no_double_fetch", "count": "bytes"}]},
        {"rules": [{"type": "min_pairs_per_page"}]},
        {"rules": [{"type": "min_pairs_per_page", "min": 0}]},
        {"rules": [{"type": "data_complete", "max_errors": -1}]},
    ],
)
def test_invalid_specs_rejected(bad):
    with pytest.raises(gate.GateSpecError):
        gate.evaluate(copy.deepcopy(bad), _analysis())


def test_too_few_pairs_fails(spec):
    a = _analysis()
    a["profiles"]["mobile"]["pair_counts"]["/b"] = 14
    r = gate.evaluate(spec, a)
    assert r["verdict"] == "FAIL"
    assert any(
        "fewer than 15 valid pairs" in x and "/b (14)" in x for x in r["reasons"]
    )


def test_page_without_pairs_fails(spec):
    a = _analysis()
    a["profiles"]["desktop"]["pair_counts"]["/c"] = 0
    a["profiles"]["desktop"]["excluded_pages"]["/c"] = {"lcp": 0, "fcp": 0, "cls": 0}
    r = gate.evaluate(spec, a)
    failed = {c["rule"] for c in r["checks"] if not c["pass"]}
    assert failed == {"min-runs", "no-dropped-data"}


def test_excluded_page_fails_data_complete():
    a = _analysis()
    a["profiles"]["mobile"]["excluded_pages"] = {"/a": {"lcp": 2}}
    r = gate.evaluate({"rules": [{"type": "data_complete"}]}, a)
    assert r["verdict"] == "FAIL" and "excluded" in r["reasons"][0]


def test_errors_over_threshold_fail():
    a = _analysis()
    a["data_quality"]["mobile"]["errors"] = [
        {"page": "/a", "arm": "on", "run": 3, "error": "TimeoutError: x"}
    ]
    r = gate.evaluate({"rules": [{"type": "data_complete"}]}, a)
    assert r["verdict"] == "FAIL" and "TimeoutError" in r["reasons"][0]
    r = gate.evaluate({"rules": [{"type": "data_complete", "max_errors": 1}]}, a)
    assert r["verdict"] == "PASS"


def test_throttle_suspect_counts_as_error_by_default():
    a = _analysis()
    a["data_quality"]["desktop"]["throttle_suspect"] = [
        {"page": "/b", "arm": "off", "run": 0}
    ]
    r = gate.evaluate({"rules": [{"type": "data_complete"}]}, a)
    assert r["verdict"] == "FAIL" and "throttle_suspect" in r["reasons"][0]
    lax = {"rules": [{"type": "data_complete", "count_throttle_suspect": False}]}
    assert gate.evaluate(lax, a)["verdict"] == "PASS"


def test_three_runs_never_pass_the_font_preload_gate(spec):
    # A large, clean improvement measured with --runs 3 must still FAIL:
    # the gate asks for 15 pairs per page.
    import random

    from perfab import stats

    rng = random.Random(4)
    recs = []
    for profile in ("mobile", "desktop"):
        for run in range(3):
            for page in ("/a", "/b", "/c"):
                off = 1000 * (1 + rng.gauss(0, 0.01))
                for arm, f in (("on", 0.7), ("off", 1.0)):
                    recs.append(
                        {
                            "profile": profile,
                            "page": page,
                            "arm": arm,
                            "run": run,
                            "metrics": {"lcp": off * f, "fcp": off * f / 2, "cls": 0.0},
                            "network": {"double_fetched": {}},
                            "unused_preload_warnings": [],
                        }
                    )
    r = gate.evaluate(spec, stats.analyze(recs, iterations=300))
    assert r["verdict"] == "FAIL"
    failed = {c["rule"] for c in r["checks"] if not c["pass"]}
    assert failed == {"min-runs"}
