# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

# When nginx cannot use the optimizer's published settings after a change, it
# keeps the settings it read before, logs each reason once, and reads the file
# again on the next check, also when the file does not change any more.
#
# In each case a background script (t/seed-118.sh) sends the requests and
# changes the file between them. It writes one line per request to a results
# file, which the request below fetches after the script has finished.

BEGIN {
    system("bash t/seed-118.sh") == 0
        or die "Test setup failed";
}

use Test::Nginx::Socket 'no_plan';

no_shuffle();
log_level('warn');
run_tests();

__DATA__

=== TEST 1: an unusable file does not turn token enforcement off
In turn: a whole file, one that was cut off, the same one again, no file, a
file in a newer format, and that file repaired, with the time of last change it
had. Only the last one turns enforcement off.
--- config
pagespeed on;
pagespeed_cache_path /tmp/pskeep-118/rsl/cache.vol;

location /origin {
    pagespeed off;
    default_type text/html;
    return 200 "hello";
}
location /t {
    proxy_pass http://127.0.0.1:$server_port/origin;
    proxy_set_header Accept-Encoding "";
}
location = /results {
    pagespeed off;
    default_type text/plain;
    alias /tmp/pskeep-118/rsl/results;
}
location = /errlog {
    pagespeed off;
    default_type text/plain;
    alias logs/error.log;
}
--- init
system("bash t/seed-118.sh rsl </dev/null >/tmp/pskeep-118/rsl/log 2>&1 &");
--- raw_request eval
["GET /results HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n", "\r\n"]
--- raw_request_middle_delay: 16
--- timeout: 40
--- response_body
whole 401
cut 401
cut 401
gone 401
newer 401
newer 401
repaired 200
--- no_error_log
[crit]
[alert]
[emerg]



=== TEST 2: each reason is in the log once
--- config
location = /count {
    default_type text/plain;
    alias /tmp/pskeep-118/rsl/count;
}
--- request
GET /count
--- response_body
is incomplete or damaged; keeping: 1
is not there; keeping: 1
to the same release; keeping: 1
using defaults: 0



=== TEST 3: opening the cache, and opening it again after a purge, keep the settings
The file is cut off before the first request, so the settings come from the
start of nginx. The next request comes after a purge.
--- config
pagespeed on;
pagespeed_cache_path /tmp/pskeep-118/open/cache.vol;

location /origin {
    pagespeed off;
    default_type text/html;
    return 200 "hello";
}
location /t {
    proxy_pass http://127.0.0.1:$server_port/origin;
    proxy_set_header Accept-Encoding "";
}
location = /results {
    pagespeed off;
    default_type text/plain;
    alias /tmp/pskeep-118/open/results;
}
--- init
system("bash t/seed-118.sh open </dev/null >/tmp/pskeep-118/open/log 2>&1 &");
--- raw_request eval
["GET /results HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n", "\r\n"]
--- raw_request_middle_delay: 12
--- timeout: 40
--- response_body
opened 200 x-verified-bot: unknown
later 200 x-verified-bot: unknown
purged 200 x-verified-bot: unknown
later 200 x-verified-bot: unknown
--- no_error_log
failed to open cache
cache reopen failed
[crit]
[alert]
[emerg]
