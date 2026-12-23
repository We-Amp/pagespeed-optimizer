# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

use Test::Nginx::Socket 'no_plan';

no_shuffle();
log_level('warn');

# Pre-create the empty cache volume for TEST 2 before tests. Since #1319
# the module opens the cache resolve-only (volume_size = 0) and cannot
# cold-create a volume — TEST 2 requires a volume that exists but has no
# entries. TEST 1's /nonexistent/path/cache.vol stays missing on purpose:
# it pins the misconfiguration contract. The seed script also prepares the
# empty directory TEST 3 waits in, the unreadable one TEST 4 uses and the
# damaged volumes of TESTS 5 and 6.
BEGIN {
    system("bash t/seed-400.sh") == 0
        or die "Cache volume creation failed";
}

run_tests();

__DATA__

=== TEST 1: cache path in a missing directory fails loud AND fail-open (resolve-only contract)
Since #1319 the module opens the cache resolve-only (volume_size = 0) and
cannot cold-create a volume. A cache path whose directory does not exist is
a misconfiguration: the module cannot even look for the volume, so it must
log a loud [error] naming the path and the reason AND still serve the
request by proxying to upstream. It does not mistake this for waiting on
the optimizer.
--- config
pagespeed on;
pagespeed_cache_path /nonexistent/path/cache.vol;

location /origin {
    pagespeed off;
    default_type text/css;
    return 200 "body";
}
location /t {
    proxy_pass http://127.0.0.1:$server_port/origin;
    proxy_set_header Accept-Encoding "";
}
--- request
GET /t
--- error_code: 200
--- response_body chomp
body
--- error_log
cannot look for the cache volume at /nonexistent/path/cache.vol
--- no_error_log
waiting for the optimizer to create the cache volume
[crit]
[alert]


=== TEST 2: query strings produce distinct cache entries
--- config
pagespeed on;
pagespeed_cache_path /tmp/test-ps-400-2.vol;

location /origin {
    pagespeed off;
    default_type text/css;
    return 200 "versioned content";
}
location /t {
    proxy_pass http://127.0.0.1:$server_port/origin;
    proxy_set_header Accept-Encoding "";
}
--- request
GET /t?v=1
--- response_headers
X-PageSpeed: MISS
--- no_error_log
[crit]



=== TEST 3: no volume yet in an existing directory waits quietly AND fail-open
The optimizer creates the volume; the module only attaches to it. While the
directory exists and holds no volume, the module says once (and again every
minute) that it is waiting, serves by proxying to upstream, and does not log
an open failure per request or create a file of its own.
--- config
pagespeed on;
pagespeed_cache_path /tmp/test-ps-400-wait/cache.vol;

location /origin {
    pagespeed off;
    default_type text/css;
    return 200 "body";
}
location /t {
    proxy_pass http://127.0.0.1:$server_port/origin;
    proxy_set_header Accept-Encoding "";
}
location /listing {
    pagespeed off;
    alias /tmp/test-ps-400-wait/;
    autoindex on;
}
# nginx's own error log, so the last request can count the wait line across
# the whole block (relative to the server prefix, i.e. the servroot).
location = /errlog {
    pagespeed off;
    default_type text/plain;
    alias logs/error.log;
}
--- request eval
["GET /t", "GET /t", "GET /listing/", "GET /errlog"]
--- response_body_like eval
["^body\$", "^body\$", "(?s)^(?!.*cache\\.vol)",
 "(?s)\\A(?:(?!waiting for the optimizer).)*waiting for the optimizer to create the cache volume at /tmp/test-ps-400-wait/cache\\.vol(?:(?!waiting for the optimizer).)*\\z"]
--- no_error_log
cannot look for the cache volume
failed to open cache
[crit]
[alert]



