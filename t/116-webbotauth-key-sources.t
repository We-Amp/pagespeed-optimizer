# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

# Web Bot Auth and RSL-CAP with MORE THAN ONE key directory configured. Two
# directory hosts publish different keys under the same kid, and every case
# runs with the two hosts configured in both orders, so no result may depend
# on which directory is listed first.
#
# Web Bot Auth (observe-only label):
#   * a verified-bot entry that names the shared kid without a source names
#     no key: a request that says which directory its key is in (a
#     Signature-Agent that names a configured host) is "signed-agent", from
#     either directory
#   * without a Signature-Agent the shared kid is ambiguous -> "unknown"
#   * an entry written kid@host names the key from that directory only
#   * an entry keyed by the key's RFC 7638 thumbprint names that key without
#     any qualifier
#
# RSL-CAP (enforcement):
#   * an issuer pin written issuer@host accepts a token only when the key
#     that verified it comes from that host's directory
#   * a pin without a host, with two directories configured, accepts no token
#
# Two directories on ONE host (the worker publishes such a host in
# *_shared_directory_hosts): the host does not say which directory a key came
# from, so only a thumbprint entry names a key, and no pin accepts a token.
#
# One directory: an entry or a pin whose text ends in "@<that host>" keeps
# its meaning as a whole (a keyid, an issuer) and is also read as kid@host.
#
# A shared config that does not state the shared hosts at all (the key is
# missing): only a thumbprint entry is applied, and a pin accepts no token.
#
# The key stores are minted by webbotauth_sign_tool (two deterministic
# keypairs, --key-seed), playing the worker's role exactly like t/103 and
# t/104. Requires WEBBOTAUTH_SIGN_TOOL; skipped otherwise.

BEGIN {
    unless ($ENV{WEBBOTAUTH_SIGN_TOOL} && -x $ENV{WEBBOTAUTH_SIGN_TOOL}) {
        print "1..0 # SKIP WEBBOTAUTH_SIGN_TOOL not set or not executable\n";
        exit 0;
    }
}

# Everything this file writes goes under a directory of its own, new for
# each run and removed afterwards. Config blocks name it as
# $TEST_NGINX_WBA116_DIR; nginx workers must be able to read it.
BEGIN {
    require File::Temp;
    my $d = File::Temp::tempdir("wba-116-XXXXXX", TMPDIR => 1, CLEANUP => 1);
    chmod 0755, $d;
    $ENV{TEST_NGINX_WBA116_DIR} = $d;
}

# Pre-create the empty cache volumes (see t/103-webbotauth-valid.t).
BEGIN {
    system("bash t/seed-116.sh") == 0
        or die "Cache volume creation failed";
}

use Test::Nginx::Socket 'no_plan';
use File::Path qw(make_path);
use Digest::SHA qw(sha256);
use MIME::Base64 qw(encode_base64url);

my $tool = $ENV{WEBBOTAUTH_SIGN_TOOL};
my $dir  = $ENV{TEST_NGINX_WBA116_DIR};
my $host_a = "a.example.com";   # publishes the OTHER key (--key-seed=1)
my $host_b = "b.example.com";   # publishes the BOT key   (--key-seed=0)

sub tool {
    my ($args) = @_;
    my $out = qx($tool $args);
    die "sign tool failed ($args): rc=$?" if $? != 0;
    return $out;
}

# The RFC 7638 thumbprint of the bot key.
my ($x_bot) = tool("--emit=jwks --kid=x") =~ /"x":"([^"]+)"/;
die "no x in the sign tool's JWKS" unless defined $x_bot;
my $tp_bot = encode_base64url(
    sha256('{"crv":"Ed25519","kty":"OKP","x":"' . $x_bot . '"}'));

