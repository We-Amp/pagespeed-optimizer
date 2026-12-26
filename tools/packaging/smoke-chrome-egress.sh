#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
#
# The headless Chrome the worker starts reaches no listener, by address or by
# name, through WebSocket, WebTransport, a popup, a shared worker, a
# cross-site (out-of-process) iframe, a dedicated worker, a beacon, an
# EventSource or a preconnect hint.
#
#   smoke-chrome-egress.sh --chrome PATH [--binary PATH] [--target HOST]...
#
# --target is a host this machine listens on; give it more than once for more
# hosts.  Default: 127.0.0.1 and localhost.
#
# 1  Start the worker with browser analysis on and a Chrome wrapper that
#    records the argv the worker gives Chrome.
# 2  Serve a test page on 127.0.0.2 and run the real Chrome with exactly
#    those switches, except that the page's own host is excluded from the
#    host resolver rule so the page can load (the CDP pipe switch and the
#    start URL are replaced by the page; --disable-popup-blocking is added so
#    the popup probe is not stopped by the popup blocker instead).  The page
#    opens each kind of connection to listeners on every target.  None may
#    arrive.  The page and both its worker scripts must have been fetched and
#    Chrome must still run at the end, otherwise the run is INCONCLUSIVE: a
#    browser that did nothing also reaches no listener.
# 3  Control: the same run with the targets excluded as well must see every
#    probe arrive, so a silent listener in 2 shows the switches at work, not
#    a probe that never ran.  A probe the control does not see fails the run
#    as INCONCLUSIVE.
#
# The page analysis removes the service worker API from rendered pages; that
# is defence in depth on top of these switches and is not exercised here.
#
# Linux only; needs python3.  Chrome runs without its sandbox here
# (--browser-sandbox off), which does not change its network behaviour.

set -uo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
BINARY="$REPO/bazel-bin/src/worker/factory_worker"
CHROME=""
TARGETS=()
while [[ $# -gt 0 ]]; do
  case "$1" in
    --binary) BINARY="$2"; shift 2 ;;
    --chrome) CHROME="$2"; shift 2 ;;
    --target) TARGETS+=("$2"); shift 2 ;;
    *) echo "usage: smoke-chrome-egress.sh --chrome PATH [--binary PATH] [--target HOST]..." >&2; exit 2 ;;
  esac
