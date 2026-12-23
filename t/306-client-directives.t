# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 We-Amp B.V.

# pagespeed_ignore_client_directives and the two older directives that each
# change one of its words; and a request's no-store, which no setting changes.
#
# Every test asks for a page and a stylesheet that are stored and fresh
# (t/seed-306.sh), with a reload request.  "stored" is the copy from the cache,
# "origin" the answer of the origin.  Each test has URLs of its own, because a
# reload replaces what is stored.

use Test::Nginx::Socket 'no_plan';

no_shuffle();
no_root_location();
log_level('warn');

BEGIN {
    system("bash t/seed-306.sh") == 0
        or die "Cache seeding failed";
}

# The server block, with $server at its level and $location in the location
# the requests reach.
sub server_block {
    my ($server, $location) = @_;
    return <<"_EOC_";
pagespeed on;
pagespeed_cache_path /tmp/test-ps-306.vol;
$server
location /origin/page {
    pagespeed off;
    default_type text/html;
    add_header Cache-Control "public, max-age=600";
    return 200 "origin";
}
location /origin/ {
    pagespeed off;
    default_type text/css;
    add_header Cache-Control "public, max-age=600";
    return 200 "origin";
}
# Expired as soon as it is stored; a 304 makes it fresh for ten minutes.
location /origin/old {
    pagespeed off;
    default_type text/css;
    add_header ETag '"v1"';
    if (\$http_if_none_match) {
        add_header Cache-Control "public, max-age=600";
        return 304;
    }
    add_header Cache-Control "public, max-age=0";
    return 200 "origin";
}
location / {
    $location
    proxy_pass http://127.0.0.1:\$server_port/origin\$uri;
    proxy_set_header Accept-Encoding "";
}
_EOC_
}

