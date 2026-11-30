# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

# The cache key is built from r->uri, the percent-decoded request path: a
# request of /m%C3%BC.css reads the entry "/m\xC3\xBC.css", and /a%20b.css
# the entry "/a b.css". The optimizer keys the integrity pins and the
# stylesheet reads it makes for a page the same way (FrontEndKeyUrl).

use Test::Nginx::Socket 'no_plan';

no_shuffle();
log_level('warn');

BEGIN {
    system("bash t/seed-303.sh") == 0
        or die "Cache seeding failed";
}

run_tests();

__DATA__

=== TEST 1: a percent-encoded UTF-8 path reads the entry under its decoded bytes
--- config
pagespeed on;
pagespeed_cache_path /tmp/test-ps-303-1.vol;

location ~ \.css$ {
}
--- request
GET /m%C3%BC.css
--- response_body chomp
u{color:red}
--- response_headers_like
X-PageSpeed: HIT
--- no_error_log
[error]


=== TEST 2: an encoded space reads the entry under a space
--- config
pagespeed on;
pagespeed_cache_path /tmp/test-ps-303-1.vol;

location ~ \.css$ {
}
--- request
GET /a%20b.css
--- response_body chomp
s{color:blue}
--- response_headers_like
X-PageSpeed: HIT
--- no_error_log
[error]
