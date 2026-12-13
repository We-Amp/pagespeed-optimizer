# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

# Requests the server rewrites internally (try_files, rewrite, an index, a
# named location, a changed $args):
#   * rewritten to a static file: stored under that file's own key, the one
#     a direct request for it uses;
#   * rewritten to a location an application answers: stored under the URL
#     the client asked for together with the target, so different URLs, and
#     clients one URL is rewritten differently for (a request header, a file
#     on disk), never share an entry;
#   * whose target changes while being served (a try_files match), served
#     through an error_page, or after an upstream's decision
#     (X-Accel-Redirect): not stored.
# URL disallow patterns apply to the URL the client asked for.  The origin
# answers with the request target it receives, so a response stored for one
# request and served for another would show in the body.

use Test::Nginx::Socket 'no_plan';

our $port = $ENV{TEST_NGINX_SERVER_PORT} || $ENV{TEST_NGINX_PORT} || 1984;
our $origin_port = $port + 42;

our $origin = <<"_EOC_";
server {
    listen 127.0.0.1:$origin_port;
    types { }
    default_type text/css;
    add_header Cache-Control "public, max-age=600";
    location / {
        return 200 "origin:\$request_uri";
    }
    location /xa/ {
        add_header X-Accel-Redirect /protected/file.css;
        return 200 "";
    }
}
_EOC_

sub vol {
    my ($n) = @_;
    return "pagespeed on;\npagespeed_cache_path /tmp/test-ps-305-$n.vol;\n";
}

our $fc_location = <<"_EOC_";
location = /fc {
    proxy_pass http://127.0.0.1:$origin_port\$request_uri;
    proxy_set_header Accept-Encoding "";
}
_EOC_

our $try_files = vol(1) . <<"_EOC_" . $fc_location;
location /t/ {
    try_files \$uri /fc?\$args;
}
_EOC_

our $rewrite_last = vol(2) . <<"_EOC_" . $fc_location;
location /r/ {
    rewrite ^ /fc last;
}
_EOC_

our $error_page = vol(3) . <<"_EOC_" . $fc_location;
location /e/ {
    error_page 404 =200 /fc;
    return 404;
}
_EOC_

our $rewrite_break = vol(4) . <<"_EOC_";
location /p/ {
    rewrite ^ /internal break;
    proxy_pass http://127.0.0.1:$origin_port\$request_uri;
    proxy_set_header Accept-Encoding "";
}
_EOC_

our $static = vol(5) . <<"_EOC_";
location /s/ {
    types { }
    default_type text/css;
    add_header Cache-Control "public, max-age=600";
}
_EOC_

our $accel = vol(6) . <<"_EOC_";
location /xa/ {
    proxy_pass http://127.0.0.1:$origin_port;
    proxy_set_header Accept-Encoding "";
}
location /protected/ {
    internal;
    types { }
    default_type text/css;
    add_header Cache-Control "public, max-age=600";
}
_EOC_

our $rewritten_location = <<"_EOC_";
location ~ ^/(de|en|real|maint)/ {
    proxy_pass http://127.0.0.1:$origin_port;
    proxy_set_header Accept-Encoding "";
}
_EOC_

our $language = vol(8) . <<"_EOC_" . $rewritten_location;
location /l/ {
    if (\$http_accept_language ~* ^de) {
        rewrite ^/l/(.*)\$ /de/\$1 last;
    }
    rewrite ^/l/(.*)\$ /en/\$1 last;
}
_EOC_

our $maintenance = vol(9) . <<"_EOC_" . $rewritten_location;
location /mt/ {
    if (-f /tmp/test-ps-305-maint.flag) {
        rewrite ^ /maint/ last;
    }
    rewrite ^/mt/(.*)\$ /real/\$1 last;
}
_EOC_

