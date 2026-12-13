# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

"""Arm definitions: how each arm (ON / OFF) is reached and configured.

The arms file is JSON (see examples/arms.instances.json and
examples/arms.reload.json):

    {
      "option": "enable_font_preload",
      "mode": "instances",            # or "reload"
      "api_token_env": "PAGESPEED_API_TOKEN",
      "warm": {"requests": 2, "delay_ms": 500, "max_attempts": 10},
      "arms": {
        "on":  {"base_url": "http://127.0.0.1:8080",
                "api": "http://127.0.0.1:9881",
                "config": {"enable_font_preload": true},
                "html_regex": "rel=.?preload[^>]+as=.?font"},
        "off": {"base_url": "http://127.0.0.1:8090",
                "api": "http://127.0.0.1:9891",
                "config": {"enable_font_preload": false},
                "html_no_regex": "rel=.?preload[^>]+as=.?font"}
      }
    }

Modes:
  instances  Two worker instances of the same build, one per arm, each behind
             its own front end. ``config`` is PATCHed into each arm's worker
             once at start (skip it when the instances were started with the
             setting already).
  reload     One worker. Before every measurement whose arm differs from the
             one currently active, the arm's ``config`` is PATCHed in
             (``PATCH /v1/config``, hot reload, no restart) and the page is
             purged (``POST /v1/cache/purge``) so the next response is built
             under the new setting.

Top-level ``base_url``, ``api``, ``host_resolver_rules`` and
``ignore_https_errors`` are defaults that an arm may override.

How the browser reaches an arm, per arm:
  base_url             Replace scheme://host:port of every corpus URL. The
                       browser then sends that host in the Host header.
  host_resolver_rules  Chrome --host-resolver-rules (e.g.
                       "MAP www.example.test 127.0.0.1:8443"): the corpus URL
                       and Host header stay as they are, only the connection
                       goes to the arm. Use with ignore_https_errors for a
                       test certificate.

``html_regex`` / ``html_no_regex`` check the raw HTML the arm serves (fetched
by the browser before the measured runs); warm-up repeats until the check
passes or ``warm.max_attempts`` is spent, so a run never measures an arm that
does not serve what it claims.
"""

from __future__ import annotations

import json
import os
import re
import urllib.error
import urllib.request
from dataclasses import dataclass, field
from urllib.parse import urlsplit, urlunsplit

ARM_NAMES = ("on", "off")
_INHERITED = ("base_url", "api", "host_resolver_rules", "ignore_https_errors")


class ArmsError(ValueError):
    pass


@dataclass
class Arm:
    name: str
    base_url: str | None = None
    api: str | None = None
    host_resolver_rules: str | None = None
    ignore_https_errors: bool = False
    config: dict = field(default_factory=dict)
    html_regex: str | None = None
    html_no_regex: str | None = None

    def map_url(self, url: str) -> str:
        """Corpus URL -> the URL the browser navigates to for this arm."""
        if not self.base_url:
            if not urlsplit(url).scheme:
                raise ArmsError(f"relative corpus URL {url!r} needs a base_url")
            return url
        base = urlsplit(self.base_url)
        u = urlsplit(url)
        if not u.scheme:  # path-only corpus entry
            path = url if url.startswith("/") else "/" + url
            u = urlsplit("http://placeholder" + path)
        return urlunsplit((base.scheme, base.netloc, u.path or "/", u.query, ""))

    def launch_args(self) -> list[str]:
        if self.host_resolver_rules:
            return [f"--host-resolver-rules={self.host_resolver_rules}"]
        return []

    def check_html(self, body: str) -> str | None:
        """None when the body matches the arm's expectations, else why not."""
        if self.html_regex and not re.search(self.html_regex, body):
            return f"html_regex {self.html_regex!r} not found"
        if self.html_no_regex and re.search(self.html_no_regex, body):
            return f"html_no_regex {self.html_no_regex!r} found"
        return None


@dataclass
class ArmsSpec:
    option: str
    mode: str
    arms: dict[str, Arm]
    token: str | None
    warm_requests: int = 2
    warm_delay_ms: int = 500
    warm_max_attempts: int = 10


