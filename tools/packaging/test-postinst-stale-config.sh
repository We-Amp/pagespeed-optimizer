#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
#
# Test for the stale-web-config check the optimizer deb/rpm maintainer
# scripts run before printing the post-install repoint warning (the
# ACTION REQUIRED half of the cold-start notice).
#
# The warning must be earned: it may fire only when a file the web server
# LOADS, or a file elsewhere in /etc/nginx that it may include, still names
# a pre-2.1 path (/var/lib/pagespeed*).
# Operator backups and package leftovers (*.bak*, *.dpkg-*, *.rpmsave,
# *.rpmnew, *.orig, *~) are never loaded, and under Debian's Apache
# layout *-available/ counts only through its *-enabled/ symlink -- so a
# stale .bak in conf-available/ must stay silent on a host whose live
# configuration is already current (a real upgrade warned on exactly
# that).  This test extracts the shipped helper from BOTH maintainer
# scripts and runs it against fixture trees, so what is asserted is what
# the packages install, not a copy of it.
#
# The helper's grep flags are GNU grep's (--exclude, -R following
# symlinks).  Every target distro and the packaging image ship GNU grep;
# a host without it re-executes this test inside debian:12, so the
# semantics under test are always the production ones.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

if ! grep --version 2>/dev/null | head -1 | grep -q '^grep (GNU grep)'; then
  command -v docker >/dev/null 2>&1 || {
    echo "error: host grep is not GNU grep and docker is unavailable;" >&2
    echo "error: run this test inside a Debian-family container" >&2
    exit 2
  }
  exec docker run --rm -v "$HERE/../..":/repo:ro -w /repo debian:12 \
    bash tools/packaging/test-postinst-stale-config.sh
fi

fails=0
check() { # label expected actual
  if [[ "$2" == "$3" ]]; then echo "ok: $1"
  else echo "FAIL: $1 -- expected [$2], got [$3]" >&2; fails=$((fails+1)); fi
}

OLD_PATH='ModPagespeedDaemonVolumePath /var/lib/pagespeed-optimizer/cache'
NEW_PATH='ModPagespeedDaemonVolumePath /var/cache/pagespeed-optimizer/v4/cache'

# ------------------------------------------- extract what the packages ship --
# The deb postinst is a quoted heredoc in build-optimizer-deb.sh; the rpm
# scriptlet is the %post..%preun span of the spec heredoc in
# build-optimizer-rpm.sh.  The spec heredoc is unquoted, so the source
# writes shell '$' as '\$' and a literal backslash as '\\'; both are
# unescaped here before comparison.
heredoc_body() { # file start-pattern -> heredoc content on stdout
  local start
  start="$(grep -n "$2" "$1" | head -1 | cut -d: -f1)"
  [[ -n "$start" ]] || return 1
  tail -n +"$((start + 1))" "$1" | sed -n '1,/^EOF$/p' | sed '$d'
}
helper_of() { # script text on stdin -> the ps_stale_web_config function
  sed -n '/^[[:space:]]*ps_stale_web_config() {/,/^[[:space:]]*}$/p' \
    | sed 's/^[[:space:]]*//'
}

deb_postinst="$(heredoc_body "$HERE/build-optimizer-deb.sh" \
  'cat > "\$staging/DEBIAN/postinst"')"
rpm_spec="$(heredoc_body "$HERE/build-optimizer-rpm.sh" \
  'cat > "\$top/SPECS/\$PKG.spec"')"
rpm_post="$(printf '%s\n' "$rpm_spec" | sed -n '/^%post$/,/^%preun$/p' \
  | sed '1d;$d' | sed 's/\\\\/\\/g; s/\\\$/$/g')"
deb_helper="$(printf '%s\n' "$deb_postinst" | helper_of)"
rpm_helper="$(printf '%s\n' "$rpm_post" | helper_of)"

check "deb postinst carries the scan helper" "nonempty" \
  "$([[ -n "$deb_helper" ]] && echo nonempty || echo empty)"
check "rpm %post carries the scan helper" "nonempty" \
  "$([[ -n "$rpm_helper" ]] && echo nonempty || echo empty)"
check "deb and rpm ship the same helper" "same" \
  "$([[ -n "$deb_helper" && "$deb_helper" == "$rpm_helper" ]] && echo same || echo differ)"
