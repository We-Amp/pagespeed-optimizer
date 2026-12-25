# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.
"""Drive the installed optimizer's browser, and check what it can reach.

  browser-probe.py analyze LIB STEM NOTIFY_SOCKET API_SOCKET TIMEOUT

    Stores a page in the optimizer's cache through the installed client
    library and announces it on the notify socket, as a serving module does,
    then waits until the optimizer has stored the browser profile of that
    page.  The page asks for four resources on loopback, by IP literal and by
    name, from markup and from script.  Prints one line:

      analyzed                 a profile was stored, every viewport was
                               measured, and no request arrived
      analyzed, reached N ...  the browser loaded something: not isolated
      render errors N          a profile was stored, but N renders failed
      no profile in N s        nothing was stored in time

  browser-probe.py lockdown PID CHROME

    Takes the command line of the running browser process PID and starts the
    same browser with it on a page on loopback, once by IP literal and once
    by name.  Neither request may arrive.  The control is the same command
    line without the resolver switch: both must arrive, so that a silent
    listener is the switch at work and not a browser that never loaded
    anything.  Prints one line, "locked down" when all of that holds.

Run it as the optimizer's own user: that user may write the cache, and Chrome
does not start sandboxed as root.
"""

import ctypes
import http.server
import os
import secrets
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time
import urllib.request

RULE = "--host-resolver-rules=MAP * ~NOTFOUND"
GENERATED = "pagespeed_browser_profiles_generated_total"
ERRORS = "pagespeed_browser_analysis_errors_total"
# The capability mask every serving module records an original under.
DEFAULT_MASK = 0x08
# PS_CC_ORIGIN_HEADER_PRESENT: the site sent a Cache-Control header.
CC_HEADER_PRESENT = 0x0200


class Listener:
    """A loopback web server that remembers the paths asked for."""

    def __init__(self):
        hits = self.hits = []

        class Handler(http.server.BaseHTTPRequestHandler):
            def do_GET(self):
                hits.append(self.path)
                body = b"<!doctype html><title>reached</title>"
                self.send_response(200)
                self.send_header("Content-Type", "text/html")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)

            def log_message(self, *args):
                pass

        self.server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        self.port = self.server.server_address[1]
        threading.Thread(target=self.server.serve_forever, daemon=True).start()
        # Reachable from this host both ways, or a silent listener says nothing.
        for host in ("127.0.0.1", "localhost"):
            urllib.request.urlopen(self.url(host, "self-test"), timeout=5).read()
        if len(hits) != 2:
            sys.exit("the listener does not see its own requests: %s" % hits)
        hits.clear()

    def url(self, host, path):
        return "http://%s:%d/%s" % (host, self.port, path)


# ---------------------------------------------------------------- analyze ----


class CacheConfig(ctypes.Structure):
    # The published prefix plus room for the fields of a newer library.
    _fields_ = [
        ("struct_size", ctypes.c_size_t),
        ("volume_path", ctypes.c_char_p),
        ("volume_size", ctypes.c_uint64),
        ("enable_checksum", ctypes.c_int),
        ("ram_cache_size", ctypes.c_size_t),
        ("max_metadata_size", ctypes.c_size_t),
        ("growth_slack", ctypes.c_ubyte * 256),
    ]


class WriteParams(ctypes.Structure):
    # The fields up to origin_cc_flags; struct_size tells the library so.
    _fields_ = [
        ("struct_size", ctypes.c_size_t),
        ("alternate_id", ctypes.c_uint8),
        ("content_length", ctypes.c_uint64),
        ("full_mask", ctypes.c_uint32),
        ("content_type", ctypes.c_int),
        ("flags", ctypes.c_uint8),
        ("origin_ct", ctypes.c_char_p),
        ("origin_etag", ctypes.c_char_p),
        ("cache_inserted_at", ctypes.c_uint32),
        ("origin_max_age", ctypes.c_uint32),
        ("origin_s_maxage", ctypes.c_uint32),
        ("origin_last_modified", ctypes.c_uint32),
        ("origin_cc_flags", ctypes.c_uint16),
    ]


