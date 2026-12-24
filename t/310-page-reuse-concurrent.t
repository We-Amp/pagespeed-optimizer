# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 We-Amp B.V.

# Two visitors ask for the same page at the same time, one signed in and one
# not, and the origin answers slowly enough that both requests are under way
# together.  Each gets the page the origin made for them, and what is left in
# the cache afterwards is never the page of the signed-in visitor.

use Test::Nginx::Socket 'no_plan';
use IO::Socket::INET;
use POSIX ();
use Time::HiRes qw(sleep);

no_shuffle();
log_level('warn');

BEGIN {
    system("bash t/seed-310.sh") == 0
        or die "Cache volume creation failed";
}

# The origin: one child per connection, each answer half a second late.  The
# page names the visitor by the cookie.  The path says how it answers:
#   /life/     a lifetime of one second; signed in: private
#   /own-etag/ only an ETag, of the visitor; 304 when it is sent back
#   /silent/   a lifetime of one second; signed in: nothing at all
#   /turned/   a lifetime of one second; for a request with X-Turned: private
#              (its visitors are named by X-Visitor, without a cookie)
my $srv = IO::Socket::INET->new(
    LocalAddr => '127.0.0.1', LocalPort => 0, Listen => 32, ReuseAddr => 1)
    or die "listen: $!";
our $origin_port = $srv->sockport;
our $origin_pid = fork();
die "fork: $!" unless defined $origin_pid;
if ($origin_pid == 0) {
    # Children of this file's own forks must not run any END block (Test::Nginx
    # stops the nginx named by servroot's pid file there).
    $Test::Nginx::Util::InSubprocess = 1;
    $SIG{CHLD} = 'IGNORE';
    while (1) {
        my $conn = $srv->accept() or next;
        my $pid = fork();
        next if !defined $pid || $pid != 0;
        my $req = '';
        while (my $line = <$conn>) {
            $req .= $line;
            last if $line =~ /^\r?\n$/;
        }
        my ($kind) = $req =~ m{^GET /([\w-]+)/};
        my ($user) = $req =~ /^Cookie: user=(\w+)/mi;
        my ($inm) = $req =~ /^If-None-Match: (\S+)/mi;
        my ($visitor) = $req =~ /^X-Visitor: (\w+)/mi;
        my $who = $user // $visitor // 'nobody';
        my @h = ('Content-Type: text/html', 'Connection: close');
        my $tag = qq{"$who"};
        if ($kind eq 'life') {
            push @h, 'Cache-Control: ' . ($user ? 'private' : 'max-age=1');
        } elsif ($kind eq 'turned') {
            push @h, 'Cache-Control: '
                . ($req =~ /^X-Turned:/mi ? 'private' : 'max-age=1');
        } elsif ($kind eq 'silent') {
            push @h, 'Cache-Control: max-age=1' unless $user;
        } else {
            push @h, "ETag: $tag";
        }
        sleep(0.5);
        if (defined $inm && $inm eq $tag && $kind eq 'own-etag') {
            print $conn "HTTP/1.1 304 Not Modified\r\nETag: $tag\r\n"
                . "Connection: close\r\n\r\n";
        } else {
            my $b = "<html><head></head><body>page of $who</body></html>";
            print $conn join("\r\n", 'HTTP/1.1 200 OK', @h,
                'Content-Length: ' . length($b), '', $b);
        }
        close($conn);
        POSIX::_exit(0);
    }
}
close($srv);
END {
    kill 'TERM', $origin_pid if $origin_pid;
}

sub start_get {  # start_get(PATH, USER or undef, other header lines)
    my ($path, $user, $lines) = @_;
    my $s = IO::Socket::INET->new(
        PeerAddr => '127.0.0.1', PeerPort => Test::Nginx::Util::server_port(), Timeout => 5)
        or die "connect: $!";
    print $s "GET $path HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n"
        . ($user ? "Cookie: user=$user\r\n" : '') . ($lines // '') . "\r\n";
    return $s;
}

sub visitor_of {  # the visitor the page was made for
    my ($s) = @_;
    local $/;
    my $answer = <$s> // '';
    return $answer =~ /page of (\w+)/ ? $1 : "no page: $answer";
}

# Both at once, in both orders, on a page that is not stored yet and on one
# that is stored and expired; and a visitor afterwards.
add_response_body_check(sub {
    my ($block, $body, $req_idx, $repeated_req_idx, $dry_run) = @_;
    return if $dry_run;
    my ($kind) = $block->request =~ m{/ready-([\w-]+)};
    return turned() if $kind eq 'turned';
    for my $order (['ann', undef], [undef, 'ann'], ['ann', 'bob']) {
        my $label = join(' and ', map { $_ // 'nobody' } @$order);
        my $path = "/$kind/" . join('-', map { $_ // 'nobody' } @$order);
        for my $state ('not stored', 'expired') {
            if ($state eq 'expired') {
                visitor_of(start_get($path, undef));
                sleep(2.1);
            }
            my @s = map { start_get($path, $_) } @$order;
            my @got = map { visitor_of($_) } @s;
            for my $i (0, 1) {
                is($got[$i], $order->[$i] // 'nobody',
                    "$kind, $state, $label: the page of visitor " . ($i + 1));
            }
            is(visitor_of(start_get($path, undef)), 'nobody',
                "$kind, $state, $label: a visitor afterwards");
        }
    }
});

# A stored page has expired and its origin now makes a page for each visitor.
# While the first refresh is under way the stored page may still answer; once
# the origin has said so, it may not, also not during the next refresh.
sub turned {
    my $get = sub {
        my ($who, $turned) = @_;
        return start_get('/turned/page', undef,
            "X-Visitor: $who\r\n" . ($turned ? "X-Turned: 1\r\n" : ''));
    };
    is(visitor_of($get->('first', 0)), 'first', 'turned: stored');
    sleep(2.1);
    for my $pair (['a', 'b'], ['c', 'd'], ['e', 'f']) {
        my @s = map { $get->($_, 1) } @$pair;
        my @got = map { visitor_of($_) } @s;
        for my $i (0, 1) {
            my $own = $pair->[$i];
            like($got[$i], $own eq 'a' || $own eq 'b' ? qr/^($own|first)$/ : qr/^$own$/,
                "turned: the page of visitor $own");
        }
    }
}

sub config {
    my ($kind) = @_;
    return <<"_EOC_";
server_name localhost;
pagespeed on;
pagespeed_cache_path /tmp/pspage-310/cache.vol;
location = /ready-$kind {
    pagespeed off;
    return 200 "ready";
}
location /$kind/ {
    proxy_pass http://127.0.0.1:$main::origin_port;
    proxy_set_header Accept-Encoding "";
}
_EOC_
}

run_tests();

__DATA__

=== TEST 1: a lifetime for everybody, private when signed in
--- config eval: main::config('life')
--- request
GET /ready-life
--- response_body chomp
ready
--- timeout: 30


=== TEST 2: only an ETag, each visitor their own
--- config eval: main::config('own-etag')
--- request
GET /ready-own-etag
--- response_body chomp
ready
--- timeout: 30


=== TEST 3: a lifetime for everybody, nothing stated when signed in
--- config eval: main::config('silent')
--- request
GET /ready-silent
--- response_body chomp
ready
--- timeout: 30


=== TEST 4: an expired page whose origin now answers each visitor
--- config eval: main::config('turned')
--- request
GET /ready-turned
--- response_body chomp
ready
--- timeout: 30