check "both searches of the deb helper exclude the six backup/leftover name patterns" "12" \
  "$(grep -o -- '--exclude=' <<<"$deb_helper" | wc -l | tr -d ' ')"
check "deb helper reads Apache through its *-enabled/ trees only" "1" \
  "$(grep -c 'apache2/conf-enabled apache2/sites-enabled apache2/mods-enabled' \
    <<<"$deb_helper" || true)"
check "deb helper follows links only in the nginx load paths" "5" \
  "$(sed -n '/for ps_dir in/,/; do$/p' <<<"$deb_helper" | grep -o 'nginx/' | wc -l | tr -d ' ')"
check "deb helper searches the rest of /etc/nginx without following links" "1 0" \
  "$(grep -c 'grep -q -r -I -D skip ' <<<"$deb_helper" || true) $(grep -A9 'grep -q -r ' <<<"$deb_helper" | grep -c -- ' -R' || true)"
check "deb gates the repoint warning on the scan" "1" \
  "$(grep -c 'if ps_stale_web_config; then' <<<"$deb_postinst" || true)"
check "rpm gates the repoint warning on the scan" "1" \
  "$(grep -c 'if ps_stale_web_config; then' <<<"$rpm_post" || true)"
check "deb gated block is the ACTION REQUIRED warning" "1" \
  "$(printf '%s\n' "$deb_postinst" \
    | sed -n '/if ps_stale_web_config; then/,/^[[:space:]]*fi$/p' \
    | grep -c 'ACTION REQUIRED' || true)"

# ------------------------------------------------- run the shipped helper ----
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
printf '%s\n' "$deb_helper" > "$tmp/helper.sh"
stale() { # fixture-root -> "stale" (warning fires) or "clean" (silent)
  sh -c '. "$1"; if ps_stale_web_config "$2"; then echo stale; else echo clean; fi' \
    _ "$tmp/helper.sh" "$1"
}

# The reported upgrade, verbatim: every enabled Apache file current, the
# only old-path file an operator backup in conf-available/.
fx="$tmp/backup-only"
mkdir -p "$fx/etc/apache2/conf-available" "$fx/etc/apache2/conf-enabled"
printf '%s\n' "$NEW_PATH" > "$fx/etc/apache2/conf-available/pagespeed-daemon.conf"
ln -s ../conf-available/pagespeed-daemon.conf \
  "$fx/etc/apache2/conf-enabled/pagespeed-daemon.conf"
printf '%s\n' "$OLD_PATH" \
  > "$fx/etc/apache2/conf-available/pagespeed-daemon.conf.bak-pre-rc7"
check "backup-only old paths stay silent (the reported upgrade)" "clean" \
  "$(stale "$fx")"

# The warning's positive: the enabled file (a symlink to its
# *-available/ target, as a2enconf lays it out) names the old path.
fx="$tmp/enabled-symlink"
mkdir -p "$fx/etc/apache2/conf-available" "$fx/etc/apache2/conf-enabled"
printf '%s\n' "$OLD_PATH" > "$fx/etc/apache2/conf-available/pagespeed-daemon.conf"
ln -s ../conf-available/pagespeed-daemon.conf \
  "$fx/etc/apache2/conf-enabled/pagespeed-daemon.conf"
printf '%s\n' "$OLD_PATH" \
  > "$fx/etc/apache2/conf-available/pagespeed-daemon.conf.bak-pre-rc7"
check "enabled file with old paths warns (symlinked a2enconf layout)" "stale" \
  "$(stale "$fx")"

# The same positive through mods-enabled/, where Debian's module config
# (the ModPagespeed* directives) is loaded from.
fx="$tmp/mods-enabled"
mkdir -p "$fx/etc/apache2/mods-available" "$fx/etc/apache2/mods-enabled"
printf '%s\n' "$OLD_PATH" > "$fx/etc/apache2/mods-available/pagespeed.conf"
ln -s ../mods-available/pagespeed.conf "$fx/etc/apache2/mods-enabled/pagespeed.conf"
check "mods-enabled file with old paths warns" "stale" "$(stale "$fx")"

