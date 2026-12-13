# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

use Test::Nginx::Socket 'no_plan';

# Which hostnames a server block vouches for, and the pagespeed_vouch_hosts
# list that adds names to a block.
#
# A regular-expression server name and a trailing-wildcard server name
# ("www.wild.*") never vouch: both match names under domains the operator
# does not control.  A block whose names are all of that kind vouches for
# nothing (and the module says so at startup, naming pagespeed_vouch_hosts)
# until it lists the hostnames it stands behind with pagespeed_vouch_hosts.
# Under a hostname the block does not vouch for:
#
#   - /llms.txt comes from the origin, and the stored Markdown copy is not
#     served (the page is served as to any other client)
#   - while agent optimization is on, an HTML response is served and stored
#     but not sent to the worker
#   - a stylesheet not recorded from an anonymous request is not inlined or
#     flattened, even with agent optimization off
#
# The blocks under test listen on their own ports (http_config); the
# Test::Nginx block reaches each through /via-<block>/ with the Host header
# the test puts in X-Test-Host.  The prologue plays the optimizer: a shared
# config with both agent options on and a notify socket that nothing listens
# on, so every attempted notification logs "failed to notify worker".
# t/seed-115.sh stores an index and a Markdown copy under each hostname used.

use File::Path qw(make_path);

open(my $sc, '<', 'src/worker/shared_config.h') or die "shared_config.h: $!";
our $gen;
while (<$sc>) {
    if (/kCacheDirGeneration\s*=\s*(\d+)\s*;/) {
        $gen = $1;
        last;
    }
}
close($sc);
die "kCacheDirGeneration not found" unless $gen;

our $port = $ENV{TEST_NGINX_SERVER_PORT} || $ENV{TEST_NGINX_PORT} || 1984;
our $p_regex = $port + 41;
our $p_list = $port + 42;
our $p_exact = $port + 43;
our $p_catchall = $port + 44;
our $p_trailing = $port + 45;
our $other_port = $p_list == 65000 ? 65001 : 65000;

BEGIN {
    system("bash t/seed-115.sh") == 0
        or die "Cache seeding failed";
}

{
    my $dir = "/tmp/psvouch-115";
    make_path($dir);
    open(my $fh, '>', "$dir/pagespeed-shared.conf") or die $!;
    print $fh "version=1\ncache_dir_generation=$gen\n"
        . "socket_path=$dir/absent.sock\n"
        . "agent_optimize_entitled=true\n"
        . "agent_optimize_llms_txt_enabled=true\n";
    close($fh);
    open(my $hf, '>', "$dir/pagespeed-hosts.conf") or die $!;
    close($hf);
}

sub block {
    my ($p, $names, $extra) = @_;
    return <<"_EOB_";
server {
    listen 127.0.0.1:$p;
    server_name $names;
    pagespeed on;
    pagespeed_cache_path /tmp/psvouch-115/cache.vol;
    $extra
    location = /llms.txt {
        proxy_pass http://127.0.0.1:$p/llms-origin;
    }
    location /llms-origin {
        pagespeed off;
        return 404 "origin";
    }
    location = /md {
        proxy_pass http://127.0.0.1:$p/md-origin;
        proxy_set_header Accept-Encoding "";
    }
    location /md-origin {
        pagespeed off;
        default_type text/html;
        add_header Cache-Control "no-store";
        return 200 "from origin";
    }
    location /origin {
        pagespeed off;
        default_type text/html;
        add_header Cache-Control "public, max-age=600";
        return 200 "<html><head><title>t</title></head><body>page</body></html>";
    }
    location /page {
        proxy_pass http://127.0.0.1:$p/origin;
        proxy_set_header Accept-Encoding "";
    }
}
_EOB_
}

our $regex = '~^www\.wild\.';
our $http_config = block($p_regex, $regex, '')
    . block($p_list, $regex, 'pagespeed_vouch_hosts *.wild.test;')
    . block($p_exact, "exact.test $regex", '')
    . block($p_catchall, '_', '')
    . block($p_trailing, 'www.wild.*', '');