def load(path):
    lib = ctypes.CDLL(path)
    p, s = ctypes.c_void_p, ctypes.c_char_p
    lib.ps_last_error_message.restype = s
    lib.ps_read_shared_config_volume_size.restype = ctypes.c_uint64
    lib.ps_read_shared_config_volume_size.argtypes = [s]
    lib.ps_cache_config_init.restype = None
    lib.ps_cache_config_init.argtypes = [ctypes.POINTER(CacheConfig)]
    lib.ps_cache_attach.argtypes = [ctypes.POINTER(CacheConfig), ctypes.c_uint32,
                                    ctypes.POINTER(p)]
    lib.ps_cache_close.restype = None
    lib.ps_cache_close.argtypes = [p]
    lib.ps_write_params_init_sized.restype = None
    lib.ps_write_params_init_sized.argtypes = [ctypes.POINTER(WriteParams),
                                               ctypes.c_size_t]
    lib.ps_cache_write_begin.argtypes = [p, s, s, s, ctypes.POINTER(WriteParams),
                                         ctypes.POINTER(p)]
    lib.ps_write_data.argtypes = [p, s, ctypes.c_size_t]
    lib.ps_write_close.argtypes = [p]
    lib.ps_notify_worker.argtypes = [s, s, s, s, ctypes.c_int, ctypes.c_uint32]
    return lib


def metrics(api_socket):
    """The two counters, or None while the API does not answer."""
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.settimeout(5)
    data = b""
    try:
        s.connect(api_socket)
        s.sendall(b"GET /v1/metrics HTTP/1.1\r\nHost: localhost\r\n"
                  b"Connection: close\r\n\r\n")
        while True:
            chunk = s.recv(65536)
            if not chunk:
                break
            data += chunk
    except OSError:
        return None
    finally:
        s.close()
    values = {}
    for line in data.decode("utf-8", "replace").splitlines():
        parts = line.split()
        if len(parts) == 2 and parts[0] in (GENERATED, ERRORS):
            values[parts[0]] = int(float(parts[1]))
    return (values[GENERATED], values[ERRORS]) if len(values) == 2 else None


def page(token, listener):
    # A profile is kept per page structure, so each run needs a structure of
    # its own: 32 random bits, spelled in element names.
    bits = "".join("<p>a</p>" if token >> i & 1 else "<section>b</section>"
                   for i in range(32))
    return ("<!doctype html><html><head><title>probe</title>"
            "<style>h1{color:#123}p{margin:0}.unused{color:red}</style></head>"
            "<body><h1>probe</h1>%s"
            '<img src="%s" width="10" height="10">'
            '<img src="%s" width="10" height="10">'
            "<script>new Image().src='%s';fetch('%s').catch(function(){});"
            "</script></body></html>"
            % (bits, listener.url("127.0.0.1", "markup-ip"),
               listener.url("localhost", "markup-name"),
               listener.url("127.0.0.1", "script-ip"),
               listener.url("localhost", "script-name"))).encode()


