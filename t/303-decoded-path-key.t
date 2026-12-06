# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

# The cache key is built from r->uri, the percent-decoded request path: a
# request of /m%C3%BC.css reads the entry "/m\xC3\xBC.css", and /a%20b.css
# the entry "/a b.css". The optimizer keys the integrity pins and the
# stylesheet reads it makes for a page the same way (FrontEndKeyUrl).
# An encoded '/' is never read from or stored in the cache, whatever its
# decoded key ("." and ".." segments removed, "//" merged unless
# merge_slashes is off): such a request goes to the origin
# (src/nginx/request_path_gate.h), so the entries seeded under those keys
# are not served for it.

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


=== TEST 3: an encoded '/' making a ".." segment is not served the entry under the resolved path
--- config
pagespeed on;
pagespeed_cache_path /tmp/test-ps-303-1.vol;

location ~ \.css$ {
    log_not_found off;
}
--- request
GET /d/a%2F..%2Fb.css
--- error_code: 404
--- response_headers
!X-PageSpeed
--- no_error_log
[error]


=== TEST 4: an encoded '/' at the start of the path is not served the entry under the merged path
--- config
pagespeed on;
pagespeed_cache_path /tmp/test-ps-303-1.vol;

location ~ \.css$ {
    log_not_found off;
}
--- request
GET /%2Fx/y.css
--- error_code: 404
--- response_headers
!X-PageSpeed
--- no_error_log
[error]


=== TEST 5: without merge_slashes an encoded '/' is not served the entry under "//"
--- config
pagespeed on;
pagespeed_cache_path /tmp/test-ps-303-1.vol;
merge_slashes off;

location ~ \.css$ {
    log_not_found off;
}
--- request
GET /%2Fx/y.css
--- error_code: 404
--- response_headers
!X-PageSpeed
--- no_error_log
[error]


=== TEST 6: control: the plain path reads the entry TEST 3 is not served
--- config
pagespeed on;
pagespeed_cache_path /tmp/test-ps-303-1.vol;

location ~ \.css$ {
}
--- request
GET /d/b.css
--- response_body chomp
d{color:green}
--- response_headers_like
X-PageSpeed: HIT
--- no_error_log
[error]
