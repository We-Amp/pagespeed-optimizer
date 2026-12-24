# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 We-Amp B.V.

# When may a stored page answer a second visitor?  Only while a lifetime that
# its origin stated has not passed, or that the operator gave it
# (pagespeed_html_max_age), or after the origin confirmed it (304).
#
# The origin puts a new value in every body, so a response that is not the
# client's own is visible as X-PageSpeed: HIT, REVALIDATED or STALE.

use Test::Nginx::Socket 'no_plan';

no_shuffle();
log_level('warn');

BEGIN {
    system("bash t/seed-308.sh") == 0
        or die "Cache volume creation failed";
}

# A shared configuration with agent optimization on, so that a request for
# text/markdown may select a Markdown copy.
{
    open(my $sc, '<', 'src/worker/shared_config.h') or die "shared_config.h: $!";
    my ($gen) = map { /kCacheDirGeneration\s*=\s*(\d+)\s*;/ ? $1 : () } <$sc>;
    close($sc);
    die "kCacheDirGeneration not found" unless $gen;
    open(my $fh, '>', '/tmp/pspage-308/pagespeed-shared.conf') or die $!;
    print $fh "version=1\ncache_dir_generation=$gen\n"
        . "socket_path=/tmp/pspage-308/absent.sock\n"
        . "agent_optimize_entitled=true\n";
    close($fh);
}

# config(TEST, ORIGIN HEADERS, MODULE DIRECTIVES, HEAD, BODY, ORIGIN CODE)
sub config {
    my ($name, $headers, $directives, $head, $body, $code) = @_;
    $directives //= '';
    $head //= '';
    $body //= '';
    $code //= '';
    return <<"_EOC_";
server_name localhost;
pagespeed on;
pagespeed_cache_path /tmp/pspage-308/cache.vol;
$directives
location /origin {
    pagespeed off;
    default_type text/html;
    $headers
    $code
    return 200 "<html><head>$head</head><body>own \${request_id}$body</body></html>";
}
location /$name {
    proxy_pass http://127.0.0.1:\$server_port/origin;
    proxy_set_header Accept-Encoding "";
}
_EOC_
}

our $nonce = q{<meta http-equiv='Content-Security-Policy' content='script-src &#39;nonce-abc&#39;'>};
our $token = q{<form method='post'><input type='hidden' name='csrfmiddlewaretoken' value='a'></form>};

run_tests();

__DATA__