# --- Web Bot Auth: one config directory per configuration order ------------
my $wba_store = join('',
    tool("--emit=keystore --key-seed=1 --kid=shared-kid --directory-host=$host_a"),
    tool("--emit=keystore --key-seed=0 --kid=shared-kid --directory-host=$host_b"),
    tool("--emit=keystore --key-seed=1 --kid=pinned-kid --directory-host=$host_a"),
    tool("--emit=keystore --key-seed=0 --kid=pinned-kid --directory-host=$host_b"),
    tool("--emit=keystore --key-seed=0 --kid=$tp_bot --directory-host=$host_b"));
my %wba_hosts = (ab => "$host_a,$host_b", ba => "$host_b,$host_a");
for my $order (sort keys %wba_hosts) {
    make_path("$dir/$order");
    open(my $fh, '>', "$dir/$order/pagespeed-shared.conf") or die $!;
    print $fh <<"EOF";
version=1
web_bot_auth=true
web_bot_auth_verified_bots=shared-kid=examplebot,pinned-kid\@$host_b=pinnedbot,$tp_bot=thumbbot
web_bot_auth_directory_hosts=$wba_hosts{$order}
web_bot_auth_shared_directory_hosts=
EOF
    close($fh);
    open($fh, '>', "$dir/$order/pagespeed-webbotauth-keys.conf") or die $!;
    print $fh $wba_store;
    close($fh);
}

# Two directories on one host: the worker publishes the host as shared.
make_path("$dir/same");
open(my $same, '>', "$dir/same/pagespeed-shared.conf") or die $!;
print $same <<"EOF";
version=1
web_bot_auth=true
web_bot_auth_verified_bots=shared-kid=examplebot,pinned-kid\@$host_b=pinnedbot,$tp_bot=thumbbot
web_bot_auth_directory_hosts=$host_b
web_bot_auth_shared_directory_hosts=$host_b
EOF
close($same);
open($same, '>', "$dir/same/pagespeed-webbotauth-keys.conf") or die $!;
print $same $wba_store;
close($same);

# One directory, and an entry whose text ends in "@<its host>".
make_path("$dir/one");
open(my $one, '>', "$dir/one/pagespeed-shared.conf") or die $!;
print $one <<"EOF";
version=1
web_bot_auth=true
web_bot_auth_verified_bots=at-kid\@$host_b=atbot
web_bot_auth_directory_hosts=$host_b
web_bot_auth_shared_directory_hosts=
EOF
close($one);
open($one, '>', "$dir/one/pagespeed-webbotauth-keys.conf") or die $!;
print $one tool("--emit=keystore --key-seed=0 --kid=at-kid\@$host_b --directory-host=$host_b"),
    tool("--emit=keystore --key-seed=0 --kid=at-kid --directory-host=$host_b");
close($one);

# One directory, written by an optimizer that does not state which hosts
# carry several directories (the key is missing from the shared config).
make_path("$dir/old");
open(my $old, '>', "$dir/old/pagespeed-shared.conf") or die $!;
print $old <<"EOF";
version=1
web_bot_auth=true
web_bot_auth_verified_bots=shared-kid=examplebot,$tp_bot=thumbbot
web_bot_auth_directory_hosts=$host_b
EOF
close($old);
open($old, '>', "$dir/old/pagespeed-webbotauth-keys.conf") or die $!;
print $old $wba_store;
close($old);

# Mint request headers. With a directory host the request carries (and
# covers) a Signature-Agent that names it; without one it is signed over the
# classic derived components.
my $now = time();
sub signed {
    my ($seed, $kid, $agent_host) = @_;
    my $args = "--emit=headers --key-seed=$seed --kid=$kid --authority=localhost"
        . " --created=$now --tag=web-bot-auth";
    my $agent;
    if (defined $agent_host) {
        $agent = "\"https://$agent_host/.well-known/http-message-signatures-directory\"";
        $args .= " --components=\@authority,signature-agent"
            . " --field='signature-agent=$agent'";
    } else {
        $args .= " --method=GET --path=/t";
    }
    my $out = tool($args);
    my ($si) = $out =~ /^SIGINPUT=(.*)$/m;
    my ($s)  = $out =~ /^SIG=(.*)$/m;
    die "unexpected sign tool output: $out" unless defined $si && defined $s;
    my $hdrs = "Signature-Input: $si\nSignature: $s";
    $hdrs = "Signature-Agent: $agent\n$hdrs" if defined $agent;
    return $hdrs;
}