# A scan error must not un-earn the warning: grep exits 2 when any entry
# in a scanned tree errors, and a dangling *-enabled/ symlink (the
# leftover of a removed package or a half-done edit) is a plausible one
# -- a genuinely stale enabled file beside it must still warn.
fx="$tmp/apache2-dangling"
mkdir -p "$fx/etc/apache2/conf-enabled"
printf '%s\n' "$OLD_PATH" > "$fx/etc/apache2/conf-enabled/pagespeed-daemon.conf"
ln -s ../conf-available/gone.conf "$fx/etc/apache2/conf-enabled/gone.conf"
check "dangling symlink cannot hide a stale enabled file" "stale" \
  "$(stale "$fx")"

# nginx loads nginx.conf, conf.d/, sites-enabled/, modules-enabled/ and default.d/
# by default;
# sites-available/ is read only when linked from sites-enabled/. The live config
# warns, dpkg leftovers do not.
fx="$tmp/nginx"
mkdir -p "$fx/etc/nginx"
printf '%s\n' "pagespeed_cache_path /var/cache/pagespeed-optimizer/v1/cache;" \
  > "$fx/etc/nginx/nginx.conf"
printf '%s\n' "pagespeed_cache_path /var/lib/pagespeed-optimizer/cache;" \
  > "$fx/etc/nginx/pagespeed.conf.dpkg-dist"
check "nginx dpkg leftover with old paths stays silent" "clean" "$(stale "$fx")"
printf '%s\n' "pagespeed_cache_path /var/lib/pagespeed-optimizer/cache;" \
  >> "$fx/etc/nginx/nginx.conf"
check "live nginx config with old paths warns" "stale" "$(stale "$fx")"

# Debian's nginx keeps sites in sites-available/ and loads them only
# through sites-enabled/ symlinks (same discipline as Apache's
# *-available/ split): a stale site whose symlink was removed is a
# disabled file nginx never reads, and the same file linked back in is
# live again.
fx="$tmp/nginx-sites"
mkdir -p "$fx/etc/nginx/sites-available" "$fx/etc/nginx/sites-enabled"
printf '%s\n' "pagespeed_cache_path /var/lib/pagespeed-optimizer/cache;" \
  > "$fx/etc/nginx/sites-available/mysite"
check "nginx disabled site in sites-available only stays silent" "clean" \
  "$(stale "$fx")"
ln -s ../sites-available/mysite "$fx/etc/nginx/sites-enabled/mysite"
check "nginx site linked from sites-enabled warns" "stale" "$(stale "$fx")"

# The rest of /etc/nginx is searched as well, for files that the
# configuration includes from an administrator's own place, without following
# links.
fx="$tmp/nginx-elsewhere"
stale_at() { # path below /etc/nginx -> what a file there with an old path gives
  rm -rf "$fx"
  mkdir -p "$fx/etc/nginx/conf.d" "$(dirname "$fx/etc/nginx/$1")"
  echo "user www-data;" > "$fx/etc/nginx/nginx.conf"
  printf '%s\n' "pagespeed_cache_path /var/lib/pagespeed-optimizer/cache;" \
    > "$fx/etc/nginx/$1"
  stale "$fx"
}
for at in conf.d/customer/a.conf snippets/pagespeed.conf pagespeed.inc \
    "own sites/a.conf"; do
  check "nginx $at with old paths warns" "stale" "$(stale_at "$at")"
done
for at in sites-available/a sites-disabled/a snippets/a.conf.bak \
    snippets/a.conf.dpkg-old snippets/a.conf~ conf.d.bak/a.conf \
    conf.d.bak-2026/a.conf sites-available.orig/a conf.d~/a.conf \
    snippets.rpmsave/a.conf snippets.rpmnew/a.conf snippets.dpkg-old/a.conf; do
  check "nginx $at with old paths stays silent" "clean" "$(stale_at "$at")"
done
check "nginx with old paths in no file stays silent" "clean" \
  "$(stale_at snippets/a.conf >/dev/null; : > "$fx/etc/nginx/snippets/a.conf"; stale "$fx")"