our $denied = vol(10) . <<"_EOC_";
location /dn/ {
    set_real_ip_from 127.0.0.1;
    real_ip_header X-Client;
    allow 10.0.0.1;
    deny all;
    error_page 403 =200 /blocked.css;
    proxy_pass http://127.0.0.1:$origin_port;
    proxy_set_header Accept-Encoding "";
}
location = /blocked.css {
    types { }
    default_type text/css;
    add_header Cache-Control "public, max-age=600";
}
_EOC_

our $set_args = vol(11) . <<"_EOC_";
location /sa/ {
    if (\$http_x_variant) {
        set \$args "v=\$http_x_variant";
    }
    proxy_pass http://127.0.0.1:$origin_port;
    proxy_set_header Accept-Encoding "";
}
_EOC_

our $maps = <<"_EOC_";
map \$http_accept \$webp_suffix {
    default "";
    "~image/webp" ".webp";
}
map \$http_accept_language \$lang {
    default en;
    "~^de" de;
}
_EOC_

our $static_types = <<"_EOC_";
    types { }
    default_type text/css;
    add_header Cache-Control "public, max-age=600";
_EOC_

our $webp = vol(13) . <<"_EOC_";
location /img/ {
$static_types
    try_files \$uri\$webp_suffix \$uri =404;
}
_EOC_

our $index_html = vol(14) . <<"_EOC_";
location /ix/ {
$static_types
    index index.html;
}
_EOC_

our $index_php = vol(15) . <<"_EOC_";
location /ip/ {
    index index.php;
}
location = /ip/index.php {
    proxy_pass http://127.0.0.1:$origin_port\$request_uri;
    proxy_set_header Accept-Encoding "";
}
_EOC_

our $spa = vol(16) . <<"_EOC_";
location /spa/ {
$static_types
    try_files \$uri /spa/index.html;
}
_EOC_

our $lang_static = vol(17) . <<"_EOC_";
location /ls/ {
    rewrite ^ /st/\$lang\$uri last;
}
location /st/ {
$static_types
}
location /lp/ {
    rewrite ^ /px/\$lang\$uri last;
}
location /px/ {
    proxy_pass http://127.0.0.1:$origin_port;
    proxy_set_header Accept-Encoding "";
}
_EOC_

our $raw_target = vol(18) . <<"_EOC_";
location /rq/ {
    rewrite ^ /files/\$http_x_name last;
}
location /files/ {
$static_types
}
_EOC_

our $switch = vol(19) . <<"_EOC_";
location /sd/ {
    rewrite ^ /tg/x.css last;
}
location /tg/ {
$static_types
    try_files \$uri \@app;
}
location \@app {
    proxy_pass http://127.0.0.1:$origin_port\$request_uri;
    proxy_set_header Accept-Encoding "";
}
_EOC_

our $auth = vol(20) . <<"_EOC_";
location /au/ {
    rewrite ^ /prot/x.css last;
}
location /prot/ {
$static_types
    set_real_ip_from 127.0.0.1;
    real_ip_header X-Client;
    allow 10.0.0.1;
    deny all;
}
_EOC_

our $error_named = vol(21) . <<"_EOC_";
location /ea/ {
    error_page 404 = \@app;
    return 404;
}
location \@app {
    proxy_pass http://127.0.0.1:$origin_port\$request_uri;
    proxy_set_header Accept-Encoding "";
}
_EOC_

our $disallow = vol(7) . "pagespeed_disallow /dis/;\n" . <<"_EOC_" . $fc_location;
location /dis/ {
    rewrite ^ /fc last;
}
_EOC_

no_shuffle();
log_level('warn');

BEGIN {
    system("bash t/seed-305.sh") == 0
        or die "Cache volume creation failed";
}

run_tests();

__DATA__

=== TEST 1: try_files fallback: each URL is stored under its own key
--- http_config eval: $::origin
--- config eval: $::try_files
--- pipelined_requests eval
["GET /t/foo.css", "GET /t/bar.css", "GET /t/bar.css", "GET /t/foo.css",
 "GET /t/foo.css?v=2"]