$::other_shared_a  = signed(1, "shared-kid", $host_a);
$::other_shared    = signed(1, "shared-kid", undef);
$::bot_shared_b    = signed(0, "shared-kid", $host_b);
$::bot_pinned_b    = signed(0, "pinned-kid", $host_b);
$::other_pinned_a  = signed(1, "pinned-kid", $host_a);
$::bot_thumbprint  = signed(0, $tp_bot, undef);
$::bot_at_whole    = signed(0, "at-kid\@$host_b", $host_b);
$::bot_at_kid      = signed(0, "at-kid", $host_b);

# --- RSL-CAP: issuer keys in one directory, another directory's key under
# --- the same kid ------------------------------------------------------------
my $iss = "issuer.example";
my $issuer_host = "issuer-keys.example.com";   # the issuer's key (--key-seed=0)
my $other_host  = "other-keys.example.com";    # another key      (--key-seed=1)
my $rsl_store = join('',
    tool("--emit=keystore --realm=rsl --key-seed=0 --kid=rsl-kid --directory-host=$issuer_host"),
    tool("--emit=keystore --realm=rsl --key-seed=1 --kid=rsl-kid --directory-host=$other_host"));
my %rsl = (
    "rsl-ab"    => ["$issuer_host,$other_host", "$iss\@$issuer_host"],
    "rsl-ba"    => ["$other_host,$issuer_host", "$iss\@$issuer_host"],
    "rsl-plain" => ["$other_host,$issuer_host", $iss],
    # two issuer directories on one host
    "rsl-same"  => ["$issuer_host", $iss, $issuer_host],
    # one directory, and a pin whose text ends in "@<its host>"
    "rsl-one"   => ["$issuer_host", "ops\@$issuer_host"],
    # one directory, shared hosts not stated (the key is left out)
    "rsl-old"   => ["$issuer_host", $iss, undef, 1],
);
make_path("$dir/www");
open(my $probe, '>', "$dir/www/probe") or die $!;
print $probe "ok\n";
close($probe);
for my $name (sort keys %rsl) {
    make_path("$dir/$name");
    open(my $fh, '>', "$dir/$name/pagespeed-shared.conf") or die $!;
    print $fh <<"EOF";
version=1
rsl_cap_enforcement=true
rsl_cap_directory_hosts=$rsl{$name}[0]
rsl_cap_requested_license=premium
rsl_cap_requested_scope=render
rsl_cap_issuer=$rsl{$name}[1]
EOF
    print $fh "rsl_cap_shared_directory_hosts="
        . (defined $rsl{$name}[2] ? $rsl{$name}[2] : "") . "\n"
        unless $rsl{$name}[3];
    close($fh);
    open($fh, '>', "$dir/$name/pagespeed-rslcap-keys.conf") or die $!;
    print $fh $rsl_store;
    close($fh);
}

sub token {
    my ($seed, $token_iss) = @_;
    $token_iss = $iss unless defined $token_iss;
    my $out = tool("--emit=rslcap --key-seed=$seed --kid=rsl-kid --iss=$token_iss"
        . " --license=premium --scope=render");
    my ($t) = $out =~ /^TOKEN=(.*)$/m;
    die "unexpected sign tool output: $out" unless defined $t;
    return $t;
}
$::T_ISSUER = token(0);   # signed by the issuer's key
$::T_OTHER  = token(1);   # same kid and iss, signed by the other directory's key
$::T_OPS_WHOLE = token(0, "ops\@$issuer_host");   # iss is the whole pin
$::T_OPS       = token(0, "ops");                 # iss without the host

no_shuffle();
log_level('warn');
run_tests();

__DATA__

=== TEST 1: an unqualified entry is not applied with two directories (key from host a); host a listed first
--- config
pagespeed on;
pagespeed_cache_path $TEST_NGINX_WBA116_DIR/ab/test-ps-116-ab-1.vol;

