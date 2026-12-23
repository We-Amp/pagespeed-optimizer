# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

# The charset parameter of a proxied response's Content-Type is stored with the
# entry. The optimizer needs it to know whether a stylesheet's text may be
# copied into a page. A hit answers with the stored Content-Type.

use Test::Nginx::Socket 'no_plan';

no_shuffle();
log_level('warn');

BEGIN {
    system("bash t/seed-119.sh") == 0
        or die "Cache volume creation failed";
}

run_tests();

__DATA__

=== TEST 1: a stored stylesheet keeps its charset parameter
--- config
pagespeed on;
pagespeed_cache_path /tmp/test-ps-119-1.vol;

location /origin {
    pagespeed off;
    default_type "text/css; charset=iso-8859-1";
    add_header Cache-Control "public, max-age=600";
    return 200 ".a{color:red}";
}
location /style.css {
    proxy_pass http://127.0.0.1:$server_port/origin;
    proxy_set_header Accept-Encoding "";
}
--- pipelined_requests eval
["GET /style.css", "GET /style.css"]
--- response_headers eval
["X-PageSpeed: MISS\nContent-Type: text/css; charset=iso-8859-1",
 "X-PageSpeed: HIT\nContent-Type: text/css; charset=iso-8859-1"]
--- no_error_log
[error]
