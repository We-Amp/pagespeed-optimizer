# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 We-Amp B.V.

# The Cache-Control header of a page from the cache: a max-age when
# pagespeed_html_max_age or the origin gives the page a lifetime.  When
# neither does, a page is used only after the origin confirmed it, so one
# without an ETag or Last-Modified comes from the origin.
#
# t/seed-307.sh stores the pages.  "stored" is the copy from the cache,
# "origin" the answer of the origin.

use Test::Nginx::Socket 'no_plan';

no_shuffle();
no_root_location();
log_level('warn');

BEGIN {
    system("bash t/seed-307.sh") == 0
        or die "Cache seeding failed";
}

sub server_block {
    my ($directives) = @_;
    return <<"_EOC_";
pagespeed on;
pagespeed_cache_path /tmp/test-ps-307.vol;
$directives
location /origin/ {
    pagespeed off;
    default_type text/html;
    return 200 "origin";
}
location / {
    proxy_pass http://127.0.0.1:\$server_port/origin\$uri;
    proxy_set_header Accept-Encoding "";
}
_EOC_
}

run_tests();

__DATA__

=== TEST 1: safe mode: a max-age from the directive or the origin
--- config eval: main::server_block('pagespeed_html_max_age 300;')
--- request eval
["GET /plain", "GET /max-age"]
--- response_body chomp eval
["stored", "stored"]
--- response_headers eval
["Cache-Control: must-revalidate, max-age=300",
 "Cache-Control: must-revalidate, max-age=600"]


=== TEST 2: aggressive mode: the same lifetimes
--- config eval: main::server_block('pagespeed_cache_mode aggressive; pagespeed_html_max_age 300;')
--- request eval
["GET /plain", "GET /max-age"]
--- response_body chomp eval
["stored", "stored"]
--- response_headers eval
["Cache-Control: max-age=300, stale-while-revalidate=300, stale-if-error=86400",
 "Cache-Control: public, max-age=600, stale-while-revalidate=600, stale-if-error=86400"]


=== TEST 3: without the directive only the origin gives a lifetime
--- config eval: main::server_block('')
--- request eval
["GET /max-age", "GET /plain"]
--- response_body chomp eval
["stored", "origin"]
--- response_headers eval
["Cache-Control: must-revalidate, max-age=600",
 "!Cache-Control"]


=== TEST 4: a no-cache of the origin goes before the directive
--- config eval: main::server_block('pagespeed_html_max_age 300;')
--- request
GET /no-cache
--- response_body chomp
origin