# What the configuration check says about directives at three levels.
sub config_check {
    my ($http, $server, $location) = @_;
    my $dir = "/tmp/test-ps-306-conf";
    system("mkdir -p $dir/logs") == 0 or die "mkdir failed";
    open(my $fh, '>', "$dir/nginx.conf") or die $!;
    print $fh "load_module $_;\n"
        for split(/\s+/, $ENV{TEST_NGINX_LOAD_MODULES} // '');
    print $fh <<"_EOC_";
error_log stderr notice;
pid $dir/nginx.pid;
events {}
http {
    access_log off;
    $http
    server {
        listen 127.0.0.1:1;
        $server
        location / { $location }
        location /second/ { }
    }
}
_EOC_
    close($fh);
    my $nginx = $ENV{TEST_NGINX_BINARY} || 'nginx';
    return scalar `$nginx -e stderr -t -p $dir -c $dir/nginx.conf 2>&1`;
}

my $list = 'pagespeed_ignore_client_directives';
my $says_same_level = qr/is set at the same level as pagespeed_force_refresh/;
my $says_no_effect = qr/leaving the word out has no effect/;

my $out = config_check("$list all;", "$list 'Reload-HTML, no-transform';",
                       "pagespeed_force_refresh on;");
like($out, qr/test is successful/, 'a list at one level, an old name below it');
unlike($out, $says_same_level, 'levels that differ are no conflict');
unlike($out, $says_no_effect, 'no-transform is on every list');

$out = config_check('', "$list all; pagespeed_force_refresh off;", '');
like($out, qr/test is successful/, 'both names at one level');
like($out, $says_same_level, 'the log says that the new name wins');

$out = config_check("$list all; pagespeed_force_refresh_html on;", '', '');
is(scalar(() = $out =~ /$says_same_level/g), 1, 'said once for the http level');

$out = config_check("$list none;", "$list reload-html;", "$list none;");
like($out, qr/test is successful/, 'lists without no-transform');
is(scalar(() = $out =~ /$says_no_effect/g), 1, 'the note comes once');

for my $bad ('reload', '""', 'none,all', '"reload-html,"') {
    $out = config_check('', "$list $bad;", '');
    like($out, qr/\[emerg\].*$list: /, "$bad is refused");
}
$out = config_check('', "$list all; $list none;", '');
like($out, qr/"$list" directive is duplicate/, 'one list per level');

run_tests();

__DATA__

=== TEST 1: by default a reload refreshes a page and not a file
--- config eval: main::server_block('', '')
--- request eval
["GET /page-1", "GET /file-1"]
--- more_headers
Cache-Control: no-cache
--- response_body chomp eval
["origin", "stored"]
--- no_error_log
[error]


=== TEST 2: all: both are served from the cache
--- config eval: main::server_block('pagespeed_ignore_client_directives all;', '')
--- request eval
["GET /page-2", "GET /file-2"]
--- more_headers
Cache-Control: no-cache
--- response_body chomp eval
["stored", "stored"]
--- no_error_log
[error]


=== TEST 3: none: both are refreshed
--- config eval: main::server_block('pagespeed_ignore_client_directives none;', '')
--- request eval
["GET /page-3", "GET /file-3"]
--- more_headers
Cache-Control: no-cache
--- response_body chomp eval
["origin", "origin"]
--- no_error_log
[error]


=== TEST 4: a list at the http level reaches the location
--- http_config
pagespeed_ignore_client_directives reload-html,no-transform;
--- config eval: main::server_block('', '')
--- request eval
["GET /page-4", "GET /file-4"]
--- more_headers
Cache-Control: no-cache
--- response_body chomp eval
["stored", "origin"]
--- no_error_log
[error]


=== TEST 5: the location's list replaces the server's
--- config eval: main::server_block('pagespeed_ignore_client_directives all;', 'pagespeed_ignore_client_directives reload-files,no-transform;')
--- request eval
["GET /page-5", "GET /file-5"]
--- more_headers
Cache-Control: no-cache
--- response_body chomp eval
["origin", "stored"]
--- no_error_log
[error]


=== TEST 6: pagespeed_force_refresh on takes only reload-files off the list
--- config eval: main::server_block('pagespeed_ignore_client_directives all;', 'pagespeed_force_refresh on;')
--- request eval
["GET /page-6", "GET /file-6"]
--- more_headers
Cache-Control: no-cache
--- response_body chomp eval
["stored", "origin"]
--- no_error_log
[error]


=== TEST 7: the older directives alone work as before
--- config eval: main::server_block('pagespeed_force_refresh_html off; pagespeed_force_refresh on;', '')
--- request eval
["GET /page-7", "GET /file-7"]
--- more_headers
Cache-Control: no-cache
--- response_body chomp eval
["stored", "origin"]
--- no_error_log
[error]


=== TEST 8: both names at one level: the list wins
--- config eval: main::server_block('pagespeed_ignore_client_directives all; pagespeed_force_refresh_html on; pagespeed_force_refresh on;', '')
--- request eval
["GET /page-8", "GET /file-8"]
--- more_headers
Cache-Control: no-cache
--- response_body chomp eval
["stored", "stored"]
--- no_error_log
[error]


=== TEST 9: max-age=0, a second Cache-Control line and Pragma are reloads too
--- config eval: main::server_block('', '')
--- request eval
["GET /page-9", "GET /page-10", "GET /page-11", "GET /page-12"]
--- more_headers eval
["Cache-Control: max-age=0",
 "Cache-Control: no-transform\r\nCache-Control: no-cache",
 "Pragma: no-cache",
 "Cache-Control: max-age=60\r\nPragma: no-cache"]
--- response_body chomp eval
["origin", "origin", "origin", "stored"]
--- no_error_log
[error]


=== TEST 10: a request's no-store: the response is not stored
The third request stores, as the control: the fourth is served from the cache.
--- config eval: main::server_block('pagespeed_ignore_client_directives all;', '')
--- request eval
["GET /new.css", "GET /new.css", "GET /new.css", "GET /new.css"]
--- more_headers eval
["Cache-Control: no-store", "Cache-Control: max-age=0, no-store", "", ""]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: MISS", "X-PageSpeed: MISS",
 "X-PageSpeed: HIT"]
--- no_error_log
[error]


=== TEST 11: a request's no-store may be answered from what is stored
--- config eval: main::server_block('', '')
--- request
GET /file-13
--- more_headers
Cache-Control: no-store
--- response_body chomp
stored
--- response_headers
X-PageSpeed: HIT
--- no_error_log
[error]


=== TEST 12: a request's no-store does not extend an expired entry
The first request stores it. The third has to ask the origin again, the fourth
does not.
--- config eval: main::server_block('', '')
--- request eval
["GET /old.css", "GET /old.css", "GET /old.css", "GET /old.css"]
--- more_headers eval
["", "Cache-Control: no-store", "", ""]
--- response_body chomp eval
["origin", "origin", "origin", "origin"]
--- response_headers eval
["X-PageSpeed: MISS", "X-PageSpeed: REVALIDATED", "X-PageSpeed: REVALIDATED",
 "X-PageSpeed: HIT"]
--- no_error_log
[error]