=== TEST 4: an unreadable cache directory fails loud AND fail-open
A directory the web-server user cannot list (for example, the user is not in
the cache directory's group) is a configuration problem, not a volume still
to come: it is logged at [error] with the reason, never as a wait.
Skipped when the suite runs as root: Test::Nginx then runs the nginx workers
as root too, and root can list any directory, so the case cannot be set up.
The library test ProbeUnsizedVolumeReportsAnUnreadableDirectory covers it.
--- skip_eval: 1: $> == 0
--- config
pagespeed on;
pagespeed_cache_path /tmp/test-ps-400-locked/cache.vol;

location /origin {
    pagespeed off;
    default_type text/css;
    return 200 "body";
}
location /t {
    proxy_pass http://127.0.0.1:$server_port/origin;
    proxy_set_header Accept-Encoding "";
}
--- request
GET /t
--- error_code: 200
--- response_body chomp
body
--- error_log eval
qr{\[error\].*cannot look for the cache volume at /tmp/test-ps-400-locked/cache\.vol \(.*Permission denied\)}
--- no_error_log
waiting for the optimizer to create the cache volume
[crit]
[alert]



=== TEST 5: a damaged volume is left alone, reported once AND fail-open
The volume file is there but is not a usable volume. The optimizer owns it
and repairs it when it next starts, so the module must not delete or replace
it. It reports the failed open once (and again every minute), not once per
request, and serves by proxying to upstream.
--- config
pagespeed on;
pagespeed_cache_path /tmp/test-ps-400-damaged/cache.vol;

location /origin {
    pagespeed off;
    default_type text/css;
    return 200 "body";
}
location /t {
    proxy_pass http://127.0.0.1:$server_port/origin;
    proxy_set_header Accept-Encoding "";
}
location /listing {
    pagespeed off;
    alias /tmp/test-ps-400-damaged/;
    autoindex on;
}
location = /errlog {
    pagespeed off;
    default_type text/plain;
    alias logs/error.log;
}
--- request eval
["GET /t", "GET /t", "GET /t", "GET /listing/", "GET /errlog"]
--- response_body_like eval
["^body\$", "^body\$", "^body\$",
 "cache-\\d+-[0-9a-f]{16}\\.vol</a>[^\\n]* 16\\r?\\n",
 "(?s)\\A(?:(?!failed to open cache).)*failed to open cache at /tmp/test-ps-400-damaged/cache\\.vol \\(the cache file is damaged: [^)]*\\)[^\\n]*Restart the optimizer(?:(?!failed to open cache).)*\\z"]
--- no_error_log
waiting for the optimizer to create the cache volume
cannot look for the cache volume
[crit]
[alert]


=== TEST 6: a running nginx attaches once the optimizer has repaired the volume
The background script sends a first request, which finds the volume damaged, and
then plays the optimizer that starts again. The request below completes its
header 10 seconds later and is served from the cache, without a reload.
--- config
pagespeed on;
pagespeed_cache_path /tmp/test-ps-400-repair/cache.vol;

location /origin {
    pagespeed off;
    default_type text/css;
    return 200 "from-origin";
}
location = /t {
    proxy_pass http://127.0.0.1:$server_port/origin;
    proxy_set_header Accept-Encoding "";
}
location = /style.css {
    proxy_pass http://127.0.0.1:$server_port/origin;
    proxy_set_header Accept-Encoding "";
}
--- init
system("bash t/seed-400.sh repair </dev/null >/tmp/test-ps-400-repair/log 2>&1 &");
--- raw_request eval
["GET /style.css HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n", "\r\n"]
--- raw_request_middle_delay: 10
--- timeout: 30
--- response_body chomp
h1{color:red}
--- response_headers
X-PageSpeed: HIT
--- error_log
failed to open cache at /tmp/test-ps-400-repair/cache.vol
--- no_error_log
[crit]
[alert]



=== TEST 7: a volume other users can access is refused, with the reason and the remedy
The optimizer makes its volume private to its user and group. A file others can
access is not used; the log line says so, gives the mode and says what to check.
--- config
pagespeed on;
pagespeed_cache_path /tmp/test-ps-400-open/cache.vol;

location /origin {
    pagespeed off;
    default_type text/css;
    return 200 "body";
}
location /t {
    proxy_pass http://127.0.0.1:$server_port/origin;
    proxy_set_header Accept-Encoding "";
}
location = /errlog {
    pagespeed off;
    default_type text/plain;
    alias logs/error.log;
}
--- request eval
["GET /t", "GET /t", "GET /errlog"]
--- response_body_like eval
["^body\$", "^body\$",
 "(?s)\\A(?:(?!failed to open cache).)*failed to open cache at /tmp/test-ps-400-open/cache\\.vol \\(the cache file cannot be used: [^\\n]*0666[^\\n]*Check that the web-server user(?:(?!failed to open cache).)*\\z"]
--- no_error_log
[crit]
[alert]