our $config = '';
for my $b (['regex', $p_regex], ['list', $p_list], ['exact', $p_exact],
           ['catchall', $p_catchall], ['trailing', $p_trailing]) {
    my ($name, $p) = @$b;
    $config .= <<"_EOC_";
location /via-$name/ {
    proxy_pass http://127.0.0.1:$p/;
    proxy_set_header Host \$http_x_test_host;
}
_EOC_
}

# A configuration whose only difference is one pagespeed_vouch_hosts line in
# a block of its own.
sub refused_config {
    my ($entry) = @_;
    return block($p_list, $regex, "pagespeed_vouch_hosts $entry;");
}

our $page = "<html><head><title>t</title></head><body>page</body></html>";

no_shuffle();
log_level('warn');
run_tests();

__DATA__

=== TEST 1: a regex-only block gets /llms.txt from the origin
--- http_config eval: $::http_config
--- config eval: $::config
--- more_headers
X-Test-Host: www.wild.test
--- request
GET /via-regex/llms.txt
--- response_body chomp
origin
--- error_code: 404


=== TEST 2: a regex-only block does not serve the stored Markdown copy
The agent gets the page as any client does (here the stored HTML), not the
Markdown copy stored under the hostname.
--- http_config eval: $::http_config
--- config eval: $::config
--- more_headers
X-Test-Host: www.wild.test
Accept: text/markdown
--- request
GET /via-regex/md
--- response_body chomp
<html><body>page</body></html>
--- response_body_unlike: markdown


=== TEST 3: a regex-only block serves HTML but does not send it to the worker
--- http_config eval: $::http_config
--- config eval: $::config
--- more_headers
X-Test-Host: www.wild.test
--- request
GET /via-regex/page-r1.html
--- response_body eval: $::page
--- error_code: 200
--- no_error_log
failed to notify worker


=== TEST 4: startup warns about each block whose names cannot vouch, naming the directive
The regex-only and the trailing-wildcard block warn; the block with a
pagespeed_vouch_hosts list, the block with an exact name and the catch-all
block do not.
--- http_config eval: $::http_config
--- config eval: $::config
--- more_headers
X-Test-Host: www.wild.test
--- request
GET /via-regex/llms.txt
--- error_code: 404
--- grep_error_log eval: qr/server block "[^"]*" has only regex or trailing-wildcard server_names; no host is vouched, so it gets no agent optimization, and stylesheets not recorded from an anonymous request are not inlined or flattened\. List the hostnames to vouch with pagespeed_vouch_hosts/
--- grep_error_log_out eval
[qr/^server block "~\^www\\\.wild\\\." has only regex.*pagespeed_vouch_hosts\nserver block "www\.wild\.\*" has only regex.*pagespeed_vouch_hosts\n$/s]
--- error_log
pagespeed_vouch_hosts


=== TEST 5: a listed wildcard gets the stored index
--- http_config eval: $::http_config
--- config eval: $::config
--- more_headers
X-Test-Host: www.wild.test
--- request
GET /via-list/llms.txt
--- response_body chomp
# index for www.wild.test
--- error_code: 200


=== TEST 6: a listed wildcard gets the stored Markdown copy
--- http_config eval: $::http_config
--- config eval: $::config
--- more_headers
X-Test-Host: www.wild.test
Accept: text/markdown
--- request
GET /via-list/md
--- response_body chomp
# markdown for www.wild.test


=== TEST 7: HTML under a listed name is sent to the worker
--- http_config eval: $::http_config
--- config eval: $::config
--- more_headers
X-Test-Host: www.wild.test
--- request
GET /via-list/page-l1.html
--- response_body eval: $::page
--- error_code: 200
--- error_log
failed to notify worker


=== TEST 8: a host the regex matches but the list does not is not vouched
--- http_config eval: $::http_config
--- config eval: $::config
--- more_headers
X-Test-Host: www.wild.other.test
--- request
GET /via-list/llms.txt
--- response_body chomp
origin
--- error_code: 404


