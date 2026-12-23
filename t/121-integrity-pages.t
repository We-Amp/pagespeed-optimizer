# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 We-Amp B.V.

use Test::Nginx::Socket 'no_plan';

# The optimizer remembers the files that a page names with an integrity hash
# for good. Only a page that was stored from a successful answer may add one,
# so the module tells the optimizer about no other page.
#
# The prologue plays the optimizer: a notify socket that nothing listens on, so
# every attempted notification logs a warning.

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

BEGIN {
    system("bash t/seed-121.sh") == 0
        or die "Cache seeding failed";
}

{
    my $dir = "/tmp/psintegrity-121";
    make_path($dir);
    open(my $fh, '>', "$dir/pagespeed-shared.conf") or die $!;
    print $fh "version=1\ncache_dir_generation=$gen\n"
        . "socket_path=$dir/absent.sock\n";
    close($fh);
}

our $config = <<'_EOC_';
pagespeed on;
pagespeed_cache_path /tmp/psintegrity-121/cache.vol;
default_type text/html;

location /origin/ {
    pagespeed off;
    add_header Cache-Control "public, max-age=600" always;
    location /origin/ok { return 200 "<html><head><script src=\"a.js\" integrity=\"sha384-x\"></script></head></html>"; }
    location /origin/missing { return 404 "<html><head><script src=\"a.js\" integrity=\"sha384-x\"></script></head></html>"; }
    location /origin/broken { return 500 "<html><head><script src=\"a.js\" integrity=\"sha384-x\"></script></head></html>"; }
}
location /origin/private {
    pagespeed off;
    add_header Cache-Control "private";
    return 200 "<html><head><script src=\"a.js\" integrity=\"sha384-x\"></script></head></html>";
}
location ~ ^/page/(.*)$ {
    proxy_pass http://127.0.0.1:$server_port/origin/$1;
    proxy_set_header Accept-Encoding "";
}
_EOC_

no_shuffle();
log_level('warn');
run_tests();

__DATA__

=== TEST 1: a stored page is sent to the optimizer
--- config eval: $::config
--- request
GET /page/ok
--- response_body_like: integrity=
--- error_code: 200
--- error_log
failed to notify worker


=== TEST 2: a page with status 404 is not
--- config eval: $::config
--- request
GET /page/missing
--- response_body_like: integrity=
--- error_code: 404
--- no_error_log
failed to notify worker


=== TEST 3: a page with status 500 is not
--- config eval: $::config
--- request
GET /page/broken
--- response_body_like: integrity=
--- error_code: 500
--- no_error_log
failed to notify worker


=== TEST 4: a page that may not be stored is not
--- config eval: $::config
--- request
GET /page/private
--- response_body_like: integrity=
--- error_code: 200
--- no_error_log
failed to notify worker