location /origin {
    pagespeed off;
    default_type text/html;
    return 200 "hello";
}
location /t {
    proxy_pass http://127.0.0.1:$server_port/origin;
    proxy_set_header Accept-Encoding "";
}
--- request
GET /t
--- more_headers eval
$::other_shared_a
--- error_code: 200
--- response_headers
x-verified-bot: signed-agent


=== TEST 2: a keyid two directories publish with different keys is unknown without a Signature-Agent; host a listed first
--- config
pagespeed on;
pagespeed_cache_path $TEST_NGINX_WBA116_DIR/ab/test-ps-116-ab-2.vol;

location /origin {
    pagespeed off;
    default_type text/html;
    return 200 "hello";
}
location /t {
    proxy_pass http://127.0.0.1:$server_port/origin;
    proxy_set_header Accept-Encoding "";
}
--- request
GET /t
--- more_headers eval
$::other_shared
--- error_code: 200
--- response_headers
x-verified-bot: unknown


=== TEST 3: an unqualified entry is not applied with two directories (key from host b); host a listed first
--- config
pagespeed on;
pagespeed_cache_path $TEST_NGINX_WBA116_DIR/ab/test-ps-116-ab-3.vol;

location /origin {
    pagespeed off;
    default_type text/html;
    return 200 "hello";
}
location /t {
    proxy_pass http://127.0.0.1:$server_port/origin;
    proxy_set_header Accept-Encoding "";
}
--- request
GET /t
--- more_headers eval
$::bot_shared_b
--- error_code: 200
--- response_headers
x-verified-bot: signed-agent


=== TEST 4: a qualified entry applies to its directory; host a listed first
--- config
pagespeed on;
pagespeed_cache_path $TEST_NGINX_WBA116_DIR/ab/test-ps-116-ab-4.vol;

location /origin {
    pagespeed off;
    default_type text/html;
    return 200 "hello";
}
location /t {
    proxy_pass http://127.0.0.1:$server_port/origin;
    proxy_set_header Accept-Encoding "";
}
--- request
GET /t
--- more_headers eval
$::bot_pinned_b
--- error_code: 200
--- response_headers
x-verified-bot: pinnedbot, ed25519-verified


=== TEST 5: a qualified entry does not apply to another directory; host a listed first
--- config
pagespeed on;
pagespeed_cache_path $TEST_NGINX_WBA116_DIR/ab/test-ps-116-ab-5.vol;

location /origin {
    pagespeed off;
    default_type text/html;
    return 200 "hello";
}
location /t {
    proxy_pass http://127.0.0.1:$server_port/origin;
    proxy_set_header Accept-Encoding "";
}
--- request
GET /t
--- more_headers eval
$::other_pinned_a
--- error_code: 200
--- response_headers
x-verified-bot: signed-agent


=== TEST 6: a thumbprint entry applies; host a listed first
--- config
pagespeed on;
pagespeed_cache_path $TEST_NGINX_WBA116_DIR/ab/test-ps-116-ab-6.vol;

location /origin {
    pagespeed off;
    default_type text/html;
    return 200 "hello";
}
location /t {
    proxy_pass http://127.0.0.1:$server_port/origin;
    proxy_set_header Accept-Encoding "";
}
--- request
GET /t
--- more_headers eval
$::bot_thumbprint
--- error_code: 200
--- response_headers
x-verified-bot: thumbbot, ed25519-verified


=== TEST 7: an unqualified entry is not applied with two directories (key from host a); host b listed first
--- config
pagespeed on;
pagespeed_cache_path $TEST_NGINX_WBA116_DIR/ba/test-ps-116-ba-1.vol;

location /origin {
    pagespeed off;
    default_type text/html;
    return 200 "hello";
}
location /t {
    proxy_pass http://127.0.0.1:$server_port/origin;
    proxy_set_header Accept-Encoding "";
}
--- request
GET /t
--- more_headers eval
$::other_shared_a
--- error_code: 200
--- response_headers
x-verified-bot: signed-agent