def parse_arms(data: dict, env: dict | None = None) -> ArmsSpec:
    env = os.environ if env is None else env
    mode = data.get("mode", "instances")
    if mode not in ("instances", "reload"):
        raise ArmsError("mode must be 'instances' or 'reload'")
    raw_arms = data.get("arms") or {}
    if set(raw_arms) != set(ARM_NAMES):
        raise ArmsError("arms must define exactly 'on' and 'off'")
    arms = {}
    for name in ARM_NAMES:
        a = dict(raw_arms[name])
        for k in _INHERITED:
            if k not in a and k in data:
                a[k] = data[k]
        unknown = set(a) - {*_INHERITED, "config", "html_regex", "html_no_regex"}
        if unknown:
            raise ArmsError(f"arm {name}: unknown keys {sorted(unknown)}")
        arms[name] = Arm(name=name, **a)
    if mode == "reload":
        on, off = arms["on"], arms["off"]
        if (on.base_url, on.api, on.host_resolver_rules) != (
            off.base_url,
            off.api,
            off.host_resolver_rules,
        ):
            raise ArmsError(
                "reload mode: both arms must use the same front end and api"
            )
        if not on.api:
            raise ArmsError("reload mode needs 'api' (the worker management API)")
        if not on.config or not off.config:
            raise ArmsError("reload mode needs a 'config' for each arm")
        for arm in (on, off):
            if not (arm.html_regex or arm.html_no_regex):
                raise ArmsError(
                    f"reload mode: arm {arm.name} needs 'html_regex' or "
                    "'html_no_regex' (proof that the reload took effect)"
                )
    token_env = data.get("api_token_env", "PAGESPEED_API_TOKEN")
    warm = data.get("warm") or {}
    return ArmsSpec(
        option=data.get("option") or "option",
        mode=mode,
        arms=arms,
        token=env.get(token_env) or None,
        warm_requests=int(warm.get("requests", 2)),
        warm_delay_ms=int(warm.get("delay_ms", 500)),
        warm_max_attempts=int(warm.get("max_attempts", 10)),
    )


def load_arms(path: str) -> ArmsSpec:
    with open(path, encoding="utf-8") as fh:
        return parse_arms(json.load(fh))


def load_corpus(path: str) -> list[str]:
    """One URL (or path) per line, optionally followed by a note; blank
    lines and lines starting with # are ignored."""
    pages = []
    with open(path, encoding="utf-8") as fh:
        for line in fh:
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            url = line.split()[0]  # anything after the URL is a note
            if url not in pages:
                pages.append(url)
    if not pages:
        raise ArmsError(f"corpus {path} lists no pages")
    return pages


# ---------------------------------------------------------------------------
# Worker management API
# ---------------------------------------------------------------------------


def _api_request(
    api: str, method: str, path: str, body: dict, token: str | None
) -> dict:
    req = urllib.request.Request(
        api.rstrip("/") + path,
        data=json.dumps(body).encode(),
        method=method,
        headers={"Content-Type": "application/json"},
    )
    if token:
        req.add_header("Authorization", f"Bearer {token}")
    try:
        with urllib.request.urlopen(req, timeout=30) as resp:
            text = resp.read().decode("utf-8", "replace")
    except urllib.error.HTTPError as e:
        raise ArmsError(f"{method} {path}: HTTP {e.code}: {e.read()[:300]!r}") from e
    try:
        return json.loads(text) if text else {}
    except json.JSONDecodeError:
        return {"raw": text}


def apply_config(arm: Arm, token: str | None) -> dict:
    """PATCH the arm's config into its worker; fail unless every key was
    applied (a rejected or unknown key would silently measure the wrong
    thing)."""
    if not arm.config:
        return {}
    if not arm.api:
        raise ArmsError(f"arm {arm.name}: 'config' given but no 'api'")
    resp = _api_request(arm.api, "PATCH", "/v1/config", arm.config, token)
    applied = resp.get("applied") or {}
    rejected = resp.get("rejected") or {}
    missing = [k for k in arm.config if k not in applied]
    # A PATCH that sets the value it already has may report nothing applied;
    # confirm through GET then.
    if missing and not rejected:
        current = _get_config(arm.api, token)
        missing = [k for k in missing if current.get(k) != arm.config[k]]
    if rejected or missing:
        raise ArmsError(
            f"arm {arm.name}: config not applied (rejected={rejected}, missing={missing})"
        )
    return resp


def _get_config(api: str, token: str | None) -> dict:
    req = urllib.request.Request(api.rstrip("/") + "/v1/config")
    if token:
        req.add_header("Authorization", f"Bearer {token}")
    with urllib.request.urlopen(req, timeout=30) as resp:
        data = json.loads(resp.read().decode("utf-8", "replace"))
    return data.get("config", data) if isinstance(data, dict) else {}


def purge(arm: Arm, url: str, token: str | None) -> None:
    if arm.api:
        _api_request(arm.api, "POST", "/v1/cache/purge", {"url": url}, token)