--- response_body eval
["origin:/t/foo.css", "origin:/t/bar.css", "origin:/t/bar.css",
 "origin:/t/foo.css", "origin:/t/foo.css?v=2"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: HIT",
 "X-PageSpeed: HIT", "X-PageSpeed: MISS"]
--- no_error_log
[error]


=== TEST 2: rewrite ... last: each URL is stored under its own key
--- http_config eval: $::origin
--- config eval: $::rewrite_last
--- pipelined_requests eval
["GET /r/foo.css", "GET /r/bar.css", "GET /r/bar.css", "GET /r/foo.css"]
--- response_body eval
["origin:/r/foo.css", "origin:/r/bar.css", "origin:/r/bar.css",
 "origin:/r/foo.css"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: HIT",
 "X-PageSpeed: HIT"]
--- no_error_log
[error]


=== TEST 3: error_page: a fallback answer is not cached
--- http_config eval: $::origin
--- config eval: $::error_page
--- pipelined_requests eval
["GET /e/foo.css", "GET /e/bar.css", "GET /e/bar.css", "GET /e/foo.css"]
--- response_body eval
["origin:/e/foo.css", "origin:/e/bar.css", "origin:/e/bar.css",
 "origin:/e/foo.css"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: MISS",
 "X-PageSpeed: MISS"]
--- no_error_log
[error]


=== TEST 4: rewrite ... break before proxy_pass with $request_uri
--- http_config eval: $::origin
--- config eval: $::rewrite_break
--- pipelined_requests eval
["GET /p/foo.css", "GET /p/bar.css", "GET /p/bar.css", "GET /p/foo.css"]
--- response_body eval
["origin:/p/foo.css", "origin:/p/bar.css", "origin:/p/bar.css",
 "origin:/p/foo.css"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: HIT",
 "X-PageSpeed: HIT"]
--- no_error_log
[error]


