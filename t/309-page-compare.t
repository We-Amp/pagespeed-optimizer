# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 We-Amp B.V.

# pagespeed_html_compare: a page without a lifetime or a validator.  Every
# request goes to the origin, and the optimized copy is sent only when it was
# made from exactly the page and headers that the origin just sent; otherwise
# the visitor gets the origin's answer to their own request, unchanged.
#
# The visitor tells the origin what to answer, so each case is one line here.
# The worker's part is played by seed_test_cache --worker_copy.

use Test::Nginx::Socket 'no_plan';
use Digest::SHA qw(sha256_hex);
use IO::Select;
use IO::Socket::INET;
use IO::Socket::UNIX;
use POSIX ();
use Time::HiRes qw(sleep time);

no_shuffle();
log_level('warn');

our $seed = $ENV{SEED_TEST_CACHE} // 'bazel-bin/tools/seed_test_cache';

BEGIN {
    system("bash t/seed-309.sh") == 0
        or die "Cache volume creation failed";
}

{
    open(my $sc, '<', 'src/worker/shared_config.h') or die "shared_config.h: $!";
    my ($gen) = map { /kCacheDirGeneration\s*=\s*(\d+)\s*;/ ? $1 : () } <$sc>;
    close($sc);
    die "kCacheDirGeneration not found" unless $gen;
    open(my $fh, '>', '/tmp/pspage-309/pagespeed-shared.conf') or die $!;
    print $fh "version=1\ncache_dir_generation=$gen\n"
        . "socket_path=/tmp/pspage-309/notify.sock\n"
        . "agent_optimize_entitled=true\n";
    close($fh);
}

# The origin: one child per connection.  Request headers say how it answers:
#   X-Body: the body, or `big N` for N bytes
#   X-Line: one more header line (any number of times)
#   X-Code: the status
#   X-How: slow   the first half, a pause, the second half
#          stall  no byte for a while, then all of it at once
#          break  the first half, then the connection breaks
#          pieces in pieces of a few bytes, chunked
my $srv = IO::Socket::INET->new(
    LocalAddr => '127.0.0.1', LocalPort => 0, Listen => 64, ReuseAddr => 1)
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
        $conn->autoflush(1);
        my $req = '';
        while (my $line = <$conn>) {
            $req .= $line;
            last if $line =~ /^\r?\n$/;
        }
        my ($body) = $req =~ /^X-Body: ([^\r\n]*)/mi;
        $body //= 'default';
        $body = page_of_size($1) if $body =~ /^big (\d+)/;
        my ($code) = $req =~ /^X-Code: (\d+)/mi;
        my ($how) = $req =~ /^X-How: (\w+)/mi;
        $how //= '';
        my @h = ("HTTP/1.1 " . ($code // 200) . " X");
        push @h, $1 while $req =~ /^X-Line: ([^\r\n]*)/mig;
        push @h, 'Content-Type: text/html' unless grep { /^Content-Type:/i } @h;
        push @h, 'Connection: close', $how eq 'pieces'
            ? 'Transfer-Encoding: chunked' : 'Content-Length: ' . length($body);
        my $head = join("\r\n", @h, '', '');
        my $half = int(length($body) / 2);
        if ($how eq 'slow') {
            print $conn $head . substr($body, 0, $half);
            sleep(0.2);
            print $conn substr($body, $half);
        } elsif ($how eq 'stall') {
            sleep(0.3);
            print $conn $head . $body;
        } elsif ($how eq 'break') {
            print $conn $head . substr($body, 0, $half);
            sleep(0.01);
        } elsif ($how eq 'pieces') {
            print $conn $head;
            for my $piece ($body =~ /(.{1,7})/gs) {
                printf $conn "%x\r\n%s\r\n", length($piece), $piece;
            }
            print $conn "0\r\n\r\n";
        } else {
            print $conn $head . $body;
        }
        close($conn);
        POSIX::_exit(0);
    }
}
close($srv);

# The worker's end of the notifications: writes one line per notification,
# the URL and the mask.
our $told = '/tmp/pspage-309/told';
unlink($told, '/tmp/pspage-309/notify.sock');
my $notify = IO::Socket::UNIX->new(
    Local => '/tmp/pspage-309/notify.sock', Listen => 64) or die "listen: $!";