=== TEST 8: a keyid two directories publish with different keys is unknown without a Signature-Agent; host b listed first
--- config
pagespeed on;
pagespeed_cache_path $TEST_NGINX_WBA116_DIR/ba/test-ps-116-ba-2.vol;

location /origin {
    pagespeed off;
    default_type text/html;
    return 200 "hello";
}
location /t {
    proxy_pass http://127.0.0.1:$server_port/origin;
    proxy_set_header Accept-Encoding "";
}
--- request
GET /t
--- more_headers eval
$::other_shared
--- error_code: 200
--- response_headers
x-verified-bot: unknown


=== TEST 9: an unqualified entry is not applied with two directories (key from host b); host b listed first
--- config
pagespeed on;
pagespeed_cache_path $TEST_NGINX_WBA116_DIR/ba/test-ps-116-ba-3.vol;

location /origin {
    pagespeed off;
    default_type text/html;
    return 200 "hello";
}
location /t {
    proxy_pass http://127.0.0.1:$server_port/origin;
    proxy_set_header Accept-Encoding "";
}
--- request
GET /t
--- more_headers eval
$::bot_shared_b
--- error_code: 200
--- response_headers
x-verified-bot: signed-agent


=== TEST 10: a qualified entry applies to its directory; host b listed first
--- config
pagespeed on;
pagespeed_cache_path $TEST_NGINX_WBA116_DIR/ba/test-ps-116-ba-4.vol;

location /origin {
    pagespeed off;
    default_type text/html;
    return 200 "hello";
}
location /t {
    proxy_pass http://127.0.0.1:$server_port/origin;
    proxy_set_header Accept-Encoding "";
}
--- request
GET /t
--- more_headers eval
$::bot_pinned_b
--- error_code: 200
--- response_headers
x-verified-bot: pinnedbot, ed25519-verified


=== TEST 11: a qualified entry does not apply to another directory; host b listed first
--- config
pagespeed on;
pagespeed_cache_path $TEST_NGINX_WBA116_DIR/ba/test-ps-116-ba-5.vol;

location /origin {
    pagespeed off;
    default_type text/html;
    return 200 "hello";
}
location /t {
    proxy_pass http://127.0.0.1:$server_port/origin;
    proxy_set_header Accept-Encoding "";
}
--- request
GET /t
--- more_headers eval
$::other_pinned_a
--- error_code: 200
--- response_headers
x-verified-bot: signed-agent


=== TEST 12: a thumbprint entry applies; host b listed first
--- config
pagespeed on;
pagespeed_cache_path $TEST_NGINX_WBA116_DIR/ba/test-ps-116-ba-6.vol;

location /origin {
    pagespeed off;
    default_type text/html;
    return 200 "hello";
}
location /t {
    proxy_pass http://127.0.0.1:$server_port/origin;
    proxy_set_header Accept-Encoding "";
}
--- request
GET /t
--- more_headers eval
$::bot_thumbprint
--- error_code: 200
--- response_headers
x-verified-bot: thumbbot, ed25519-verified


=== TEST 13: two directories on one host: an unqualified entry is not applied
--- config
pagespeed on;
pagespeed_cache_path $TEST_NGINX_WBA116_DIR/same/test-ps-116-same-1.vol;

location /origin {
    pagespeed off;
    default_type text/html;
    return 200 "hello";
}
location /t {
    proxy_pass http://127.0.0.1:$server_port/origin;
    proxy_set_header Accept-Encoding "";
}
--- request
GET /t
--- more_headers eval
$::bot_shared_b
--- error_code: 200
--- response_headers
x-verified-bot: signed-agent


=== TEST 14: two directories on one host: a host-qualified entry is not applied
--- config
pagespeed on;
pagespeed_cache_path $TEST_NGINX_WBA116_DIR/same/test-ps-116-same-2.vol;