stale_at sites-available/a >/dev/null
mkdir -p "$fx/usr/lib/nginx/modules" "$fx/etc/nginx/snippets"
echo "/var/lib/pagespeed" > "$fx/usr/lib/nginx/modules/a.so"
ln -s ../../usr/lib/nginx/modules "$fx/etc/nginx/modules"
ln -s ../../../usr/lib/nginx/modules/a.so "$fx/etc/nginx/snippets/a.conf"
mkfifo "$fx/etc/nginx/snippets/a-fifo"
check "links and FIFOs in the rest of /etc/nginx are not read" "clean" "$(stale "$fx")"
stale_at sites-available/a >/dev/null
mkdir -p "$fx/etc/nginx/modules"
printf 'ELF\0/var/lib/pagespeed\0' > "$fx/etc/nginx/modules/a.so"
check "a binary file in the rest of /etc/nginx stays silent" "clean" "$(stale "$fx")"
stale_at snippets/a.conf >/dev/null
printf '# caf\351\npagespeed_cache_path /var/lib/pagespeed-optimizer/cache;\n' \
  > "$fx/etc/nginx/snippets/a.conf"
check "a comment that is not UTF-8 does not make a file binary" "stale" \
  "$(LC_ALL=C.UTF-8 stale "$fx")"

# RHEL httpd: the live conf.d file warns; rpm leftovers and editor
# backups (anywhere) do not.
fx="$tmp/httpd"
mkdir -p "$fx/etc/httpd/conf.d"
printf '%s\n' "$NEW_PATH" > "$fx/etc/httpd/conf.d/pagespeed.conf"
printf '%s\n' "$OLD_PATH" > "$fx/etc/httpd/conf.d/pagespeed.conf.rpmsave"
printf '%s\n' "$OLD_PATH" > "$fx/etc/httpd/conf.d/00-base.conf.rpmnew"
printf '%s\n' "$OLD_PATH" > "$fx/etc/httpd/conf.d/00-base.conf.orig"
printf '%s\n' "$OLD_PATH" > "$fx/etc/httpd/conf.d/00-base.conf~"
check "httpd rpmnew/rpmsave/orig/editor backups stay silent" "clean" \
  "$(stale "$fx")"
printf '%s\n' "$OLD_PATH" >> "$fx/etc/httpd/conf.d/pagespeed.conf"
check "live httpd config with old paths warns" "stale" "$(stale "$fx")"

# The optional second argument names the path to look for: the v2
# cache-path notice fires only while a loaded file still names it.
fx="$tmp/v2-needle"
mkdir -p "$fx/etc/nginx"
printf '%s\n' "pagespeed DaemonVolumePath /var/cache/pagespeed-optimizer/v4/cache;" \
  > "$fx/etc/nginx/nginx.conf"
needle() { sh -c '. "$1"; if ps_stale_web_config "$2" /var/cache/pagespeed-optimizer/v2; then echo stale; else echo clean; fi' _ "$tmp/helper.sh" "$1"; }
check "configured v4 path does not match the v2 needle" "clean" "$(needle "$fx")"
printf '%s\n' "pagespeed DaemonVolumePath /var/cache/pagespeed-optimizer/v2/cache;" \
  > "$fx/etc/nginx/nginx.conf"
check "configured v2 path matches the v2 needle" "stale" "$(needle "$fx")"
needle_v1() { sh -c '. "$1"; if ps_stale_web_config "$2" /var/cache/pagespeed-optimizer/v1; then echo stale; else echo clean; fi' _ "$tmp/helper.sh" "$1"; }
check "configured v2 path does not match the v1 needle" "clean" "$(needle_v1 "$fx")"
printf '%s\n' "pagespeed DaemonVolumePath /var/cache/pagespeed-optimizer/v1/cache;" \
  > "$fx/etc/nginx/nginx.conf"
check "configured v1 path matches the v1 needle" "stale" "$(needle_v1 "$fx")"
check "configured v1 path does not match the v2 needle" "clean" "$(needle "$fx")"

# The notice itself, with the shipped loop: one line, the same in deb and rpm.
notice() { # script-text, root -> what it prints
  { cat "$tmp/helper.sh"
    printf '%s\n' "$1" | sed -n '/^ *for ps_old in /,/^ *done$/p' \
      | sed "s#%{name}#pagespeed-optimizer#; s#ps_stale_web_config / #ps_stale_web_config $2 #"
  } > "$tmp/notice.sh"
  sh "$tmp/notice.sh"
}
fx="$tmp/notice"
mkdir -p "$fx/etc/apache2/conf-enabled"
printf '%s\n' "ModPagespeedDaemonVolumePath /var/cache/pagespeed-optimizer/v3/cache" \
  > "$fx/etc/apache2/conf-enabled/pagespeed_daemon.conf"
