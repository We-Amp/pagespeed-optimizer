# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

# A request whose path does not stand for exactly one cache key is passed to
# the origin and neither served from nor stored in the cache
# (src/nginx/request_path_gate.h): a decoded '%', '?' or '#', a raw '#'
# anywhere in the target, an escape other than %20 or an escaped byte from
# %80 up in uppercase hex, and a target that decodes to another path than
# the one nginx routes on (dot segments, merged slashes).  The front proxies
# to an origin without a URI part, so the origin receives each target as
# sent; its answer names that target, or comes from a file, so a response
# stored for one target and served for another would show in the body.
# Every such request is a MISS, and the plain request after it must reach
# the origin (MISS) and then be stored (HIT).

use Test::Nginx::Socket 'no_plan';

our $port = $ENV{TEST_NGINX_SERVER_PORT} || $ENV{TEST_NGINX_PORT} || 1984;
our $origin_port = $port + 41;

# Every response is text/css with a stated lifetime, so each one the module
# evaluates is stored.
our $origin = <<"_EOC_";
server {
    listen 127.0.0.1:$origin_port;
    root html;
    types { }
    default_type text/css;
    add_header Cache-Control "public, max-age=600";
    location / {
        return 200 "origin:\$request_uri";
    }
    location /host/ {
        return 200 "origin:\$host:\$request_uri";
    }
    location /spa/ {
        try_files \$uri /spa/index.html;
    }
}
_EOC_

sub front {
    my ($n) = @_;
    return <<"_EOC_";
pagespeed on;
pagespeed_cache_path /tmp/test-ps-304-$n.vol;
location ~ ^/ {
    proxy_pass http://127.0.0.1:$origin_port;
    proxy_set_header Accept-Encoding "";
}
_EOC_
}

our @front = map { front($_) } 0 .. 14;

# A server block with two names whose origin answers per the host nginx
# chose.
our $front_hosts = <<"_EOC_";
pagespeed on;
pagespeed_cache_path /tmp/test-ps-304-15.vol;
server_name other.test;
location ~ ^/ {
    proxy_pass http://127.0.0.1:$origin_port;
    proxy_set_header Host \$host;
    proxy_set_header Accept-Encoding "";
}
_EOC_

no_shuffle();
log_level('warn');

BEGIN {
    system("bash t/seed-304.sh") == 0
        or die "Cache volume creation failed";
}

run_tests();

__DATA__

