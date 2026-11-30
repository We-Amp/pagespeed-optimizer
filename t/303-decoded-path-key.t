# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

# The cache key is built from r->uri, the percent-decoded request path: a
# request of /m%C3%BC.css reads the entry "/m\xC3\xBC.css", and /a%20b.css
# the entry "/a b.css". The optimizer keys the integrity pins and the
# stylesheet reads it makes for a page the same way (FrontEndKeyUrl).
# A decoded '/' or '.' is read as if sent so: "." and ".." segments are
# removed, and "//" is merged unless merge_slashes is off, so the pins also
# cover those keys (NginxRequestUri).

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


=== TEST 3: a decoded '/' makes a ".." segment, which r->uri removes
--- config
pagespeed on;
pagespeed_cache_path /tmp/test-ps-303-1.vol;

location ~ \.css$ {
}
--- request
GET /d/a%2F..%2Fb.css
--- response_body chomp
d{color:green}
--- response_headers_like
X-PageSpeed: HIT
--- no_error_log
[error]


=== TEST 4: a decoded '/' at the start of the path is merged
--- config
pagespeed on;
pagespeed_cache_path /tmp/test-ps-303-1.vol;

location ~ \.css$ {
}
--- request
GET /%2Fx/y.css
--- response_body chomp
x{color:teal}
--- response_headers_like
X-PageSpeed: HIT
--- no_error_log
[error]


=== TEST 5: without merge_slashes the key keeps the "//"
--- config
pagespeed on;
pagespeed_cache_path /tmp/test-ps-303-1.vol;
merge_slashes off;

location ~ \.css$ {
}
--- request
GET /%2Fx/y.css
--- response_body chomp
xx{color:navy}
--- response_headers_like
X-PageSpeed: HIT
--- no_error_log
[error]


=== TEST 6: control: the plain path reads the same entry as TEST 3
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