def analyze(libpath, stem, notify_socket, api_socket, timeout):
    lib = load(libpath)
    listener = Listener()

    def must(what, rc):
        if rc != 0:
            sys.exit("%s failed: %d %s" % (
                what, rc, (lib.ps_last_error_message() or b"").decode()))

    before = metrics(api_socket)
    if before is None:
        sys.exit("the browser counters are not exported")

    config = CacheConfig()
    lib.ps_cache_config_init(ctypes.byref(config))
    config.volume_path = stem.encode()
    config.volume_size = lib.ps_read_shared_config_volume_size(stem.encode())
    cache = ctypes.c_void_p()
    must("ps_cache_attach",
         lib.ps_cache_attach(ctypes.byref(config), 10000, ctypes.byref(cache)))

    token = secrets.randbits(32)
    url, host = b"/probe-%08x.html" % token, b"probe.example"
    html = page(token, listener)
    params = WriteParams()
    lib.ps_write_params_init_sized(ctypes.byref(params), ctypes.sizeof(params))
    params.alternate_id = DEFAULT_MASK
    params.full_mask = DEFAULT_MASK
    params.content_length = len(html)
    params.content_type = 0  # PS_CONTENT_HTML
    params.origin_ct = b"text/html"
    # The site stated a lifetime: only such a page is analyzed.
    params.cache_inserted_at = int(time.time())
    params.origin_max_age = 3600
    params.origin_cc_flags = CC_HEADER_PRESENT
    handle = ctypes.c_void_p()
    must("ps_cache_write_begin",
         lib.ps_cache_write_begin(cache, url, host, b"http",
                                  ctypes.byref(params), ctypes.byref(handle)))
    must("ps_write_data", lib.ps_write_data(handle, html, len(html)))
    must("ps_write_close", lib.ps_write_close(handle))
    must("ps_notify_worker",
         lib.ps_notify_worker(notify_socket.encode(), url, host, b"http", 0,
                              DEFAULT_MASK))
    lib.ps_cache_close(cache)

    deadline = time.time() + timeout
    while time.time() < deadline:
        now = metrics(api_socket)
        if now is not None and now[0] > before[0]:
            time.sleep(1)  # a late request still counts
            if now[1] != before[1]:
                return "render errors %d" % (now[1] - before[1])
            if listener.hits:
                return "analyzed, reached %d: %s" % (
                    len(listener.hits), " ".join(sorted(listener.hits)))
            return "analyzed"
        time.sleep(0.25)
    return "no profile in %d s" % timeout


# --------------------------------------------------------------- lockdown ----


def lockdown(pid, chrome):
    with open("/proc/%s/cmdline" % pid, "rb") as f:
        argv = [a.decode() for a in f.read().split(b"\0") if a]
    if argv.count(RULE) != 1:
        return "the running browser was not started with %s" % RULE
    binary = argv[0] if os.path.isfile(argv[0]) else chrome
    # The pipe needs the optimizer at its other end, the profile directory is
    # in use, and the page replaces the start page.  Everything else stays.
    shared = [a for a in argv[1:]
              if a not in ("--remote-debugging-pipe", "about:blank")
              and not a.startswith("--user-data-dir=")]
    listener = Listener()
    work = tempfile.mkdtemp(prefix="browser-probe-")
    hosts = ("127.0.0.1", "localhost")

    def run(label, switches, seconds):
        """Seconds until both pages arrived (None: not), and who is alive."""
        procs = []
        for host in hosts:
            home = os.path.join(work, label + host)
            os.mkdir(home)
            procs.append(subprocess.Popen(
                [binary, *switches, "--user-data-dir=" + home,
                 "--remote-debugging-port=0",
                 listener.url(host, label + "-" + host)],
                env=dict(os.environ, HOME=home),
                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL))
        start, took = time.time(), None
        want = {"/%s-%s" % (label, host) for host in hosts}
        while time.time() - start < seconds and took is None:
            if want <= set(listener.hits):
                took = time.time() - start
            time.sleep(0.1)
        alive = sum(p.poll() is None for p in procs)
        for p in procs:
            p.kill()
            p.wait()
        return took, alive

    try:
        took, _ = run("control", [a for a in shared if a != RULE], 60)
        if took is None:
            return "inconclusive: without the switch only [%s] arrived" % (
                " ".join(listener.hits))
        listener.hits.clear()
        _, alive = run("locked", shared, max(8, 3 * took))
        if listener.hits:
            return "reached: %s" % " ".join(sorted(listener.hits))
        if alive != len(hosts):
            return "inconclusive: %d of %d browsers still ran" % (
                alive, len(hosts))
        return "locked down"
    finally:
        shutil.rmtree(work, ignore_errors=True)


def main(argv):
    if len(argv) == 7 and argv[1] == "analyze":
        print(analyze(argv[2], argv[3], argv[4], argv[5], int(argv[6])))
    elif len(argv) == 4 and argv[1] == "lockdown":
        print(lockdown(argv[2], argv[3]))
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main(sys.argv)
