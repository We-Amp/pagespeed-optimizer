# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

# The optimizer's published settings when nginx cannot use the file at a
# reload, or when only its worker processes cannot read it. Runs an nginx of its
# own, because these cases need a reload and a worker process that is not root.
#
# New worker processes start with what the master process read last. The master
# reads the file only at start and reload.

use strict;
use warnings;
use File::Path qw(make_path remove_tree);
use IO::Socket::INET;
use Test::More;
use Time::HiRes qw(sleep time);

my $modules = $ENV{TEST_NGINX_LOAD_MODULES}
    or plan skip_all => 'TEST_NGINX_LOAD_MODULES is not set';
my $nginx = $ENV{TEST_NGINX_BINARY} || 'nginx';
my $seed  = $ENV{SEED_TEST_CACHE}   || 'bazel-bin/tools/seed_test_cache';
my $port  = ($ENV{TEST_NGINX_SERVER_PORT} || $ENV{TEST_NGINX_PORT} || 1984) + 1;
my $base  = "/tmp/pskeep-120-$$";
my $conf  = "$base/cache/pagespeed-shared.conf";
my $master;

sub spew {
    my ($path, $text) = @_;
    open my $f, '>', "$path.new" or die "$path: $!";
    print $f $text;
    close $f or die "$path: $!";
    rename "$path.new", $path or die "$path: $!";
}

sub publish {
    my ($enforcement) = @_;
    spew($conf, "version=1\nrsl_cap_directory_hosts=keys.example.com\n"
        . "rsl_cap_shared_directory_hosts=\n"
        . "rsl_cap_enforcement=$enforcement\n");
}

# Cut off inside the last line.
sub damage { spew($conf, "version=1\nrsl_cap_enf") }

sub get {
    my ($host) = @_;
    my $s = IO::Socket::INET->new(PeerAddr => '127.0.0.1', PeerPort => $port,
        Timeout => 5) or return (0, 0);
    print $s 'GET /t HTTP/1.1', "\r\nHost: ", $host || 'localhost',
        "\r\nConnection: close\r\n\r\n";
    my $answer = do { local $/; <$s> } // '';
    my ($status) = $answer =~ m{^HTTP/1\.1 (\d+)};
    my ($pid)    = $answer =~ m{^X-Worker: (\d+)}mi;
    return ($status || 0, $pid || 0);
}

sub logged {
    my ($text) = @_;
    open my $f, '<', "$base/error.log" or return 0;
    my $log = do { local $/; <$f> } // '';
    return scalar(() = $log =~ /\Q$text\E/g);
}

# Sends requests until the condition holds, for at most 20 seconds: nginx looks
# at the file once a second, when a request comes in.
sub until_true {
    my ($condition) = @_;
    my $end = time + 20;
    while (time < $end) {
        return 1 if $condition->();
        sleep 0.2;
    }
    return 0;
}