location /origin {
    pagespeed off;
    default_type text/html;
    return 200 "hello";
}
location /t {
    proxy_pass http://127.0.0.1:$server_port/origin;
    proxy_set_header Accept-Encoding "";
}
--- request
GET /t
--- more_headers eval
$::bot_pinned_b
--- error_code: 200
--- response_headers
x-verified-bot: signed-agent


=== TEST 15: two directories on one host: a thumbprint entry applies
--- config
pagespeed on;
pagespeed_cache_path $TEST_NGINX_WBA116_DIR/same/test-ps-116-same-3.vol;

location /origin {
    pagespeed off;
    default_type text/html;
    return 200 "hello";
}
location /t {
    proxy_pass http://127.0.0.1:$server_port/origin;
    proxy_set_header Accept-Encoding "";
}
--- request
GET /t
--- more_headers eval
$::bot_thumbprint
--- error_code: 200
--- response_headers
x-verified-bot: thumbbot, ed25519-verified


=== TEST 16: one directory: a keyid that ends in @host keeps its entry
--- config
pagespeed on;
pagespeed_cache_path $TEST_NGINX_WBA116_DIR/one/test-ps-116-one-1.vol;

location /origin {
    pagespeed off;
    default_type text/html;
    return 200 "hello";
}
location /t {
    proxy_pass http://127.0.0.1:$server_port/origin;
    proxy_set_header Accept-Encoding "";
}
--- request
GET /t
--- more_headers eval
$::bot_at_whole
--- error_code: 200
--- response_headers
x-verified-bot: atbot, ed25519-verified


=== TEST 17: one directory: the same entry read as kid@host
--- config
pagespeed on;
pagespeed_cache_path $TEST_NGINX_WBA116_DIR/one/test-ps-116-one-2.vol;

location /origin {
    pagespeed off;
    default_type text/html;
    return 200 "hello";
}
location /t {
    proxy_pass http://127.0.0.1:$server_port/origin;
    proxy_set_header Accept-Encoding "";
}
--- request
GET /t
--- more_headers eval
$::bot_at_kid
--- error_code: 200
--- response_headers
x-verified-bot: atbot, ed25519-verified


=== TEST 18: shared hosts not stated: an unqualified entry is not applied
--- config
pagespeed on;
pagespeed_cache_path $TEST_NGINX_WBA116_DIR/old/test-ps-116-old-1.vol;

location /origin {
    pagespeed off;
    default_type text/html;
    return 200 "hello";
}
location /t {
    proxy_pass http://127.0.0.1:$server_port/origin;
    proxy_set_header Accept-Encoding "";
}
--- request
GET /t
--- more_headers eval
$::bot_shared_b
--- error_code: 200
--- response_headers
x-verified-bot: signed-agent


=== TEST 19: shared hosts not stated: a thumbprint entry applies
--- config
pagespeed on;
pagespeed_cache_path $TEST_NGINX_WBA116_DIR/old/test-ps-116-old-2.vol;

location /origin {
    pagespeed off;
    default_type text/html;
    return 200 "hello";
}
location /t {
    proxy_pass http://127.0.0.1:$server_port/origin;
    proxy_set_header Accept-Encoding "";
}
--- request
GET /t
--- more_headers eval
$::bot_thumbprint
--- error_code: 200
--- response_headers
x-verified-bot: thumbbot, ed25519-verified


=== TEST 20: a qualified pin accepts a token verified with its directory's key (pinned host first)
--- config
pagespeed on;
pagespeed_cache_path $TEST_NGINX_WBA116_DIR/rsl-ab/test-ps-116-rsl-ab-1.vol;
root $TEST_NGINX_WBA116_DIR/www;
location = /probe { }
--- request
GET /probe
--- more_headers eval
"Authorization: $::T_ISSUER"
--- error_code: 200


=== TEST 21: a qualified pin rejects a token verified with another directory's key (pinned host first)
--- config
pagespeed on;
pagespeed_cache_path $TEST_NGINX_WBA116_DIR/rsl-ab/test-ps-116-rsl-ab-2.vol;
root $TEST_NGINX_WBA116_DIR/www;
location = /probe { }
--- request
GET /probe
--- more_headers eval
"Authorization: $::T_OTHER"
--- error_code: 401


