# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

"""Unit tests for arms parsing and URL mapping (no browser, no network)."""

import pytest
from perfab import arms

CHECK = 'rel="preload"[^>]*as="font"'


def _reload(on_extra, off_extra):
    return {
        "mode": "reload",
        "base_url": "http://127.0.0.1:8080",
        "api": "http://127.0.0.1:9881",
        "arms": {
            "on": {"config": {"k": True}, **on_extra},
            "off": {"config": {"k": False}, **off_extra},
        },
    }


def test_reload_mode_requires_an_html_check_per_arm():
    with pytest.raises(arms.ArmsError, match="arm off needs"):
        arms.parse_arms(_reload({"html_regex": CHECK}, {}), env={})
    with pytest.raises(arms.ArmsError, match="arm on needs"):
        arms.parse_arms(_reload({}, {"html_no_regex": CHECK}), env={})
    spec = arms.parse_arms(
        _reload({"html_regex": CHECK}, {"html_no_regex": CHECK}), env={}
    )
    assert spec.mode == "reload"


def test_reload_mode_needs_one_front_end_and_config():
    data = _reload({"html_regex": CHECK}, {"html_no_regex": CHECK})
    data["arms"]["off"]["base_url"] = "http://127.0.0.1:8090"
    with pytest.raises(arms.ArmsError, match="same front end"):
        arms.parse_arms(data, env={})
    data = _reload({"html_regex": CHECK}, {"html_no_regex": CHECK})
    del data["arms"]["on"]["config"]
    with pytest.raises(arms.ArmsError, match="config"):
        arms.parse_arms(data, env={})


def test_instances_mode_html_check_optional_and_token_from_env():
    spec = arms.parse_arms(
        {
            "mode": "instances",
            "arms": {
                "on": {"base_url": "http://127.0.0.1:8080"},
                "off": {"base_url": "http://127.0.0.1:8090"},
            },
        },
        env={"PAGESPEED_API_TOKEN": "t"},
    )
    assert spec.token == "t"
    assert spec.arms["off"].map_url("/p?x=1") == "http://127.0.0.1:8090/p?x=1"
    assert (
        spec.arms["on"].map_url("https://www.example.test/a/b")
        == "http://127.0.0.1:8080/a/b"
    )


def test_arm_names_and_unknown_keys_rejected():
    with pytest.raises(arms.ArmsError):
        arms.parse_arms({"arms": {"a": {}, "b": {}}}, env={})
    with pytest.raises(arms.ArmsError, match="unknown keys"):
        arms.parse_arms({"arms": {"on": {"bogus": 1}, "off": {}}}, env={})


def test_check_html():
    arm = arms.Arm(name="on", html_regex="yes", html_no_regex="no")
    assert arm.check_html("yes") is None
    assert "not found" in arm.check_html("")
    assert "found" in arm.check_html("yes no")


def test_load_corpus(tmp_path):
    p = tmp_path / "c.txt"
    p.write_text("# c\n\n/a  note\n/a\nhttps://x.test/b\n")
    assert arms.load_corpus(str(p)) == ["/a", "https://x.test/b"]
    p.write_text("# nothing\n")
    with pytest.raises(arms.ArmsError):
        arms.load_corpus(str(p))