=== TEST 5: control: a static file is stored and served under its own path
--- http_config eval: $::origin
--- config eval: $::static
--- user_files
>>> s/app.css
a{color:red}
--- pipelined_requests eval
["GET /s/app.css", "GET /s/app.css"]
--- response_body eval
["a{color:red}\n", "a{color:red}\n"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: HIT"]
--- no_error_log
[error]


=== TEST 6: a response after X-Accel-Redirect is not cached
--- http_config eval: $::origin
--- config eval: $::accel
--- user_files
>>> protected/file.css
p{color:blue}
--- pipelined_requests eval
["GET /xa/a.css", "GET /xa/a.css"]
--- response_body eval
["p{color:blue}\n", "p{color:blue}\n"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS"]
--- no_error_log
[error]


=== TEST 7: a disallow pattern applies to the URL the client asked for
--- http_config eval: $::origin
--- config eval: $::disallow
--- pipelined_requests eval
["GET /dis/foo.css", "GET /dis/foo.css"]
--- response_body eval
["origin:/dis/foo.css", "origin:/dis/foo.css"]
--- response_headers eval
["!X-PageSpeed", "!X-PageSpeed"]
--- no_error_log
[error]


=== TEST 8: a rewrite by Accept-Language: each language gets its own entry
--- http_config eval: $::origin
--- config eval: $::language
--- pipelined_requests eval
["GET /l/x.css", "GET /l/x.css", "GET /l/x.css", "GET /l/x.css"]
--- more_headers eval
["Accept-Language: de", "", "", "Accept-Language: de-DE"]
--- response_body eval
["origin:/de/x.css", "origin:/en/x.css", "origin:/en/x.css",
 "origin:/de/x.css"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: HIT",
 "X-PageSpeed: HIT"]
--- no_error_log
[error]


=== TEST 9: a rewrite by a flag file: the maintenance answer is stored
--- init
open(my $fh, '>', '/tmp/test-ps-305-maint.flag') or die "flag: $!";
close($fh);
--- http_config eval: $::origin
--- config eval: $::maintenance
--- pipelined_requests eval
["GET /mt/x.css", "GET /mt/x.css"]
--- response_body eval
["origin:/maint/", "origin:/maint/"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: HIT"]
--- no_error_log
[error]


=== TEST 10: the flag removed: the URL is not served the maintenance answer
--- init
unlink('/tmp/test-ps-305-maint.flag');
--- http_config eval: $::origin
--- config eval: $::maintenance
--- pipelined_requests eval
["GET /mt/x.css", "GET /mt/x.css"]
--- response_body eval
["origin:/real/x.css", "origin:/real/x.css"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: HIT"]
--- no_error_log
[error]


=== TEST 11: a denied client's error_page answer is not served to an allowed one
--- http_config eval: $::origin
--- config eval: $::denied
--- user_files
>>> blocked.css
blocked
--- pipelined_requests eval
["GET /dn/x.css", "GET /dn/x.css", "GET /dn/x.css", "GET /dn/x.css"]
--- more_headers eval
["X-Client: 10.0.0.2", "X-Client: 10.0.0.1", "X-Client: 10.0.0.1",
 "X-Client: 10.0.0.2"]
--- response_body eval
["blocked\n", "origin:/dn/x.css", "origin:/dn/x.css", "blocked\n"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: HIT",
 "X-PageSpeed: MISS"]
--- no_error_log
[crit]
[alert]


=== TEST 12: $args set from a request header: each value gets its own entry
--- http_config eval: $::origin
--- config eval: $::set_args
--- pipelined_requests eval
["GET /sa/x.css", "GET /sa/x.css", "GET /sa/x.css", "GET /sa/x.css"]
--- more_headers eval
["X-Variant: a", "", "", "X-Variant: a"]
--- response_body eval
["origin:/sa/x.css?v=a", "origin:/sa/x.css", "origin:/sa/x.css",
 "origin:/sa/x.css?v=a"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: HIT",
 "X-PageSpeed: HIT"]
--- no_error_log
[error]


=== TEST 13: try_files picking a WebP file by Accept: the WebP answer is not stored
--- http_config eval: $::origin . $::maps
--- config eval: $::webp
--- user_files
>>> img/x.css
plain
>>> img/x.css.webp
webp
--- pipelined_requests eval
["GET /img/x.css", "GET /img/x.css", "GET /img/x.css", "GET /img/x.css",
 "GET /img/x.css.webp", "GET /img/x.css.webp"]
--- more_headers eval
["Accept: image/webp", "", "", "Accept: image/webp", "", ""]
--- response_body eval
["webp\n", "plain\n", "plain\n", "plain\n", "webp\n", "webp\n"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: HIT",
 "X-PageSpeed: HIT", "X-PageSpeed: MISS", "X-PageSpeed: HIT"]
--- no_error_log
[error]


=== TEST 14: a directory index is keyed under the index file, as before
--- http_config eval: $::origin
--- config eval: $::index_html
--- user_files
>>> ix/index.html
home
--- pipelined_requests eval
["GET /ix/", "GET /ix/index.html"]
--- response_body eval
["seeded", "seeded"]
--- response_headers eval
["X-PageSpeed: HIT", "X-PageSpeed: HIT"]
--- no_error_log
[error]


=== TEST 15: a directory index answered by an application: each URL its own entry
--- http_config eval: $::origin
--- config eval: $::index_php
--- user_files
>>> ip/index.php
unused
--- pipelined_requests eval
["GET /ip/", "GET /ip/?a=1", "GET /ip/", "GET /ip/?a=1", "GET /ip/index.php",
 "GET /ip/index.php"]
--- response_body eval
["origin:/ip/", "origin:/ip/?a=1", "origin:/ip/", "origin:/ip/?a=1",
 "origin:/ip/index.php", "origin:/ip/index.php"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: HIT",
 "X-PageSpeed: HIT", "X-PageSpeed: MISS", "X-PageSpeed: HIT"]
--- no_error_log
[error]


=== TEST 16: a single-page app fallback file is one entry for every URL
--- http_config eval: $::origin
--- config eval: $::spa
--- user_files
>>> spa/index.html
shell
--- pipelined_requests eval
["GET /spa/a/b", "GET /spa/c/d", "GET /spa/index.html"]
--- response_body eval
["shell\n", "shell\n", "shell\n"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: HIT", "X-PageSpeed: HIT"]
--- no_error_log
[error]


=== TEST 17: a rewrite by language to static files: each file its own entry
--- http_config eval: $::origin . $::maps
--- config eval: $::lang_static
--- user_files
>>> st/de/ls/x.css
de
>>> st/en/ls/x.css
en
--- pipelined_requests eval
["GET /ls/x.css", "GET /ls/x.css", "GET /ls/x.css", "GET /ls/x.css"]
--- more_headers eval
["Accept-Language: de", "", "", "Accept-Language: de"]
--- response_body eval
["de\n", "en\n", "en\n", "de\n"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: HIT",
 "X-PageSpeed: HIT"]
--- no_error_log
[error]


=== TEST 18: a rewrite by language to an application: each language its own entry
--- http_config eval: $::origin . $::maps
--- config eval: $::lang_static
--- pipelined_requests eval
["GET /lp/x.css", "GET /lp/x.css", "GET /lp/x.css", "GET /lp/x.css"]
--- more_headers eval
["Accept-Language: de", "", "", "Accept-Language: de"]
--- response_body eval
["origin:/px/de/lp/x.css", "origin:/px/en/lp/x.css", "origin:/px/en/lp/x.css",
 "origin:/px/de/lp/x.css"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: HIT",
 "X-PageSpeed: HIT"]
--- no_error_log
[error]


=== TEST 19: a static target with a raw '#' in its path is not cached
--- http_config eval: $::origin
--- config eval: $::raw_target
--- user_files
>>> files/a#b
hash
--- pipelined_requests eval
["GET /rq/x", "GET /rq/x"]
--- more_headers eval
["X-Name: a#b", "X-Name: a#b"]
--- response_body eval
["hash\n", "hash\n"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS"]
--- no_error_log
[error]


=== TEST 20: a static target that falls through to an application stores nothing under the target
--- http_config eval: $::origin
--- config eval: $::switch
--- pipelined_requests eval
["GET /sd/x.css", "GET /sd/x.css", "GET /tg/x.css", "GET /tg/x.css"]
--- response_body eval
["origin:/sd/x.css", "origin:/sd/x.css", "origin:/tg/x.css",
 "origin:/tg/x.css"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: HIT", "X-PageSpeed: MISS",
 "X-PageSpeed: HIT"]
--- no_error_log
[error]


=== TEST 21: an access rule on the target still applies to a stored entry
--- http_config eval: $::origin
--- config eval: $::auth
--- user_files
>>> prot/x.css
secret
--- pipelined_requests eval
["GET /au/x.css", "GET /au/x.css", "GET /au/x.css", "GET /prot/x.css"]
--- more_headers eval
["X-Client: 10.0.0.1", "X-Client: 10.0.0.1", "X-Client: 10.0.0.2",
 "X-Client: 10.0.0.2"]
--- error_code eval
[200, 200, 403, 403]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: HIT", "!X-PageSpeed", "!X-PageSpeed"]
--- no_error_log
[crit]
[alert]


=== TEST 22: error_page to a named location: not cached
--- http_config eval: $::origin
--- config eval: $::error_named
--- pipelined_requests eval
["GET /ea/x.css", "GET /ea/x.css"]
--- response_body eval
["origin:/ea/x.css", "origin:/ea/x.css"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS"]
--- no_error_log
[error]