=== TEST 22: a qualified pin accepts a token verified with its directory's key (pinned host second)
--- config
pagespeed on;
pagespeed_cache_path $TEST_NGINX_WBA116_DIR/rsl-ba/test-ps-116-rsl-ba-1.vol;
root $TEST_NGINX_WBA116_DIR/www;
location = /probe { }
--- request
GET /probe
--- more_headers eval
"Authorization: $::T_ISSUER"
--- error_code: 200


=== TEST 23: a qualified pin rejects a token verified with another directory's key (pinned host second)
--- config
pagespeed on;
pagespeed_cache_path $TEST_NGINX_WBA116_DIR/rsl-ba/test-ps-116-rsl-ba-2.vol;
root $TEST_NGINX_WBA116_DIR/www;
location = /probe { }
--- request
GET /probe
--- more_headers eval
"Authorization: $::T_OTHER"
--- error_code: 401


=== TEST 24: an unqualified pin accepts no token with two directories (key from the second host)
--- config
pagespeed on;
pagespeed_cache_path $TEST_NGINX_WBA116_DIR/rsl-plain/test-ps-116-rsl-plain-1.vol;
root $TEST_NGINX_WBA116_DIR/www;
location = /probe { }
--- request
GET /probe
--- more_headers eval
"Authorization: $::T_ISSUER"
--- error_code: 401


=== TEST 25: an unqualified pin accepts no token with two directories (key from the first host)
--- config
pagespeed on;
pagespeed_cache_path $TEST_NGINX_WBA116_DIR/rsl-plain/test-ps-116-rsl-plain-2.vol;
root $TEST_NGINX_WBA116_DIR/www;
location = /probe { }
--- request
GET /probe
--- more_headers eval
"Authorization: $::T_OTHER"
--- error_code: 401


=== TEST 26: two issuer directories on one host: a pin accepts no token
--- config
pagespeed on;
pagespeed_cache_path $TEST_NGINX_WBA116_DIR/rsl-same/test-ps-116-rsl-same-1.vol;
root $TEST_NGINX_WBA116_DIR/www;
location = /probe { }
--- request
GET /probe
--- more_headers eval
"Authorization: $::T_ISSUER"
--- error_code: 401


=== TEST 27: one issuer directory: a pin that ends in @host accepts iss equal to the whole pin
--- config
pagespeed on;
pagespeed_cache_path $TEST_NGINX_WBA116_DIR/rsl-one/test-ps-116-rsl-one-1.vol;
root $TEST_NGINX_WBA116_DIR/www;
location = /probe { }
--- request
GET /probe
--- more_headers eval
"Authorization: $::T_OPS_WHOLE"
--- error_code: 200


=== TEST 28: one issuer directory: the same pin read as issuer@host
--- config
pagespeed on;
pagespeed_cache_path $TEST_NGINX_WBA116_DIR/rsl-one/test-ps-116-rsl-one-2.vol;
root $TEST_NGINX_WBA116_DIR/www;
location = /probe { }
--- request
GET /probe
--- more_headers eval
"Authorization: $::T_OPS"
--- error_code: 200


=== TEST 29: one issuer directory: another issuer is rejected
--- config
pagespeed on;
pagespeed_cache_path $TEST_NGINX_WBA116_DIR/rsl-one/test-ps-116-rsl-one-3.vol;
root $TEST_NGINX_WBA116_DIR/www;
location = /probe { }
--- request
GET /probe
--- more_headers eval
"Authorization: $::T_ISSUER"
--- error_code: 401


=== TEST 30: shared hosts not stated: a pin accepts no token
--- config
pagespeed on;
pagespeed_cache_path $TEST_NGINX_WBA116_DIR/rsl-old/test-ps-116-rsl-old-1.vol;
root $TEST_NGINX_WBA116_DIR/www;
location = /probe { }
--- request
GET /probe
--- more_headers eval
"Authorization: $::T_ISSUER"
--- error_code: 401