=== TEST 9: HTML under a host the regex matches but the list does not is not sent
--- http_config eval: $::http_config
--- config eval: $::config
--- more_headers
X-Test-Host: www.wild.other.test
--- request
GET /via-list/page-l2.html
--- response_body eval: $::page
--- error_code: 200
--- no_error_log
failed to notify worker


=== TEST 10: a listed name with the block's own port gets the stored index
--- http_config eval: $::http_config
--- config eval: $::config
--- more_headers eval
"X-Test-Host: www.wild.test:$::p_list"
--- request
GET /via-list/llms.txt
--- response_body eval
"# index for www.wild.test:$::p_list"
--- error_code: 200


=== TEST 11: a listed name with another port goes to the origin
--- http_config eval: $::http_config
--- config eval: $::config
--- more_headers eval
"X-Test-Host: www.wild.test:$::other_port"
--- request
GET /via-list/llms.txt
--- response_body chomp
origin
--- error_code: 404


=== TEST 12: an exact name beside a regex vouches
--- http_config eval: $::http_config
--- config eval: $::config
--- more_headers
X-Test-Host: exact.test
--- request
GET /via-exact/llms.txt
--- response_body chomp
# index for exact.test
--- error_code: 200


=== TEST 13: the regex beside an exact name does not vouch
--- http_config eval: $::http_config
--- config eval: $::config
--- more_headers
X-Test-Host: www.wild.test
--- request
GET /via-exact/llms.txt
--- response_body chomp
origin
--- error_code: 404


=== TEST 14: a list in one block does not vouch in another
The regex-only block shares the regex with the listing block and lists
nothing: www.wild.test, listed next door, is not vouched here.
--- http_config eval: $::http_config
--- config eval: $::config
--- more_headers
X-Test-Host: www.wild.test
--- request
GET /via-regex/page-r2.html
--- response_body eval: $::page
--- error_code: 200
--- no_error_log
failed to notify worker


=== TEST 15: the catch-all name vouches for nothing, also for Host "_"
--- http_config eval: $::http_config
--- config eval: $::config
--- more_headers
X-Test-Host: _
--- request
GET /via-catchall/llms.txt
--- response_body chomp
origin
--- error_code: 404


=== TEST 16: HTML under Host "_" in a catch-all block is not sent
--- http_config eval: $::http_config
--- config eval: $::config
--- more_headers
X-Test-Host: _
--- request
GET /via-catchall/page-c1.html
--- response_body eval: $::page
--- error_code: 200
--- no_error_log
failed to notify worker


=== TEST 17: a trailing-wildcard name does not vouch
--- http_config eval: $::http_config
--- config eval: $::config
--- more_headers
X-Test-Host: www.wild.other.test
--- request
GET /via-trailing/llms.txt
--- response_body chomp
origin
--- error_code: 404


=== TEST 18: a regex entry fails the configuration load
--- http_config eval: ::refused_config('~^x')
--- config
location /t { return 200; }
--- must_die
--- error_log
pagespeed_vouch_hosts refuses "~^x"


=== TEST 19: a trailing-wildcard entry fails the configuration load
--- http_config eval: ::refused_config('www.x.*')
--- config
location /t { return 200; }
--- must_die
--- error_log
pagespeed_vouch_hosts refuses "www.x.*"


=== TEST 20: the catch-all name as an entry fails the configuration load
--- http_config eval: ::refused_config('_')
--- config
location /t { return 200; }
--- must_die
--- error_log
pagespeed_vouch_hosts refuses "_"


=== TEST 21: the directive is not accepted outside a server block
--- http_config
pagespeed_vouch_hosts example.com;
--- config
location /t { return 200; }
--- must_die
--- error_log
"pagespeed_vouch_hosts" directive is not allowed here


=== TEST 22: a wildcard over a single label fails the configuration load
--- http_config eval: ::refused_config('*.com')
--- config
location /t { return 200; }
--- must_die
--- error_log
pagespeed_vouch_hosts refuses "*.com": a wildcard over a single label is not a name
