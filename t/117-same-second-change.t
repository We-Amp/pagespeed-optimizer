# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

# A published file that is replaced within the second of its previous version
# is read again. In each case a background script (t/seed-117.sh) sends a first
# request, so that nginx has read the first version, and then replaces the
# file; both versions have the same modification time. The request below
# completes its header a few seconds later and must see the second version.
#
# The key files are not valid ones: reading one logs a warning, so the number
# of warnings is the number of times the file was read.

BEGIN {
    system("bash t/seed-117.sh") == 0
        or die "Test setup failed";
}

use Test::Nginx::Socket 'no_plan';

no_shuffle();
log_level('warn');
run_tests();

__DATA__

=== TEST 1: the shared settings (web_bot_auth turned on)
--- config
pagespeed on;
pagespeed_cache_path /tmp/psstamp-117/config/cache.vol;

location /origin {
    pagespeed off;
    default_type text/html;
    return 200 "hello";
}
location /t {
    proxy_pass http://127.0.0.1:$server_port/origin;
    proxy_set_header Accept-Encoding "";
}
--- init
system("bash t/seed-117.sh change config </dev/null >/tmp/psstamp-117/config/log 2>&1 &");
--- raw_request eval
["GET /t HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\nSignature: sig1=:AAAA:\r\n", "\r\n"]
--- raw_request_middle_delay: 6
--- timeout: 20
--- response_body chomp
hello
--- response_headers
x-verified-bot: unknown
--- no_error_log
[crit]
[alert]



=== TEST 2: the Web Bot Auth keys
--- config
pagespeed on;
pagespeed_cache_path /tmp/psstamp-117/wba/cache.vol;

location /origin {
    pagespeed off;
    default_type text/html;
    return 200 "hello";
}
location /t {
    proxy_pass http://127.0.0.1:$server_port/origin;
    proxy_set_header Accept-Encoding "";
}
--- init
system("bash t/seed-117.sh change wba </dev/null >/tmp/psstamp-117/wba/log 2>&1 &");
--- raw_request eval
["GET /t HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n", "\r\n"]
--- raw_request_middle_delay: 6
--- timeout: 20
--- error_code: 200
--- grep_error_log: web-bot-auth keys file at /tmp/psstamp-117/wba/pagespeed-webbotauth-keys.conf has an unrecognized format
--- grep_error_log_out
web-bot-auth keys file at /tmp/psstamp-117/wba/pagespeed-webbotauth-keys.conf has an unrecognized format
web-bot-auth keys file at /tmp/psstamp-117/wba/pagespeed-webbotauth-keys.conf has an unrecognized format
--- no_error_log
[crit]
[alert]



=== TEST 3: the RSL-CAP keys
--- config
pagespeed on;
pagespeed_cache_path /tmp/psstamp-117/rsl/cache.vol;

location /origin {
    pagespeed off;
    default_type text/html;
    return 200 "hello";
}
location /t {
    proxy_pass http://127.0.0.1:$server_port/origin;
    proxy_set_header Accept-Encoding "";
}
--- init
system("bash t/seed-117.sh change rsl </dev/null >/tmp/psstamp-117/rsl/log 2>&1 &");
--- raw_request eval
["GET /t HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n", "\r\n"]
--- raw_request_middle_delay: 6
--- timeout: 20
--- error_code: 401
--- grep_error_log: rsl-cap keys file at /tmp/psstamp-117/rsl/pagespeed-rslcap-keys.conf has an unrecognized format
--- grep_error_log_out
rsl-cap keys file at /tmp/psstamp-117/rsl/pagespeed-rslcap-keys.conf has an unrecognized format
rsl-cap keys file at /tmp/psstamp-117/rsl/pagespeed-rslcap-keys.conf has an unrecognized format
--- no_error_log
[crit]
[alert]