out="$(notice "$deb_postinst" "$fx")"
check "deb and rpm print the same notice" "$out" "$(notice "$rpm_post" "$fx")"
check "the notice is one line" "1" "$(grep -c . <<<"$out" || true)"
check "the notice does not demand action for a file the module package updates" "0" \
  "$(grep -c 'ACTION REQUIRED' <<<"$out" || true)"
check "it says who updates the file, what to change and what to restart" "1" \
  "$(grep 'updates pagespeed_daemon.conf itself if you did not edit it; if you did, change v3 to v4' <<<"$out" \
    | grep -c 'restart the web server, and after it pagespeed-optimizer' || true)"
printf '%s\n' "ModPagespeedDaemonVolumePath /var/cache/pagespeed-optimizer/v4/cache" \
  > "$fx/etc/apache2/conf-enabled/pagespeed_daemon.conf"
check "no notice for the current path" "" "$(notice "$deb_postinst" "$fx")"

# A host with no web-server configuration at all: nothing to warn about.
fx="$tmp/no-webserver"
mkdir -p "$fx/etc"
check "no web-server configuration stays silent" "clean" "$(stale "$fx")"

# A FIFO between the files is skipped, not waited for.
fx="$tmp/fifo"
mkdir -p "$fx/etc/nginx/conf.d"
mkfifo "$fx/etc/nginx/conf.d/a-fifo"
check "a FIFO in the configuration does not block the scan" "clean" "$(stale "$fx")"

# A failing `systemctl daemon-reload` must not abort configuration: run
# the shipped systemd block (deb under set -e, rpm %post) with a fake
# systemctl whose daemon-reload exits 1, and require the later steps ran.
fake="$tmp/fakebin"
mkdir -p "$fake"
cat > "$fake/systemctl" <<'SH'
#!/bin/sh
echo "$*" >> "$SYSTEMCTL_LOG"
[ "$1" = daemon-reload ] && exit 1
exit 0
SH
chmod +x "$fake/systemctl"
reload_case() { # label script-text -> logs the calls, checks restart ran
  local body
  body="$(printf '%s\n' "$2" \
    | sed -n '/^if \[ -d \/run\/systemd\/system \]; then$/,/^fi$/p' \
    | sed "s#/run/systemd/system#$tmp#; s/\$PKG/pagespeed-optimizer/g")"
  printf '#!/bin/sh\nset -e\n%s\necho done\n' "$body" > "$tmp/systemd-block.sh"
  : > "$tmp/systemctl.log"
  out="$(SYSTEMCTL_LOG="$tmp/systemctl.log" PATH="$fake:$PATH" \
    sh "$tmp/systemd-block.sh" configure 2>&1)" || out="aborted"
  check "$1: failing daemon-reload does not abort" "done" "$(tail -n 1 <<<"$out")"
  check "$1: restart still runs after failing daemon-reload" "1" \
    "$(grep -c '^restart pagespeed-optimizer.service$' "$tmp/systemctl.log" || true)"
}
reload_case "deb postinst" "$deb_postinst"
reload_case "rpm %post" "$rpm_post"

# --------------------------------------- old cache directories after upgrade --
# The shipped functions and loop, with the absolute paths moved under a
# fixture root, this user in the place of the daemon's, and a fake runuser that
# logs the call and empties the directory when EMPTY is set (what the daemon
# binary removes is tested with it).
reclaim_block() { # script text on stdin -> the functions and the loop
  sed -n '/^ps_path_in_use() {/,/^}$/p; /^ps_reclaim_cache_dir() {/,/^}$/p; /^ *for ps_gen in /,/^ *done$/p' \
    | sed 's/^  \(for ps_gen\|done\)/\1/'
}
deb_reclaim="$(printf '%s\n' "$deb_postinst" | reclaim_block)"
rpm_reclaim="$(printf '%s\n' "$rpm_post" | reclaim_block)"
check "deb and rpm ship the same old-directory step" "same" \
  "$([[ -n "$deb_reclaim" && "$(tr -d ' ' <<<"$deb_reclaim")" == "$(tr -d ' ' <<<"$rpm_reclaim")" ]] \
    && echo same || echo differ)"