=== TEST 1: an ordinary path is stored and then served from the cache
--- http_config eval: $::origin
--- config eval: $::front[1]
--- pipelined_requests eval
["GET /c/app.css", "GET /c/app.css"]
--- response_body eval
["origin:/c/app.css", "origin:/c/app.css"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: HIT"]
--- no_error_log
[error]


=== TEST 2: an escaped space and escaped UTF-8 are still stored and served
--- http_config eval: $::origin
--- config eval: $::front[2]
--- pipelined_requests eval
["GET /u/a%20b.css", "GET /u/a%20b.css", "GET /u/m%C3%BC.css",
 "GET /u/m%C3%BC.css"]
--- response_body eval
["origin:/u/a%20b.css", "origin:/u/a%20b.css", "origin:/u/m%C3%BC.css",
 "origin:/u/m%C3%BC.css"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: HIT", "X-PageSpeed: MISS",
 "X-PageSpeed: HIT"]
--- no_error_log
[error]


=== TEST 3: an escaped percent sign is passed through and keys nothing
--- http_config eval: $::origin
--- config eval: $::front[3]
--- pipelined_requests eval
["GET /d/a%2541.css", "GET /d/a%2541.css", "GET /d/aA.css", "GET /d/aA.css"]
--- response_body eval
["origin:/d/a%2541.css", "origin:/d/a%2541.css", "origin:/d/aA.css",
 "origin:/d/aA.css"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: HIT"]
--- no_error_log
[error]


=== TEST 4: an escaped question mark is passed through and keys nothing
--- http_config eval: $::origin
--- config eval: $::front[4]
--- pipelined_requests eval
["GET /q/app.css%3Fv=1", "GET /q/app.css?v=1", "GET /q/app.css?v=1"]
--- response_body eval
["origin:/q/app.css%3Fv=1", "origin:/q/app.css?v=1", "origin:/q/app.css?v=1"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: HIT"]
--- no_error_log
[error]


=== TEST 5: an escaped hash is passed through and keys nothing
--- http_config eval: $::origin
--- config eval: $::front[5]
--- pipelined_requests eval
["GET /h/app.css%23x", "GET /h/app.css", "GET /h/app.css"]
--- response_body eval
["origin:/h/app.css%23x", "origin:/h/app.css", "origin:/h/app.css"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: HIT"]
--- no_error_log
[error]


=== TEST 6: an origin fallback page answered for an escaped hash is not served for the file
The origin answers the first target with its fallback page, and the second
with the file.
--- http_config eval: $::origin
--- config eval: $::front[6]
--- user_files
>>> spa/app.js
realApp();
>>> spa/index.html
shell
--- pipelined_requests eval
["GET /spa/app.js%23x", "GET /spa/app.js", "GET /spa/app.js"]
--- response_body eval
["shell\n", "realApp();\n", "realApp();\n"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: HIT"]
--- no_error_log
[error]


=== TEST 7: dot segments with encoded slashes are passed through and key nothing
--- http_config eval: $::origin
--- config eval: $::front[7]
--- pipelined_requests eval
["GET /s/x%2F..%2Fapp.css", "GET /s/app.css", "GET /s/app.css"]
--- response_body eval
["origin:/s/x%2F..%2Fapp.css", "origin:/s/app.css", "origin:/s/app.css"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: HIT"]
--- no_error_log
[error]


=== TEST 8: plain dot segments and merged slashes are passed through and key nothing
--- http_config eval: $::origin
--- config eval: $::front[8]
--- pipelined_requests eval
["GET /s/zz/../app.css", "GET //s/app.css", "GET /s/./app.css",
 "GET /s/app.css", "GET /s/app.css"]
--- response_body eval
["origin:/s/zz/../app.css", "origin://s/app.css", "origin:/s/./app.css",
 "origin:/s/app.css", "origin:/s/app.css"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: MISS",
 "X-PageSpeed: HIT"]
--- no_error_log
[error]


=== TEST 9: an encoded slash is passed through and keys nothing
--- http_config eval: $::origin
--- config eval: $::front[9]
--- pipelined_requests eval
["GET /e/a%2Fb.css", "GET /e/a/b.css", "GET /e/a/b.css"]
--- response_body eval
["origin:/e/a%2Fb.css", "origin:/e/a/b.css", "origin:/e/a/b.css"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: HIT"]
--- no_error_log
[error]


=== TEST 10: a canonical entry stored first is not served for the other spellings
--- http_config eval: $::origin
--- config eval: $::front[10]
--- pipelined_requests eval
["GET /b/aA.css", "GET /b/aA.css", "GET /b/a%2541.css", "GET /b/aA.css%23x",
 "GET /b/x/../aA.css", "GET //b/aA.css"]
--- response_body eval
["origin:/b/aA.css", "origin:/b/aA.css", "origin:/b/a%2541.css",
 "origin:/b/aA.css%23x", "origin:/b/x/../aA.css", "origin://b/aA.css"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: HIT", "X-PageSpeed: MISS", "X-PageSpeed: MISS",
 "X-PageSpeed: MISS", "X-PageSpeed: MISS"]
--- no_error_log
[error]


=== TEST 11: an encoded slash keys nothing with merge_slashes off
--- http_config eval: $::origin
--- config eval: $::front[11] . "merge_slashes off;\n"
--- pipelined_requests eval
["GET /m/a/%2Fb.css", "GET /m/a//b.css", "GET /m/a//b.css", "GET /m/%2Fx.css"]
--- response_body eval
["origin:/m/a/%2Fb.css", "origin:/m/a//b.css", "origin:/m/a//b.css",
 "origin:/m/%2Fx.css"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: HIT", "X-PageSpeed: MISS"]
--- no_error_log
[error]


=== TEST 12: a raw '#' after the query is passed through and keys nothing
--- http_config eval: $::origin
--- config eval: $::front[12]
--- pipelined_requests eval
["GET /f/x.css?v=1#x", "GET /f/x.css?v=1", "GET /f/x.css?v=1"]
--- response_body eval
["origin:/f/x.css?v=1#x", "origin:/f/x.css?v=1", "origin:/f/x.css?v=1"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: HIT"]
--- no_error_log
[error]


=== TEST 13: an escaped letter is passed through and keys nothing
--- http_config eval: $::origin
--- config eval: $::front[13]
--- pipelined_requests eval
["GET /l/%61pp.css", "GET /l/app.css", "GET /l/app.css", "GET /l/a%2Bb.css",
 "GET /l/a+b.css", "GET /l/a+b.css"]
--- response_body eval
["origin:/l/%61pp.css", "origin:/l/app.css", "origin:/l/app.css",
 "origin:/l/a%2Bb.css", "origin:/l/a+b.css", "origin:/l/a+b.css"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: HIT",
 "X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: HIT"]
--- no_error_log
[error]


=== TEST 14: lowercase hex is passed through; the uppercase spelling is stored
--- http_config eval: $::origin
--- config eval: $::front[14]
--- pipelined_requests eval
["GET /x/m%c3%bc.css", "GET /x/m%C3%BC.css", "GET /x/m%C3%BC.css",
 "GET /x/m%c3%bc.css"]
--- response_body eval
["origin:/x/m%c3%bc.css", "origin:/x/m%C3%BC.css", "origin:/x/m%C3%BC.css",
 "origin:/x/m%c3%bc.css"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: HIT",
 "X-PageSpeed: MISS"]
--- no_error_log
[error]


=== TEST 15: a request line naming another host than the Host header keys nothing
--- http_config eval: $::origin
--- config eval: $::front_hosts
--- raw_request eval
"GET http://other.test/host/p.css HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n"
--- response_body chomp
origin:other.test:/host/p.css
--- response_headers
X-PageSpeed: MISS
--- no_error_log
[error]


=== TEST 16: the Host header's own request is not served the other host's answer
--- http_config eval: $::origin
--- config eval: $::front_hosts
--- pipelined_requests eval
["GET /host/p.css", "GET /host/p.css"]
--- response_body eval
["origin:localhost:/host/p.css", "origin:localhost:/host/p.css"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: HIT"]
--- no_error_log
[error]