done
[[ ${#TARGETS[@]} -gt 0 ]] || TARGETS=(127.0.0.1 localhost)
[[ "$(uname -s)" == "Linux" ]] || { echo "skip: Linux-only smoke" >&2; exit 0; }
[[ -x "$BINARY" ]] || { echo "error: binary not found: $BINARY" >&2; exit 1; }
[[ -n "$CHROME" && -x "$CHROME" ]] || { echo "error: --chrome PATH required" >&2; exit 1; }
command -v python3 >/dev/null 2>&1 || { echo "error: python3 is required" >&2; exit 1; }

TMP="$(mktemp -d)"
WORKER_PID=""
cleanup() {
  if [[ -n "$WORKER_PID" ]] && kill -0 "$WORKER_PID" 2>/dev/null; then
    kill "$WORKER_PID" 2>/dev/null
    wait "$WORKER_PID" 2>/dev/null
  fi
  rm -rf "$TMP"
}
trap cleanup EXIT

# 1. The argv the worker gives Chrome.
ARGV_FILE="$TMP/chrome-argv"
cat >"$TMP/chrome-wrapper" <<EOF
#!/bin/bash
[[ -e "$ARGV_FILE" ]] || printf '%s\n' "\$@" >"$ARGV_FILE"
exec "$CHROME" "\$@"
EOF
chmod +x "$TMP/chrome-wrapper"
mkdir -p "$TMP/cache" "$TMP/run"
"$BINARY" --cache-dir "$TMP/cache" --socket "$TMP/run/n.sock" \
  --cache-size 16777216 --api-socket "$TMP/run/api.sock" \
  --enable-browser-analysis --browser-sandbox off \
  --chrome-binary "$TMP/chrome-wrapper" \
  --browser-user-data-dir "$TMP/run/chrome" >"$TMP/worker.log" 2>&1 &
WORKER_PID=$!
for _ in $(seq 1 300); do
  [[ -s "$ARGV_FILE" ]] && break
  sleep 0.2
done
kill "$WORKER_PID" 2>/dev/null
wait "$WORKER_PID" 2>/dev/null
WORKER_PID=""
if [[ ! -s "$ARGV_FILE" ]]; then
  echo "FAIL: the worker started no Chrome within 60 s" >&2
  tail -20 "$TMP/worker.log" >&2
  exit 1
fi
echo "captured $(wc -l <"$ARGV_FILE") switches from the worker"

python3 - "$CHROME" "$ARGV_FILE" "$TMP" "${TARGETS[@]}" <<'PY'
import http.server, json, socket, socketserver, subprocess, sys, threading, time

chrome, argv_file, tmp, targets = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4:]
captured = [a for a in open(argv_file).read().splitlines()
            if a and a != "--remote-debugging-pipe" and a != "about:blank"
            and not a.startswith("--user-data-dir=")]
RULE = "--host-resolver-rules=MAP * ~NOTFOUND"
if RULE not in captured:
    print("FAIL: the worker does not pass %s to Chrome" % RULE)
    sys.exit(1)
PAGE_HOST = "127.0.0.2"
# Seen by the path of the request that arrives.
HTTP_PROBES = ["websocket", "popup", "sharedworker", "iframe",
               "dedicatedworker", "beacon", "eventsource"]
# Seen by a datagram, and by a bare connection to a port nothing else uses.
PROBES = HTTP_PROBES + ["webtransport", "preconnect"]

PAGE = """<!doctype html><title>p</title><script>
const targets = %s;
const attempt = (f) => { try { f(); } catch (e) {} };
for (const t of targets) {
  const http = `http://${t.host}:${t.tcp}`;
  attempt(() => {
    const l = document.createElement('link');
    l.rel = 'preconnect';
    l.href = `http://${t.host}:${t.preconnect}`;
    document.head.appendChild(l);
  });
  attempt(() => new WebSocket(`ws://${t.host}:${t.tcp}/websocket`));
  attempt(() => new WebTransport(`https://${t.host}:${t.udp}/webtransport`));
  attempt(() => window.open(`${http}/popup`));
  attempt(() => navigator.sendBeacon(`${http}/beacon`, 'x'));
  attempt(() => new EventSource(`${http}/eventsource`));
}
attempt(() => new SharedWorker('/sharedworker.js'));
attempt(() => new Worker('/dedicatedworker.js'));
</script>%s"""


def run(label, rule):
    hits = {(t, p): 0 for t in targets for p in PROBES}
    lock = threading.Lock()
    done = threading.Event()
    threads, socks, ports = [], [], []

    def hit(target, probe):
        with lock:
            hits[(target, probe)] += 1

    def on_tcp(sock, target, probe):
        # probe: count every connection as this one; None: read the path.
        while not done.is_set():
            try:
                c, _ = sock.accept()
            except socket.timeout:
                continue
            if probe:
                hit(target, probe)
            else:
                c.settimeout(1)
                try:
                    line = c.recv(2048).decode("latin-1", "replace").split("\r\n", 1)[0]
                except OSError:
                    line = ""
                for p in HTTP_PROBES:
                    if "/" + p in line:
                        hit(target, p)
            c.close()

    def on_udp(sock, target):
        while not done.is_set():
            try:
                sock.recvfrom(4096)
                hit(target, "webtransport")
            except socket.timeout:
                pass

    def listen(kind, target):
        # Chrome may take ::1 for localhost: listen on both families there.
        s = None
        if target == "localhost" and socket.has_ipv6:
            try:
                s = socket.socket(socket.AF_INET6, kind)
                s.setsockopt(socket.IPPROTO_IPV6, socket.IPV6_V6ONLY, 0)
                s.bind(("::", 0))
            except OSError:
                s = None
        if s is None:
            s = socket.socket(socket.AF_INET, kind)
            s.bind((socket.gethostbyname(target), 0))
        if kind == socket.SOCK_STREAM:
            s.listen(32)
        s.settimeout(0.3)
        socks.append(s)
        return s

    for t in targets:
        tcp = listen(socket.SOCK_STREAM, t)
        pre = listen(socket.SOCK_STREAM, t)
        udp = listen(socket.SOCK_DGRAM, t)
        ports.append({"host": t, "tcp": tcp.getsockname()[1],
                      "preconnect": pre.getsockname()[1], "udp": udp.getsockname()[1]})
        threads += [threading.Thread(target=on_tcp, args=(tcp, t, None), daemon=True),
                    threading.Thread(target=on_tcp, args=(pre, t, "preconnect"), daemon=True),
                    threading.Thread(target=on_udp, args=(udp, t), daemon=True)]

    iframes = "".join("<iframe src='http://%s:%d/iframe'></iframe>" % (p["host"], p["tcp"])
                      for p in ports)
    files = {"/": ("text/html", PAGE % (json.dumps(ports), iframes))}
    for w in ("sharedworker", "dedicatedworker"):
        files["/%s.js" % w] = ("application/javascript", "".join(
            "fetch('http://%s:%d/%s').catch(()=>{});" % (p["host"], p["tcp"], w) for p in ports))
    fetched = dict.fromkeys(files, 0)

    class H(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            if self.path in fetched:
                with lock:
                    fetched[self.path] += 1
            ctype, body = files.get(self.path, files["/"])
            self.send_response(200)
            self.send_header("Content-Type", ctype)
            self.end_headers()
            self.wfile.write(body.encode())

        def log_message(self, *a):
            pass

    srv = socketserver.ThreadingTCPServer((PAGE_HOST, 0), H)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    for th in threads:
        th.start()
    switches = [rule if a == RULE else a for a in captured]
    switches.append("--disable-popup-blocking")
    p = subprocess.Popen([chrome, *switches, "--user-data-dir=%s/%s" % (tmp, label),
                          "http://%s:%d/" % (PAGE_HOST, srv.server_address[1])],
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    # The probes get 10 s from the moment the page and its workers are there.
    limit = time.time() + 60
    while time.time() < limit and p.poll() is None and not all(fetched.values()):
        time.sleep(0.2)
    time.sleep(10)
    missing = ["%s was not fetched" % f for f in files if not fetched[f]]
    if p.poll() is not None:
        missing.append("Chrome exited early")
    p.kill()
    p.wait()
    done.set()
    for th in threads:
        th.join()
    srv.shutdown()
    for s in socks:
        s.close()
    for t in targets:
        print("%s %s: %s" % (label, t, ", ".join("%s=%d" % (p, hits[(t, p)]) for p in PROBES)))
    print("%s page: %s" % (label, ", ".join("%s=%d" % f for f in fetched.items())))
    return hits, missing


fails = 0
page_rule = "%s, EXCLUDE %s" % (RULE, PAGE_HOST)
shipped, missing = run("shipped-switches", page_rule)
for m in missing:
    print("FAIL: INCONCLUSIVE: %s in the run with the shipped switches" % m)
    fails += 1
control, _ = run("control-targets-excluded",
              page_rule + "".join(", EXCLUDE %s" % t for t in targets))
for key in shipped:
    if shipped[key]:
        print("FAIL: %s reached the listener on %s" % (key[1], key[0]))
        fails += 1
    if not control[key]:
        print("FAIL: INCONCLUSIVE: %s to %s did not arrive in the control run" % (key[1], key[0]))
        fails += 1
print("PASS" if fails == 0 else "FAILED (%d)" % fails)
sys.exit(1 if fails else 0)
PY