check "the old-directory step deletes nothing recursively" "0" \
  "$(grep -cE '(^|[[:space:];&|])rm[[:space:]]' <<<"$deb_reclaim" || true)"

cat > "$fake/runuser" <<'SH'
#!/bin/sh
echo "$*" >> "$RUNUSER_LOG"
if IFS= read -r line; then echo "stdin: $line" >> "$RUNUSER_LOG"; fi
for dir; do :; done
[ -z "$EMPTY" ] || rm -f "$dir"/*
exit "${RUNUSER_RC:-0}"
SH
chmod +x "$fake/runuser"
reclaim_fixture() { # name -> a root with v1 to v3, each with one file
  fx="$tmp/reclaim-$1"
  cache="$fx/var/cache/pagespeed-optimizer"
  mkdir -p "$fx/etc/nginx" "$fx/etc/default" "$cache/v1" "$cache/v2" \
    "$cache/v3" "$cache/v4"
  for d in v1 v2 v3 v4; do echo x > "$cache/$d/cache.gen"; done
}
run_reclaim() { # [daemon-user] -> output; the directories left, in $left
  printf 'set -e\n%s\necho done\n' "$deb_reclaim" \
    | sed "s#timeout -k 5 30 #timeout -k 1 2 #; s#/etc/#$fx/etc/#g; s#/usr/local/#$fx/usr/local/#g; s#/var/cache/#$fx/var/cache/#g; s#-user pagespeed #-user ${1:-$(id -un)} #" \
    > "$tmp/reclaim.sh"
  : > "$tmp/runuser.log"
  out="$(RUNUSER_LOG="$tmp/runuser.log" PATH="$fake:$PATH" sh "$tmp/reclaim.sh" 2>&1 <<<"typed")" \
    || out="aborted"
  left="$(cd "$cache" && echo *)"
}
export EMPTY=1 RUNUSER_RC=0

reclaim_fixture all
run_reclaim
check "emptied old directories are removed, the current one stays" "v4" "$left"
check "the current directory is never passed to the reclaim" "0" \
  "$(grep -c '/v4' "$tmp/runuser.log" || true)"
check "the reclaim runs as the daemon user" "3" \
  "$(grep -c '^-u pagespeed -- /usr/bin/pagespeed-optimizer --reclaim-cache-dir ' "$tmp/runuser.log" || true)"

check "the reclaim does not read the caller's input" "0" \
  "$(grep -c '^stdin:' "$tmp/runuser.log" || true)"

reclaim_fixture refused
EMPTY="" RUNUSER_RC=1 run_reclaim
check "a refusal does not abort the script" "done" "$(tail -n 1 <<<"$out")"
check "a directory that is not empty stays" "v1 v2 v3 v4" "$left"

reclaim_fixture named
echo "pagespeed DaemonVolumePath $cache/v3/cache;" > "$fx/etc/nginx/nginx.conf.bak"
printf '# CACHE_DIR=%s\nCACHE_DIR=%s\n' "$cache/v1" "$cache/v2" \
  > "$fx/etc/default/pagespeed-optimizer"
# A search that opened this would wait for a writer.
mkfifo "$fx/etc/nginx/a-fifo"
run_reclaim
check "directories a configuration names stay, a comment in the service settings does not count" \
  "v2 v3 v4" "$left"
check "their files stay too" "2" \
  "$(ls "$cache/v2/cache.gen" "$cache/v3/cache.gen" 2>/dev/null | wc -l | tr -d ' ')"
check "and the reason is printed" "2" \
  "$(grep -c 'a configuration file still names it' <<<"$out" || true)"

# Fedora and RHEL: /etc/httpd has links to logs, modules and run-time files.
# What those name is not configuration; an administrator's own directory is.
reclaim_fixture httpd-links
mkdir -p "$fx/etc/httpd/conf.d" "$fx/var/log/httpd" "$fx/var/lib/httpd" "$fx/run/httpd"
echo "ServerName localhost" > "$fx/etc/httpd/conf.d/site.conf"
for d in log/httpd lib/httpd; do echo "$cache/v3/cache" > "$fx/var/$d/file"; done
echo "$cache/v3/cache" > "$fx/run/httpd/file"
ln -s ../../var/log/httpd "$fx/etc/httpd/logs"
ln -s ../../var/lib/httpd "$fx/etc/httpd/state"
ln -s ../../run/httpd "$fx/etc/httpd/run"
ln -s gone "$fx/etc/httpd/conf.d/dangling.conf"
run_reclaim
check "links in /etc/httpd are not searched" "v4" "$left"
reclaim_fixture httpd-own
mkdir -p "$fx/etc/httpd/my sites"
echo "ModPagespeedDaemonVolumePath $cache/v3/cache" > "$fx/etc/httpd/my sites/a.conf"
run_reclaim
check "an own directory in /etc/httpd is searched" "v3 v4" "$left"

# A search that does not finish: every directory stays, after one time limit.
# This grep takes the place of one that keeps reading.
cat > "$fake/grep" <<SH
#!/bin/sh
case " \$* " in *" -R "*) [ -z "\$SLOW_GREP" ] || { echo x >> "$tmp/slow.log"; sleep 10; exit 1; } ;; esac
exec "$(command -v grep)" "\$@"
SH
chmod +x "$fake/grep"
reclaim_fixture slow
: > "$tmp/slow.log"
SLOW_GREP=1 run_reclaim
check "directories stay when the search does not finish" "v1 v2 v3 v4" "$left"
check "nothing runs for them either" "0" "$(wc -l < "$tmp/runuser.log" | tr -d ' ')"
check "that reason is printed" "3" \
  "$(grep -c 'did not finish within 30 seconds' <<<"$out" || true)"
check "and only one search is waited for" "1" "$(wc -l < "$tmp/slow.log" | tr -d ' ')"
fx="$tmp/stale-slow"
mkdir -p "$fx/etc/nginx"
echo "$OLD_PATH" > "$fx/etc/nginx/nginx.conf"
sed 's/timeout -k 5 30 /timeout -k 1 2 /' "$tmp/helper.sh" > "$tmp/helper-short.sh"
check "the stale-path scan has a time limit too" "clean 1" \
  "$(SLOW_GREP=1 PATH="$fake:$PATH" sh -c '. "$1"
    if ps_stale_web_config "$2"; then echo stale; else echo "clean ${ps_scan_ended:-}"; fi' \
    _ "$tmp/helper-short.sh" "$fx")"
# The same for the rest of /etc/nginx, with a grep that ignores the first signal.
cat > "$fake/grep" <<SH
#!/bin/sh
case " \$* " in *snippets*|*" -r "*) trap '' TERM; exec sleep 20 ;; esac
exec "$(command -v grep)" "\$@"
SH
echo "user www-data;" > "$fx/etc/nginx/nginx.conf"
mkdir -p "$fx/etc/nginx/snippets"
echo "$OLD_PATH" > "$fx/etc/nginx/snippets/a.conf"
started=$SECONDS
check "a grep that ignores SIGTERM is ended too" "clean 1" \
  "$(PATH="$fake:$PATH" sh -c '. "$1"
    if ps_stale_web_config "$2"; then echo stale; else echo "clean ${ps_scan_ended:-}"; fi' \
    _ "$tmp/helper-short.sh" "$fx")"
check "and within the time limit" "yes" \
  "$([[ $((SECONDS - started)) -lt 10 ]] && echo yes || echo "$((SECONDS - started)) s")"
rm "$fake/grep"

reclaim_fixture symlink
mv "$cache/v3" "$fx/elsewhere"
ln -s "$fx/elsewhere" "$cache/v3"
run_reclaim
check "a symlink stays" "v3 v4" "$left"
check "and is not followed" "x" "$(cat "$fx/elsewhere/cache.gen" 2>/dev/null)"

reclaim_fixture foreign
run_reclaim nobody
check "directories of another user stay" "v1 v2 v3 v4" "$left"
check "nothing runs for them" "0" "$(wc -l < "$tmp/runuser.log" | tr -d ' ')"
unset EMPTY RUNUSER_RC

if [[ "$fails" -gt 0 ]]; then
  echo "test-postinst-stale-config: $fails FAILURE(S)" >&2
  exit 1
fi
echo "test-postinst-stale-config: all checks passed"