=== TEST 1: no lifetime and no validator: never stored
--- config eval: main::config('t1', '')
--- request eval
["GET /t1", "GET /t1", "GET /t1"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: MISS"]
--- response_body_like eval
[qr/own/, qr/own/, qr/own/]


=== TEST 2: no lifetime, with an ETag: used after the origin confirmed it
--- config eval: main::config('t2', q{add_header ETag '"v1"';}, '', '', '', 'if ($http_if_none_match) { return 304; }')
--- request eval
["GET /t2", "GET /t2", "GET /t2"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: REVALIDATED\nCache-Control: no-cache", "X-PageSpeed: REVALIDATED\nCache-Control: no-cache"]
--- response_body_like eval
[qr/own/, qr/own/, qr/own/]


=== TEST 3: no lifetime, with Last-Modified: used after the origin confirmed it
--- config eval: main::config('t3', q{add_header Last-Modified 'Mon, 01 Jun 2026 10:00:00 GMT'; if_modified_since off;}, '', '', '', 'if ($http_if_modified_since) { return 304; }')
--- request eval
["GET /t3", "GET /t3"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: REVALIDATED"]
--- response_body_like eval
[qr/own/, qr/own/]


=== TEST 4: an ETag that changes with every response
--- config eval: main::config('t4', q{add_header ETag '"$request_id"';})
--- request eval
["GET /t4", "GET /t4", "GET /t4", "GET /t4", "GET /t4"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: MISS"]
--- response_body_like eval
[qr/own/, qr/own/, qr/own/, qr/own/, qr/own/]


=== TEST 5: no lifetime, origin fails: the error is passed on
--- config eval: main::config('t5', q{add_header ETag '"v1"';}, '', '', '', 'if ($http_if_none_match) { return 502; }')
--- request eval
["GET /t5", "GET /t5"]
--- response_headers eval
["X-PageSpeed: MISS", "!X-PageSpeed"]
--- response_body_like eval
[qr/own/, qr/502/]
--- error_code eval
[200, 502]


=== TEST 6: max-age=0, origin fails: the error is passed on
--- config eval: main::config('t6', q{add_header ETag '"v1"'; add_header Cache-Control max-age=0;}, '', '', '', 'if ($http_if_none_match) { return 502; }')
--- request eval
["GET /t6", "GET /t6"]
--- response_headers eval
["X-PageSpeed: MISS", "!X-PageSpeed"]
--- response_body_like eval
[qr/own/, qr/502/]
--- error_code eval
[200, 502]


=== TEST 7: Expires in the past, origin fails: the error is passed on
--- config eval: main::config('t7', q{add_header ETag '"v1"'; add_header Expires 'Thu, 01 Jan 1998 00:00:00 GMT';}, '', '', '', 'if ($http_if_none_match) { return 502; }')
--- request eval
["GET /t7", "GET /t7"]
--- response_headers eval
["X-PageSpeed: MISS", "!X-PageSpeed"]
--- response_body_like eval
[qr/own/, qr/502/]
--- error_code eval
[200, 502]


=== TEST 8: Expires: 0, origin fails: the error is passed on
--- config eval: main::config('t8', q{add_header ETag '"v1"'; add_header Expires 0;}, '', '', '', 'if ($http_if_none_match) { return 502; }')
--- request eval
["GET /t8", "GET /t8"]
--- response_headers eval
["X-PageSpeed: MISS", "!X-PageSpeed"]
--- response_body_like eval
[qr/own/, qr/502/]
--- error_code eval
[200, 502]


=== TEST 9: the operator default does not replace a stated lifetime: Expires: 0
--- config eval: main::config('t9', 'add_header Expires 0;', 'pagespeed_html_max_age 60;')
--- request eval
["GET /t9", "GET /t9"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS"]
--- response_body_like eval
[qr/own/, qr/own/]


=== TEST 10: the operator default does not replace a stated lifetime: Expires: -1
--- config eval: main::config('t10', 'add_header Expires -1;', 'pagespeed_html_max_age 60;')
--- request eval
["GET /t10", "GET /t10"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS"]
--- response_body_like eval
[qr/own/, qr/own/]


=== TEST 11: the operator default does not replace no-cache
--- config eval: main::config('t11', 'add_header Cache-Control no-cache;', 'pagespeed_html_max_age 60;')
--- request eval
["GET /t11", "GET /t11"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS"]
--- response_body_like eval
[qr/own/, qr/own/]


=== TEST 12: Pragma: no-cache without Cache-Control is no-cache
--- config eval: main::config('t12', 'add_header Pragma no-cache;', 'pagespeed_html_max_age 60;')
--- request eval
["GET /t12", "GET /t12"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS"]
--- response_body_like eval
[qr/own/, qr/own/]


=== TEST 13: operator default: stored and used
--- config eval: main::config('t13', '', 'pagespeed_html_max_age 60;')
--- request eval
["GET /t13", "GET /t13"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: HIT"]
--- response_body_like eval
[qr/own/, qr/own/]


=== TEST 14: operator default: a reload asks the origin
--- config eval: main::config('t14', '', 'pagespeed_html_max_age 60;')
--- request eval
["GET /t14", "GET /t14", "GET /t14"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: HIT"]
--- response_body_like eval
[qr/own/, qr/own/, qr/own/]
--- more_headers eval
["", "Cache-Control: no-cache", ""]


=== TEST 15: operator default: not for a request with a cookie
--- config eval: main::config('t15', '', 'pagespeed_html_max_age 60;')
--- request eval
["GET /t15", "GET /t15", "GET /t15"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: MISS"]
--- response_body_like eval
[qr/own/, qr/own/, qr/own/]
--- more_headers eval
["Cookie: a=b", "", "Cookie: a=b"]


=== TEST 16: operator default: a page with a form token is not stored
--- config eval: main::config('t16', '', 'pagespeed_html_max_age 60;', '', $::token)
--- request eval
["GET /t16", "GET /t16"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS"]
--- response_body_like eval
[qr/own/, qr/own/]


=== TEST 17: a stated lifetime: a page with a form token is stored
--- config eval: main::config('t17', 'add_header Cache-Control max-age=60;', '', '', $::token)
--- request eval
["GET /t17", "GET /t17"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: HIT"]
--- response_body_like eval
[qr/own/, qr/own/]


=== TEST 18: operator default: a page with a nonce policy in a meta is not stored
--- config eval: main::config('t18', '', 'pagespeed_html_max_age 60;', $::nonce)
--- request eval
["GET /t18", "GET /t18"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS"]
--- response_body_like eval
[qr/own/, qr/own/]


=== TEST 19: a stated lifetime: a page with a nonce policy in a meta is not stored
--- config eval: main::config('t19', 'add_header Cache-Control "public, max-age=60";', '', $::nonce)
--- request eval
["GET /t19", "GET /t19"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS"]
--- response_body_like eval
[qr/own/, qr/own/]


=== TEST 20: an ETag: a page with a nonce policy in a meta is not stored
--- config eval: main::config('t20', q{add_header ETag '"v1"';}, '', $::nonce, '', 'if ($http_if_none_match) { return 304; }')
--- request eval
["GET /t20", "GET /t20"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS"]
--- response_body_like eval
[qr/own/, qr/own/]


=== TEST 21: a stated lifetime: stored and used
--- config eval: main::config('t21', 'add_header Cache-Control max-age=60;')
--- request eval
["GET /t21", "GET /t21"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: HIT"]
--- response_body_like eval
[qr/own/, qr/own/]


=== TEST 22: Expires in the future: stored and used
--- config eval: main::config('t22', 'expires 60s;')
--- request eval
["GET /t22", "GET /t22"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: HIT"]
--- response_body_like eval
[qr/own/, qr/own/]


=== TEST 23: pagespeed_conditional_revalidation off: no lifetime means never stored
--- config eval: main::config('t23', q{add_header ETag '"v1"';}, 'pagespeed_conditional_revalidation off;')
--- request eval
["GET /t23", "GET /t23"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS"]
--- response_body_like eval
[qr/own/, qr/own/]


=== TEST 24: HEAD gets the decision of GET
--- config eval: main::config('t24', '')
--- request eval
["HEAD /t24", "GET /t24", "HEAD /t24"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: MISS"]


=== TEST 25: an entry of an earlier version without a lifetime is not used
--- config eval: main::config('old/plain', '')
--- request
GET /old/plain
--- response_headers
X-PageSpeed: MISS
--- response_body_like: own


=== TEST 26: an entry that is private is not used, also not after a 304
--- config eval: main::config('old/private', q{add_header ETag '"v1"';}, '', '', '', 'if ($http_if_none_match) { return 304; }')
--- request
GET /old/private
--- response_headers
X-PageSpeed: MISS
--- response_body_like: own


=== TEST 27: the Markdown copy of a page without a lifetime is not used
--- config eval: main::config('old/md', '')
--- request
GET /old/md
--- more_headers
Accept: text/markdown
--- response_headers
X-PageSpeed: MISS
--- response_body_like: own


=== TEST 28: the Markdown copy of a no-cache page is not used
--- config eval: main::config('old/md-nocache', '')
--- request
GET /old/md-nocache
--- more_headers
Accept: text/markdown
--- response_headers
X-PageSpeed: MISS
--- response_body_like: own


=== TEST 29: no Early Hints from a page without a lifetime
--- config eval: main::config('old/hints', '')
--- raw_request eval
"GET /old/hints HTTP/1.1\r
Host: localhost\r
Accept: text/html\r
Connection: close\r
\r
"
--- raw_response_headers_unlike: ^HTTP/1\.1 103
--- response_body_like: own


=== TEST 30: the Markdown copy of a fresh page is used
--- config eval: main::config('old/md-fresh', '')
--- request
GET /old/md-fresh
--- more_headers
Accept: text/markdown
--- response_headers
X-PageSpeed: HIT
--- response_body_like: ^# markdown


=== TEST 31: the log says why pages are not optimized
--- config eval: main::config('t31', '')
--- request
GET /t31
--- response_headers
X-PageSpeed: MISS
--- grep_error_log eval: qr/are passed on without optimization/
--- grep_error_log_out
are passed on without optimization


=== TEST 32: an expired entry goes when its refresh may not be stored
--- config eval: main::config('old/expired', '')
--- request eval
["GET /old/expired", "GET /old/expired", "GET /old/expired"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: MISS"]
--- response_body_like eval
[qr/own/, qr/own/, qr/own/]


=== TEST 33: a stored page made for one response is not used after a 304
--- config eval: main::config('old/nonce', q{add_header ETag '"v1"';}, '', '', '', 'if ($http_if_none_match) { return 304; }')
--- request eval
["GET /old/nonce", "GET /old/nonce"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: REVALIDATED"]
--- response_body_like eval
[qr/own/, qr/own/]


=== TEST 34: Expires in a 304 counts
--- config eval: main::config('t34', q{add_header ETag '"v1"';}, 'pagespeed_html_max_age 60;', '', '', q[if ($http_if_none_match) { add_header ETag '"v1"'; add_header Expires 'Thu, 01 Jan 1998 00:00:00 GMT'; return 304; }])
--- request eval
["GET /t34", "GET /t34", "GET /t34"]
--- more_headers eval
["", "Cache-Control: no-cache", ""]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: REVALIDATED", "X-PageSpeed: REVALIDATED"]


=== TEST 35: a page with a lifetime that changes at each reload is still stored
--- config eval: main::config('t35', q{add_header ETag '"$request_id"'; add_header Cache-Control max-age=60;}, '', '', 'n=$http_x_n.')
--- request eval
["GET /t35", "GET /t35", "GET /t35", "GET /t35", "GET /t35"]
--- more_headers eval
["X-N: 1", "X-N: 2\nCache-Control: no-cache", "X-N: 3\nCache-Control: no-cache", "X-N: 4\nCache-Control: no-cache", "X-N: 5"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: HIT"]
--- response_body_like eval
[qr/n=1\./, qr/n=2\./, qr/n=3\./, qr/n=4\./, qr/n=4\./]


=== TEST 36: operator default: not for a request with credentials
--- config eval: main::config('t36', '', 'pagespeed_html_max_age 60;')
--- request eval
["GET /t36", "GET /t36", "GET /t36"]
--- more_headers eval
["", "Authorization: Bearer a", ""]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: HIT"]


=== TEST 37: a page that varies on the language is not stored
--- config eval: main::config('t37', 'add_header Cache-Control max-age=60; add_header Vary Accept-Language;')
--- request eval
["GET /t37", "GET /t37"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS"]


=== TEST 38: Pragma in a 304 counts
The new header line drops the entry, so the next request stores it again.
--- config eval: main::config('t38', q{add_header ETag '"v1"';}, 'pagespeed_html_max_age 60;', '', '', q[if ($http_if_none_match) { add_header ETag '"v1"'; add_header Pragma no-cache; return 304; }])
--- request eval
["GET /t38", "GET /t38", "GET /t38"]
--- more_headers eval
["", "Cache-Control: no-cache", ""]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: REVALIDATED", "X-PageSpeed: MISS"]


=== TEST 39: a reload of a fresh page whose answer may not be stored leaves the page
--- config eval: main::config('t39', q{add_header ETag '"v1"'; add_header Cache-Control max-age=60;}, '', '', '', q[if ($http_if_none_match) { add_header Set-Cookie a=b; add_header Cache-Control max-age=60; return 200 "<html><body>own reload</body></html>"; }])
--- request eval
["GET /t39", "GET /t39", "GET /t39"]
--- more_headers eval
["", "Cache-Control: no-cache", ""]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: HIT"]
--- response_body_like eval
[qr/own/, qr/own reload/, qr/own [0-9a-f]{32}/]


=== TEST 40: a fresh page goes when a reload is answered with private
--- config eval: main::config('t40', q{add_header ETag '"v1"'; add_header Cache-Control max-age=60;}, '', '', '', q[if ($http_cache_control) { add_header Cache-Control private; return 200 "<html><body>own reload</body></html>"; }])
--- request eval
["GET /t40", "GET /t40", "GET /t40"]
--- more_headers eval
["", "Cache-Control: no-cache", ""]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: MISS"]
--- response_body_like eval
[qr/own/, qr/own reload/, qr/own [0-9a-f]{32}/]


=== TEST 41: the same for a page without a validator
--- config eval: main::config('t41', q{add_header Cache-Control max-age=60;}, '', '', '', q[if ($http_cache_control) { add_header Cache-Control private; return 200 "<html><body>own reload</body></html>"; }])
--- request eval
["GET /t41", "GET /t41", "GET /t41"]
--- more_headers eval
["", "Cache-Control: no-cache", ""]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: MISS"]
--- response_body_like eval
[qr/own/, qr/own reload/, qr/own [0-9a-f]{32}/]


=== TEST 42: the same for no-store
--- config eval: main::config('t42', q{add_header ETag '"v1"'; add_header Cache-Control max-age=60;}, '', '', '', q[if ($http_cache_control) { add_header Cache-Control no-store; return 200 "<html><body>own reload</body></html>"; }])
--- request eval
["GET /t42", "GET /t42", "GET /t42"]
--- more_headers eval
["", "Cache-Control: no-cache", ""]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: MISS"]
--- response_body_like eval
[qr/own/, qr/own reload/, qr/own [0-9a-f]{32}/]


=== TEST 43: a fresh page stays when a reload is answered without a lifetime
--- config eval: main::config('t43', q{add_header ETag '"v1"'; add_header Cache-Control max-age=60;}, '', '', '', q[if ($http_cache_control) { add_header X-Reload 1; return 200 "<html><body>own reload</body></html>"; }])
--- request eval
["GET /t43", "GET /t43", "GET /t43"]
--- more_headers eval
["", "Cache-Control: no-cache", ""]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: HIT"]
--- response_body_like eval
[qr/own/, qr/own reload/, qr/own [0-9a-f]{32}/]


=== TEST 44: a fresh page stays when a reload with a cookie is answered with private
--- config eval: main::config('t44', q{add_header ETag '"v1"'; add_header Cache-Control max-age=60;}, '', '', '', q[if ($http_cache_control) { add_header Cache-Control private; return 200 "<html><body>own reload</body></html>"; }])
--- request eval
["GET /t44", "GET /t44", "GET /t44"]
--- more_headers eval
["", "Cache-Control: no-cache\nCookie: user=ann", ""]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: HIT"]
--- response_body_like eval
[qr/own/, qr/own reload/, qr/own [0-9a-f]{32}/]


=== TEST 45: a fresh page stays when a reload with credentials is answered with private
--- config eval: main::config('t45', q{add_header ETag '"v1"'; add_header Cache-Control max-age=60;}, '', '', '', q[if ($http_cache_control) { add_header Cache-Control private; return 200 "<html><body>own reload</body></html>"; }])
--- request eval
["GET /t45", "GET /t45", "GET /t45"]
--- more_headers eval
["", "Cache-Control: no-cache\nAuthorization: Bearer a", ""]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: HIT"]
--- response_body_like eval
[qr/own/, qr/own reload/, qr/own [0-9a-f]{32}/]