chmod(0777, '/tmp/pspage-309/notify.sock');
our $notify_pid = fork();
die "fork: $!" unless defined $notify_pid;
if ($notify_pid == 0) {
    $Test::Nginx::Util::InSubprocess = 1;
    my $sel = IO::Select->new($notify);
    my %in;
    while (1) {
        for my $s ($sel->can_read) {
            if ($s == $notify) {
                my $c = $notify->accept() or next;
                $sel->add($c);
                $in{fileno($c)} = '';
                next;
            }
            if (!sysread($s, $in{fileno($s)}, 65536, length($in{fileno($s)}))) {
                $sel->remove($s);
                close($s);
                next;
            }
            while (length($in{fileno($s)}) >= 4) {
                my $n = unpack('N', $in{fileno($s)});
                last if length($in{fileno($s)}) < 4 + $n;
                my $frame = substr($in{fileno($s)}, 0, 4 + $n, '');
                my ($url, $mask) = (unpack('N C N/a N/a C N', $frame))[2, 5];
                open(my $fh, '>>', $told) or die $!;
                printf $fh "%s %08x\n", $url, $mask;
                close($fh);
            }
        }
    }
}
close($notify);
END {
    kill 'TERM', grep { $_ } $origin_pid, $notify_pid;
}

sub page_of_size {
    my ($n) = @_;
    my $page = '<html><head></head><body>';
    my $i = 0;
    $page .= 'line ' . $i++ . "\n" while length($page) < $n;
    return substr($page, 0, $n);
}

sub page { return "<html><head></head><body>$_[0]</body></html>"; }

our $copy = '<html><head></head><body>optimized copy</body></html>';