sub start {
    my (%o) = @_;
    remove_tree($base);
    make_path("$base/cache", "$base/other", "$base/logs");
    my @site = ('--site_listen', "127.0.0.1:$port", '--site_names', 'localhost');
    system($seed, @site, '--cache', "$base/cache/cache.vol", '--create_only') == 0
        or die 'cannot create the cache volume';
    my $user = '';
    if ($> == 0) {
        my (undef, undef, $uid, $gid) = getpwnam 'nobody';
        $user = 'user nobody ' . getgrgid($gid) . ';';
        chown $uid, $gid, "$base/cache", glob "$base/cache/*";
    }
    publish($o{enforcement});
    spew("$base/page", "<html>hello</html>\n");
    my $load = join "\n", map { "load_module $_;" } split ' ', $modules;
    my $server = sub {
        my ($name, $dir) = @_;
        return <<"END";
    server {
        listen 127.0.0.1:$port;
        server_name $name;
        pagespeed on;
        pagespeed_cache_path $base/$dir/cache.vol;
        add_header X-Worker \$pid always;
        # A file, not "return": that answers before the token is looked at.
        location = /t { default_type text/html; alias $base/page; }
    }
END
    };
    my $servers = $server->('localhost', 'cache');
    $servers .= $server->('other.example', 'other') if $o{two_paths};
    spew("$base/nginx.conf", <<"END");
$load
$user
worker_processes 1;
pid $base/nginx.pid;
error_log $base/error.log warn;
events { worker_connections 64; }
http {
    access_log off;
    client_body_temp_path $base/logs/body;
    proxy_temp_path $base/logs/proxy;
    fastcgi_temp_path $base/logs/fastcgi;
    uwsgi_temp_path $base/logs/uwsgi;
    scgi_temp_path $base/logs/scgi;
$servers}
END
    system($nginx, '-p', $base, '-c', "$base/nginx.conf") == 0
        or die 'nginx does not start';
    until_true(sub { -s "$base/nginx.pid" }) or die 'no pid file';
    open my $f, '<', "$base/nginx.pid" or die $!;
    chomp($master = <$f>);
    until_true(sub { (get())[0] }) or die 'nginx does not answer';
}

sub stop {
    return unless $master;
    kill 'QUIT', $master;
    until_true(sub { !-e "$base/nginx.pid" });
    undef $master;
}

# Reloads, and returns the status of a request to a new worker process.
sub reload {
    my $old = (get())[1];
    kill 'HUP', $master;
    my $status;
    ok(until_true(sub {
        ($status, my $pid) = get();
        return $pid && $pid != $old;
    }), 'a new worker process answers');
    return $status;
}

sub status_becomes {
    my ($status, $name) = @_;
    ok(until_true(sub { (get())[0] == $status }), $name)
        or diag "last status " . (get())[0];
}

my $keeping = 'keeping the settings read before';

# The master process has the rule.
start(enforcement => 'true');
status_becomes(401, 'enforcement is on');
damage();
is(reload(), 401, 'a reload with a damaged file keeps enforcement on');
ok(until_true(sub { get(); logged($keeping) }), 'and says so');
is((get())[0], 401, 'also after the new worker process looked at the file');
unlink $conf;
is(reload(), 401, 'a reload without a file does too');
publish('false');
status_becomes(200, 'a good file is used again');
stop();

# The rule was turned on after the start: a reload falls back to what the master
# process read, unless nginx was reloaded while the file was good.
start(enforcement => 'false');
is((get())[0], 200, 'enforcement is off');
publish('true');
status_becomes(401, 'a worker process picks a change up without a reload');
damage();
is(reload(), 200, 'after a reload with a damaged file the older settings count');
publish('true');
status_becomes(401, 'until the file is good again');
is(reload(), 401, 'a reload with a good file');
damage();
is(reload(), 401, 'gives the master process the rule');
stop();

# A file that the worker process may not read.
start(enforcement => 'true');
status_becomes(401, 'enforcement is on');
spew("$base/closed", "version=1\nrsl_cap_enforcement=false\n");
chmod 0000, "$base/closed" or die $!;
rename "$base/closed", $conf or die $!;
ok(until_true(sub { get(); logged("it cannot be read; $keeping") }),
    'an unreadable file is reported');
is((get())[0], 401, 'and enforcement stays on');
chmod 0644, $conf or die $!;
status_becomes(200, 'the file is used once it can be read');
stop();

# Two cache paths, one without an optimizer.
start(enforcement => 'true', two_paths => 1);
for (1 .. 4) {
    get('localhost');
    sleep 1.1;
    get('other.example');
    sleep 1.1;
}
is(logged($keeping), 0, 'a cache path without settings does not fill the log');
stop();

done_testing();

END {
    my $rc = $?;
    if ($master) {
        kill 'QUIT', $master;
        if ($rc && open my $f, '<', "$base/error.log") {
            diag do { local $/; <$f> };
        }
    }
    remove_tree($base) if $base;
    $? = $rc;
}