# get(PATH, body => .., line => [..], how => .., code => .., req => [..],
#     method => ..) returns {status, head, body, state}.
sub start_get {
    my ($path, %o) = @_;
    my $s = IO::Socket::INET->new(
        PeerAddr => '127.0.0.1', PeerPort => Test::Nginx::Util::server_port(),
        Timeout => 10) or die "connect: $!";
    my @lines = (($o{method} // 'GET') . " $path HTTP/1.1", 'Host: localhost',
        'Connection: close');
    push @lines, "X-Body: $o{body}" if defined $o{body};
    push @lines, "X-How: $o{how}" if defined $o{how};
    push @lines, "X-Code: $o{code}" if defined $o{code};
    push @lines, map { "X-Line: $_" } @{$o{line} // []};
    push @lines, @{$o{req} // []};
    print $s join("\r\n", @lines, '', '');
    return $s;
}

sub answer {
    my ($s) = @_;
    local $/;
    my $raw = <$s> // '';
    # An interim answer (Early Hints) comes before the final one.
    my $hints = $raw =~ s{\AHTTP/1\.1 103 .*?\r\n\r\n}{}s ? 1 : 0;
    my ($head, $body) = split /\r\n\r\n/, $raw, 2;
    $head //= '';
    $body //= '';
    my $whole = 1;
    if ($head =~ /^Transfer-Encoding: chunked/mi) {
        my $out = '';
        $whole = 0;
        while ($body =~ s/\A([0-9a-f]+)\r\n//i) {
            my $n = hex($1);
            if ($n == 0) { $whole = 1; last; }
            $out .= substr($body, 0, $n, '');
            $body =~ s/\A\r\n//;
        }
        $body = $out;
    } elsif ($head =~ /^Content-Length: (\d+)/mi) {
        $whole = length($body) == $1 ? 1 : 0;
    }
    my ($status) = $head =~ m{\AHTTP/1\.1 (\d+)};
    my ($state) = $head =~ /^X-PageSpeed: (\S+)/mi;
    return {status => $status // 0, head => $head, body => $body,
        whole => $whole, state => $state // '', hints => $hints};
}

sub get { return answer(start_get(@_)); }

sub tool {
    my @args = @_;
    my $port = Test::Nginx::Util::server_port();
    open(my $fh, '-|', $main::seed, '--cache', '/tmp/pspage-309/cache.vol',
        '--site_listen', "0.0.0.0:$port", '--site_names', 'localhost',
        '--host', 'localhost', '--scheme', 'http', '--mask', '0x08', @args)
        or die "seed tool: $!";
    local $/;
    my $out = <$fh> // '';
    close($fh);
    return $out;
}

# The bytes stored for PATH, '' when there are none.
sub stored {
    my ($path) = @_;
    my $out = tool('--url', $path, '--dump', '--dump_content');
    return $out =~ /\Aentry present[^\n]*\ninserted=\d+\n(.*)\z/s ? $1 : '';
}

sub inserted {
    my ($path) = @_;
    return tool('--url', $path, '--dump', '--dump_content') =~ /^inserted=(\d+)$/m
        ? $1 : 0;
}

sub worker_copy {
    my ($path, @more) = @_;
    return like(tool('--url', $path, '--worker_copy', '--content', $copy, @more),
        qr/^Seeded/m, "$path: the worker writes a copy");
}

# Two visits record the page, then the worker makes its copy.
sub prepare {
    my ($path, %o) = @_;
    my @more = @{delete $o{copy} // []};
    my $want = $o{body} =~ /^big (\d+)/ ? page_of_size($1) : $o{body};
    for my $visit (1, 2) {
        my $a = get($path, %o);
        is($a->{body} eq $want ? 'own' : 'other', 'own', "$path: visit $visit, own page");
        is($a->{state}, 'MISS', "$path: visit $visit, MISS");
        is(stored($path) eq $want ? 1 : 0, $visit - 1, "$path: visit $visit, stored or not");
    }
    worker_copy($path, @more);
}

sub is_copy {
    my ($a, $label) = @_;
    is($a->{body}, $copy, "$label: the copy");
    is($a->{state}, 'REVALIDATED', "$label: REVALIDATED");
    like($a->{head}, qr/^X-PageSpeed-Revalidation: compare/mi, "$label: compared");
}

sub is_own {
    my ($a, $body, $label) = @_;
    is($a->{body} eq $body ? 'own' : substr($a->{body}, 0, 60), 'own', "$label: own page");
    is($a->{state}, 'MISS', "$label: MISS");
}

# A page that does not fit in the proxy's buffers goes through a temporary
# file, so on a busy machine a visit can take more than the 50 ms an answer is
# held for.  That visit gets the origin's page and the next one is only timed.
# So any one visit may go without a comparison, but not all of them.
sub compared_in_the_end {
    my ($path, $size) = @_;
    my $page = page_of_size($size);
    my $visits = 50;
    my $made = 0;
    for my $visit (1 .. $visits) {
        my $label = "$size bytes, visit $visit";
        my $got = get($path, body => "big $size");
        ok($got->{whole}, "$label: whole");
        if ($made && $got->{body} eq $copy) {
            return is_copy($got, $label);
        }
        is_own($got, $page, $label);
        if (!$made) {
            my $stored = stored($path);
            ok($stored eq '' || ($visit > 1 && $stored eq $page),
                "$label: stored whole or not, and not at once");
            if ($stored ne '') {
                worker_copy($path);
                $made = 1;
            }
        }
        sleep(0.1);
    }
    fail("$size bytes: compared in one of $visits visits"
        . ($made ? '' : ' (never stored)'));
}

our %case;

$case{basic} = sub {
    my $p = '/basic/page';
    my ($a, $b) = (page('a'), page('b'));
    prepare($p, body => $a);
    my $got = get($p, body => $a);
    is_copy($got, 'same page');
    like($got->{head}, qr/^Content-Length: @{[length $copy]}\r?$/mi, 'the length of the copy');
    my ($tag) = $got->{head} =~ /^ETag: (\S+)/mi;
    like($tag // '', qr{^W/"ps-}, 'the tag of a hit');
    is_own(get($p, body => $b), $b, 'another page');
    is_copy(get($p, body => $a), 'the first page again');
    $got = get($p, body => $a, req => ["If-None-Match: $tag"]);
    is($got->{status}, 304, 'the visitor has the copy');
    is($got->{body}, '', 'no body with it');
    $got = get($p, body => $b, req => ["If-None-Match: $tag"]);
    is($got->{status}, 200, 'the visitor has a copy of another page');
    is_own($got, $b, 'then');
};

# Several visitors at the same time, each with their own page or the same one.
$case{together} = sub {
    my $p = '/together/page';
    prepare($p, body => page('a'));
    for my $round (1 .. 5) {
        my @who = map { $_ % 2 ? 'a' : "visitor $round $_" } 1 .. 12;
        my @s = map { start_get($p, body => page($_), how => 'stall') } @who;
        for my $i (0 .. $#who) {
            my $got = answer($s[$i]);
            if ($who[$i] eq 'a') {
                ok($got->{body} eq $copy || $got->{body} eq page('a'), "round $round: page a");
            } else {
                is_own($got, page($who[$i]), "round $round: $who[$i]");
            }
        }
    }
};

$case{stamp} = sub {
    my $a = page('a');
    my $hash = sha256_hex($a);
    prepare('/stamp/right', body => $a, copy => ['--origin_html_hash', $hash]);
    is_copy(get('/stamp/right', body => $a), 'the hash of the page');
    my $last = $hash;
    substr($last, -1) = substr($last, -1) eq '0' ? '1' : '0';
    my $first = $hash;
    substr($first, 0, 1) = substr($first, 0, 1) eq '0' ? '1' : '0';
    my %wrong = (last => $last, first => $first, none => '0' x 64);
    for my $name (sort keys %wrong) {
        my $p = "/stamp/$name";
        prepare($p, body => $a, copy => ['--origin_html_hash', $wrong{$name}]);
        is_own(get($p, body => $a), $a, "wrong hash ($name)");
    }
    # A page that another front end stored: no mark of the worker.
    get('/stamp/unmarked', body => $a) for 1, 2;
    tool('--url', '/stamp/unmarked', '--content_type', 'html', '--content', $copy,
        '--origin_html_hash', $hash);
    is(stored('/stamp/unmarked'), $copy, 'unmarked entry is there');
    is_own(get('/stamp/unmarked', body => $a), $a, 'an entry without the mark');
};

# The recorder and the comparison see the bytes the origin sent, however they
# arrive: from memory, from a temporary file, in small pieces.
$case{bytes} = sub {
    for my $size (100, 127, 128, 5000) {
        for my $how ('', 'pieces') {
            my $p = "/bytes/$size$how";
            my %o = (body => "big $size", how => $how);
            prepare($p, %o);
            is_copy(get($p, %o), "$size bytes $how");
        }
    }
    compared_in_the_end('/bytes/300000', 300_000);
    # The largest page that is held.  A test build can need more than the 50 ms
    # an answer is held for just to hash it, so whether the page gets stored
    # differs per machine.  The visitor gets the whole page either way.
    my $p = '/bytes/largest';
    my $size = 1024 * 1024;
    for my $visit (1 .. 5) {
        my $got = get($p, body => "big $size");
        is_own($got, page_of_size($size), "$size bytes, visit $visit");
        ok($got->{whole}, "$size bytes, visit $visit: whole");
    }
    my $stored = stored($p);
    ok($stored eq '' || $stored eq page_of_size($size), "$size bytes: stored whole or not");
};

$case{headers} = sub {
    my $a = page('a');
    my $robots = 'X-Robots-Tag: noindex';
    my @h = ($robots, 'Content-Language: nl');
    my %other = (
        'added'      => [@h, 'Content-Security-Policy: default-src *'],
        'changed'    => ['X-Robots-Tag: none', 'Content-Language: nl'],
        'removed'    => ['Content-Language: nl'],
        'charset'    => [@h, 'Content-Type: text/html; charset=utf-8'],
        'no-cache'   => [@h, 'Cache-Control: no-cache'],
        'max-age'    => [@h, 'Cache-Control: max-age=0'],
        'set-cookie' => [@h, 'Set-Cookie: id=1'],
        'private'    => [@h, 'Cache-Control: private'],
        'no-store'   => [@h, 'Cache-Control: no-store'],
        'vary'       => [@h, 'Vary: Cookie'],
        'encoding'   => [@h, 'Content-Encoding: x'],
        'transform'  => [@h, 'Cache-Control: no-transform'],
        'nonce'      => [@h, "Content-Security-Policy: script-src 'nonce-a'"],
        'link'       => [@h, 'Link: </own.css>; rel=preload; as=style'],
        'unknown'    => [@h, 'X-Request-Id: 1'],
        'digest'     => [@h, 'Content-Digest: sha-256=:YQ==:'],
    );
    for my $name (sort keys %other) {
        my $p = "/headers/$name";
        prepare($p, body => $a, line => \@h);
        my $same = get($p, body => $a, line => \@h);
        is_copy($same, "$name: before");
        like($same->{head}, qr/^X-Robots-Tag: noindex\r?$/mi, "$name: own header stays");
        my $got = get($p, body => $a, line => $other{$name});
        is($got->{body}, $a, "$name: own page");
        for my $line (@{$other{$name}}) {
            like($got->{head}, qr/^\Q$line\E\r?$/mi, "$name: own $line");
        }
        for my $line (@h) {
            next if grep { $_ eq $line } @{$other{$name}};
            unlike($got->{head}, qr/^\Q$line\E\r?$/mi, "$name: no stored $line");
        }
    }
    # A page whose headers are made for one response is not stored at all.
    for my $i (1 .. 4) {
        my @nonce = ("Content-Security-Policy: script-src 'nonce-a'");
        is_own(get('/headers/refused', body => $a, line => \@nonce), $a, "refused, visit $i");
        is(stored('/headers/refused'), '', "refused, visit $i: not stored");
    }
    # What describes the origin's body does not go out with the copy; what is
    # made for each response is the visitor's own.
    my $p = '/headers/of-the-body';
    my @of_body = ('Accept-Ranges: bytes');
    prepare($p, body => $a, line => \@of_body);
    my $got = get($p, body => $a, line => [@of_body]);
    is_copy($got, 'of the body');
    unlike($got->{head}, qr/^Accept-Ranges:/mi, 'no Accept-Ranges');
    my $miss = get('/headers/vary-line', body => $a, line => ['Vary: Accept-Encoding']);
    prepare('/headers/vary-hit', body => $a, line => ['Vary: Accept-Encoding']);
    my $hit = get('/headers/vary-hit', body => $a, line => ['Vary: Accept-Encoding']);
    is_copy($hit, 'vary');
    is(join('|', $hit->{head} =~ /^Vary: ([^\r\n]*)/mig),
        join('|', $miss->{head} =~ /^Vary: ([^\r\n]*)/mig), 'the Vary of a miss');
};

# What is not compared goes through as it is, and says nothing about the page.
$case{requests} = sub {
    my $a = page('a');
    my $p = '/requests/page';
    prepare($p, body => $a);
    my $got = get($p, body => $a, req => ['Range: bytes=0-3']);
    isnt($got->{state}, 'REVALIDATED', 'Range');
    $got = get($p, body => $a, method => 'HEAD');
    isnt($got->{state}, 'REVALIDATED', 'HEAD');
    is($got->{body}, '', 'HEAD: no body');
    $got = get($p, body => $a, req => ['Content-Length: 0'], method => 'POST');
    isnt($got->{state}, 'REVALIDATED', 'POST');
    $got = get($p, body => $a, line => ['X-Accel-Buffering: no']);
    is_own($got, $a, 'not buffered');
    # Visitors with a cookie or credentials: their pages do not count.
    for my $i (1 .. 6) {
        is_own(get($p, body => page("signed in $i"), req => ['Cookie: user=a']),
            page("signed in $i"), "cookie $i");
        is_own(get($p, body => page("known $i"), req => ['Authorization: Basic YQ==']),
            page("known $i"), "credentials $i");
    }
    is_copy(get($p, body => $a), 'a new visitor afterwards');
};

$case{transfer} = sub {
    my $a = page('a');
    my $p = '/transfer/slow';
    prepare($p, body => $a);
    is_copy(get($p, body => $a), 'before');
    my $got = get($p, body => $a, how => 'slow');
    is_own($got, $a, 'arrives slowly');
    ok($got->{whole}, 'whole');
    is_own(get($p, body => $a), $a, 'timed again');
    is_copy(get($p, body => $a), 'fast again');
    # The pause before the first byte does not count.
    is_copy(get($p, body => $a, how => 'stall'), 'a slow origin');

    $p = '/transfer/break';
    prepare($p, body => $a);
    $got = get($p, body => $a, how => 'break');
    is($got->{body}, substr($a, 0, length($a) / 2), 'breaks off: what came');
    is($got->{state}, 'MISS', 'breaks off: MISS');
    ok(!$got->{whole}, 'breaks off: not presented as whole');
    is_copy(get($p, body => $a), 'the next one is whole');

    $p = '/transfer/large';
    my $size = 1024 * 1024 + 1;
    for my $visit (1 .. 3) {
        $got = get($p, body => "big $size");
        is_own($got, page_of_size($size), "over the limit, visit $visit");
        ok($got->{whole}, 'over the limit: whole');
    }
    is(stored($p), '', 'over the limit: not stored');
};

$case{differs} = sub {
    # A page that is another one each time is never stored.
    my $p = '/differs/always';
    for my $i (1 .. 8) {
        is_own(get($p, body => page($i)), page($i), "visit $i");
        is(stored($p), '', "visit $i: not stored");
    }
    # And by now it is left alone, also when it would not differ any more.
    get($p, body => page('x')) for 1 .. 3;
    is(stored($p), '', 'left alone');

    # The site changed: the second visit records the new page.
    $p = '/differs/once';
    my ($a, $b) = (page('a'), page('b'));
    prepare($p, body => $a);
    is_copy(get($p, body => $a), 'before the change');
    is_own(get($p, body => $b), $b, 'the first visit after the change');
    is(stored($p), $copy, 'nothing written yet');
    is_own(get($p, body => $b), $b, 'the second');
    is(stored($p), $b, 'the new page is stored');
    worker_copy($p);
    is_copy(get($p, body => $b), 'the third');
    is_own(get($p, body => $a), $a, 'the old page');

    # Two versions in turn, with no copy in between: writing stops.
    $p = '/differs/two';
    my $last = '';
    my $writes = 0;
    for my $i (0 .. 15) {
        my $v = page('version ' . (int($i / 2) % 2));
        is_own(get($p, body => $v), $v, "two versions, visit $i");
        my $now = stored($p);
        $writes++ if $now ne $last;
        $last = $now;
    }
    cmp_ok($writes, '<=', 3, "two versions: $writes writes");
};

$case{equal} = sub {
    my $p = '/equal/page';
    my $a = page('a');
    prepare($p, body => $a);
    my $before = inserted($p);
    ok($before > 0, 'stored');
    sleep(2.1);
    my $copies = 0;
    for (1 .. 1000) { $copies++ if get($p, body => $a)->{body} eq $copy; }
    is($copies, 1000, '1000 times the copy');
    is(inserted($p), $before, 'and nothing written');
    # A stored page without a copy is not written again either.
    $p = '/equal/raw';
    get($p, body => $a) for 1, 2;
    $before = inserted($p);
    sleep(2.1);
    get($p, body => $a) for 1 .. 20;
    is(inserted($p), $before, 'no copy yet: nothing written');
};

# A stated lifetime of 0 is no lifetime: the entry stays, and is no answer
# when the origin fails.
$case{zero} = sub {
    my $p = '/zero/page';
    my $a = page('a');
    my @cc = ('Cache-Control: max-age=0');
    prepare($p, body => $a, line => \@cc);
    for my $i (1 .. 5) {
        is_copy(get($p, body => $a, line => \@cc), "visit $i");
        is(stored($p), $copy, "visit $i: still there");
    }
    my $got = get($p, code => 502, body => 'failed');
    is($got->{status}, 502, 'the origin fails');
    is($got->{body}, 'failed', 'its error');
    is_copy(get($p, body => $a, line => \@cc), 'and works again');
};

# What the page says itself.
$case{itself} = sub {
    my $token = "<html><head></head><body><form method='post'><input type='hidden' "
        . "name='csrfmiddlewaretoken' value='a'></form></body></html>";
    my $nonce = "<html><head><meta http-equiv='Content-Security-Policy' content="
        . "'script-src &#39;nonce-abc&#39;'></head><body>a</body></html>";
    for my $page ($token, $nonce) {
        my $p = '/itself/' . length($page);
        for my $i (1 .. 4) {
            is_own(get($p, body => $page), $page, "$p visit $i");
            is(stored($p), '', "$p visit $i: not stored");
        }
    }
    # Also when an earlier version stored it and a copy of it exists.
    my $p = '/itself/stored';
    prepare($p, body => page('a'));
    tool('--url', $p, '--worker_copy', '--content', $copy, '--origin_html_hash',
        sha256_hex($token));
    is_own(get($p, body => $token), $token, 'stored earlier');
    is(stored($p), '', 'and removed');
};

# A stored page that nobody released is there for the comparison only.
$case{readers} = sub {
    my $p = '/readers/page';
    my $a = page('a');
    prepare($p, body => $a);
    # The stored hints may be of another version of the page.
    tool('--url', $p, '--mask', '0x1C', '--content', '/hint.css');
    my $got = get($p, body => $a, req => ['Accept: text/html']);
    is_copy($got, 'with hints stored');
    is($got->{hints}, 0, 'no early hints');
    unlike($got->{head}, qr/hint\.css/, 'no stored hint in the answer');
    # The Markdown copy.
    my $hash = sha256_hex($a);
    tool('--url', $p, '--mask', '0x3C', '--content_hex', $hash);
    tool('--url', $p, '--mask', '0x7C', '--content_type', 'other', '--origin_ct',
        'text/markdown', '--origin_html_hash', $hash, '--content', '# markdown');
    $got = get($p, body => page('b'), req => ['Accept: text/markdown']);
    is_own($got, page('b'), 'no Markdown copy');
    # No answer from the cache while others are under way, or on an error.
    my @s = map { start_get($p, body => page("c$_"), how => 'stall') } 1 .. 4;
    is_own(answer($s[$_ - 1]), page("c$_"), "together $_") for 1 .. 4;
    is(get($p, code => 503, body => 'failed')->{body}, 'failed', 'an error');
};

# A page that had a lifetime and lost it is not kept for later.
$case{lifetime} = sub {
    my $p = '/lifetime/page';
    my ($a, $b) = (page('a'), page('b'));
    get($p, body => $a, line => ['Cache-Control: max-age=1']);
    is(stored($p), $a, 'stored at once');
    sleep(2.1);
    is_own(get($p, body => $b), $b, 'expired, and no lifetime any more');
    is(stored($p), '', 'dropped');
};

# What the worker is asked, and what not.
sub told {
    my ($path) = @_;
    sleep(0.2);
    open(my $fh, '<', $told) or return '';
    my @masks = map { m{^\Q$path\E ([0-9a-f]+)$} ? $1 : () } <$fh>;
    close($fh);
    return join(' ', map { $_ eq 'fffffffc' ? 'refreshed' : 'copy' } @masks);
}

$case{notify} = sub {
    my ($a, $b) = (page('a'), page('b'));
    # A visitor for whom the copy that worker_copy() writes is the right one.
    my @same = (req => ['Accept: text/html']);
    my ($p, $raw, $done) = ('/notify/page', '/notify/raw', '/notify/done');
    get($p, body => $a);
    is(told($p), '', 'the first visit: nothing');
    get($p, body => $a);
    is(told($p), 'copy', 'the page is stored: a copy is asked for');
    worker_copy($p);
    is_copy(get($p, body => $a, @same), 'the copy is here');
    get($p, body => $a, @same) for 1 .. 5;
    is(told($p), 'copy', 'the right copy: nothing more');
    is_copy(get($p, body => $a, req => ['Accept-Encoding: gzip']), 'a visitor who takes gzip');
    is(told($p), 'copy copy', 'the copy for that visitor is asked for');
    get($p, body => $b);
    is(told($p), 'copy copy', 'one other answer: nothing');
    get($p, body => $b);
    is(told($p), 'copy copy refreshed', 'the page changed');

    # No copy comes: asked again now and then, not at every visit.  But a page
    # that the worker looked at and left as it is, is done.
    get($raw, body => $a) for 1 .. 6;
    is(told($raw), 'copy', 'no copy yet');
    get($done, body => $a) for 1 .. 2;
    tool('--url', $done, '--worker_copy', '--noworker_mark', '--content', $a);
    get($done, body => $a);
    sleep(15.5);
    get($raw, body => $a) for 1 .. 4;
    is(told($raw), 'copy refreshed', 'asked once more after a while');
    get($done, body => $a) for 1 .. 4;
    is(told($done), 'copy', 'the worker has nothing to do for it');

    get("/notify/always", body => page($_)) for 1 .. 8;
    is(told('/notify/always'), '', 'a page that always differs: nothing');
};

$case{off} = sub {
    my $p = '/off/page';
    my $a = page('a');
    for my $i (1 .. 4) {
        is_own(get($p, body => $a), $a, "visit $i");
        is(stored($p), '', "visit $i: not stored");
    }
};

add_response_body_check(sub {
    my ($block, $body, $req_idx, $repeated_req_idx, $dry_run) = @_;
    return if $dry_run;
    my ($name) = $block->request =~ m{/ready-([\w-]+)};
    $case{$name}->();
});

sub config {
    my ($name, $directive) = @_;
    $directive //= 'pagespeed_html_compare on;';
    return <<"_EOC_";
server_name localhost;
pagespeed on;
pagespeed_cache_path /tmp/pspage-309/cache.vol;
$directive
location = /ready-$name {
    pagespeed off;
    return 200 "ready";
}
location /$name/ {
    proxy_pass http://127.0.0.1:$main::origin_port;
    proxy_set_header Accept-Encoding "";
}
_EOC_
}

run_tests();

__DATA__

=== TEST 1: the copy for the same page, the own page for another
--- config eval: main::config('basic')
--- request
GET /ready-basic
--- response_body chomp
ready
--- timeout: 120


=== TEST 2: only a copy made from exactly this page
--- config eval: main::config('stamp')
--- request
GET /ready-stamp
--- response_body chomp
ready
--- timeout: 120


=== TEST 3: every byte counts, however the page arrives
--- config eval: main::config('bytes')
--- request
GET /ready-bytes
--- response_body chomp
ready
--- timeout: 120


=== TEST 4: every header counts, and none of the stored ones goes out
--- config eval: main::config('headers')
--- request
GET /ready-headers
--- response_body chomp
ready
--- timeout: 120


=== TEST 5: requests that are not compared
--- config eval: main::config('requests')
--- request
GET /ready-requests
--- response_body chomp
ready
--- timeout: 120


=== TEST 6: slow, broken off and large answers
--- config eval: main::config('transfer')
--- request
GET /ready-transfer
--- response_body chomp
ready
--- timeout: 120


=== TEST 7: pages that change
--- config eval: main::config('differs')
--- request
GET /ready-differs
--- response_body chomp
ready
--- timeout: 120


=== TEST 8: pages that do not change
--- config eval: main::config('equal')
--- request
GET /ready-equal
--- response_body chomp
ready
--- timeout: 120


=== TEST 9: max-age=0
--- config eval: main::config('zero')
--- request
GET /ready-zero
--- response_body chomp
ready
--- timeout: 120


=== TEST 10: what the worker is asked
--- config eval: main::config('notify')
--- request
GET /ready-notify
--- response_body chomp
ready
--- timeout: 120


=== TEST 11: off
--- config eval: main::config('off', '')
--- request
GET /ready-off
--- response_body chomp
ready
--- timeout: 120


=== TEST 12: visitors at the same time
--- config eval: main::config('together')
--- request
GET /ready-together
--- response_body chomp
ready
--- timeout: 120


=== TEST 13: pages that are made for one visitor
--- config eval: main::config('itself')
--- request
GET /ready-itself
--- response_body chomp
ready
--- timeout: 120


=== TEST 14: no other reader uses the stored page
--- config eval: main::config('readers')
--- request
GET /ready-readers
--- response_body chomp
ready
--- timeout: 120


=== TEST 15: an expired page whose origin states no lifetime any more
--- config eval: main::config('lifetime')
--- request
GET /ready-lifetime
--- response_body chomp
ready
--- timeout: 120
