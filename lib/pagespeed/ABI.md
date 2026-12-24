# The `ps_*` C ABI: versioning rules and how they are enforced

This document describes how the project versions and checks the library. It is
not a support or compatibility guarantee to outside consumers.

`lib/pagespeed` is loaded by front ends and by the .NET package, which may be
built at a different time, by a different toolchain, against a different copy of
`pagespeed.h` than the one in this tree. The rules below are how the project
versions its changes across that gap: a change that is obviously fine when you
can see both sides at once is not fine when one side was compiled a year ago.

These rules apply now; no pre-1.0 exemption remains.

## What is part of the ABI

- Every function declared `PS_EXPORT` in `pagespeed.h`, and its exact signature.
- Every published `struct`: its size, and the offset of every field in it.
- Every published `enum` value, and every `#define`d constant that crosses the
  boundary (`PS_CC_ORIGIN_*`, `PS_FLAG_*`, `PS_SENTINEL_*`).
- The three export lists — `symbols.lds` (Linux), `symbols.exp` (macOS),
  `symbols.def` (Windows). A function declared in the header but missing from
  an export list **does not exist** on that platform: it links, it ships, and
  it fails at `dlsym` time on the consumer's machine.

## Versioning

`PS_API_VERSION_{MAJOR,MINOR,PATCH}` in `pagespeed.h`.

| Change | Bump |
|---|---|
| Remove or rename an exported symbol | MAJOR |
| Change an exported function's signature | MAJOR |
| Move, resize or reinterpret a field in a published struct | MAJOR |
| Change a published constant's value | MAJOR |
| Add an exported symbol | MINOR |
| Append a field to a struct that carries `struct_size` | MINOR |
| Anything invisible from outside | PATCH |

A version counter is the one exception to the constant rule: `PS_HTML_COOKIE_LIST_VERSION` exists to change, and raising it is not a MAJOR change, because `ps_html_policy_stamp` accepts any value a caller passes, compares it with nothing, and mixes the library's own copy into every stamp: a call with an older value is not refused, and the caller's pages are recorded again once. Lowering it or reusing a value is an incompatible change.

On Linux the export list is a versioned symbol map: symbols first exported at
1.2 live in the `PAGESPEED_1.2` node, which inherits `PAGESPEED_1.0`. New
symbols go in a new node, and existing nodes are not edited within a MAJOR
version.

Under these rules `DT_SONAME` stays `libpagespeed.so` within a MAJOR version; a
MAJOR bump changes it, which is what allows a 1.x and a 2.x consumer to coexist
on one host instead of one of them silently getting the wrong library.

## Growing a struct

Published structs carry `struct_size` as their first field. The **caller** sets
it to `sizeof` as the caller's build sees it, and the library reads only that
many bytes. Under this scheme an old caller against a new library gets zeros for
fields it never heard of, and a new caller against an old library has its tail
ignored.

Two rules make it hold:

1. **Append only.** Never insert, never reorder, never widen in place. A field
   added at the end costs nothing; a field added in the middle silently
   re-points every field after it for every consumer that has not recompiled.
2. **Zero means "not supplied", and must be safe.** A caller that never heard
   of a field passes zero for it, so zero has to mean the old behaviour. If the
   natural zero would mean something dangerous, the field needs a different
   encoding — not a comment telling people to set it.

A related trap, worth stating because it is easy to walk into: an
`..._init(&s)` function that clears `sizeof(*s)` writes the **library's** idea
of the size into the **caller's** buffer. The moment the struct grows, that
initializer runs off the end of every consumer that has not been rebuilt.
Take the size as an argument instead — `ps_write_params_init_sized`,
`ps_freshness_config_init_sized` — and use the `_auto` macros at the call site
so the size comes from the caller's own type and cannot drift:

```c
ps_write_params_init_auto(&params);       /* not ps_write_params_init */
ps_freshness_config_init_auto(&config);
```

`ps_write_params_init` is kept; removing it would be a MAJOR change under the
table above. It clears only the prefix that existed when it was the only option,
so callers built against that prefix are not written past, and it silently
ignores every field added since — see its header comment.

**Resolution (PS_API 1.9).** The three legacy initializers now follow the rule.
`ps_cache_config_init`, `ps_html_config_init` and `ps_critical_css_config_init`
write their PS_API 1.8 prefix (48, 128, and 88 bytes respectively), pinned by
constants so future struct growth forces a developer decision. Sized entry
points `ps_html_config_init_sized` and `ps_critical_css_config_init_sized`
complete the set alongside `ps_cache_config_init_sized`. Any NEW struct takes
the size as an argument from the start.

## Constraints that are part of the interface, not just the signature

A signature says what you may call. It does not say what the library is
serialising against, and an embedder cannot infer that from a header. Where an
entry point has a concurrency or lifetime constraint that the caller has to
honour, it is documented **on that entry point** in `pagespeed.h`, in the same
place a reader is already looking, and it is treated as part of the ABI: it may
not be weakened without the same care as a signature change, because a caller
built against that documented behaviour is exactly as broken by removing it.

The first example is `ps_cache_write_original`, which carries two such
constraints. The engine's purge fencing is internal to the optimizer process —
it stops the optimizer's own tasks from writing across a purge, and it cannot
see an embedder's write at all. So an embedder-written durable original is not
fenced against a concurrent purge of the same URL, and the header says so rather
than leaving the caller to assume the engine's purge fencing covers them.
Closing that gap later would be a *strengthening*, which these rules treat as a
compatible change.

The second is its **replacement scope**, recorded for the same reason the
sidecar's is (below): re-recording replaces for a single writer per URL, a
read always returns the most recent original, and concurrent writers can
accumulate superseded originals bounded by the storage layer's chain ceiling.
It is stated narrow deliberately, so that the storage advance which makes
replacement unconditional is a strengthening. Two things are specific to this
class and belong in this document rather than in a release note: a superseded
node here holds a whole response body, so accumulation costs volume as well as
depth — and the retained superseded copies are the OLDEST ones, reclaimed
only by normal volume eviction; and because the write is STREAMING, the previous original is removed
when the call is made while the new one exists only at close, so an abandoned
stream, one whose close the storage layer refuses (chain ceiling, out of
space), or a size-capped stream leaves the URL with no original. That window
is a miss, never wrong bytes — but a caller that would rather keep a stale original has
to check for one itself.

`ps_cache_write_headers_sidecar` carries the same purge constraint and three
of its own.

**The admission decision is the library's, not the caller's.** It takes the
response's complete header set and decides what may be stored, because the thing
being decided — whether a header's value depends on the request — is not safe to
re-decide per consumer. An embedder cannot widen it, and a future version
narrowing what it accepts is not a signature change but IS a behaviour change a
caller can observe, so it is treated as part of the documented interface.

**Replacement is scoped to a single writer per URL, and the scope is stated so
that, under these rules, it is only ever widened.** A read always returns the
most recent block; with one writer per URL a re-store replaces; with concurrent
writers superseded blocks can accumulate, bounded by the storage layer's chain
ceiling. This is what ships, and it is written that way deliberately: behaviour
documented as unconditional and narrowed later is exactly what this document
forbids, whereas the reverse — the next storage-layer advance making replacement
unconditional — is a strengthening, a compatible change under these rules.

**The payload's format-version range is part of the ABI, not an internal
detail.** Embedders read this class with `ps_cache_read_alternate` +
`ps_read_content` and must receive the *whole* blob, first byte included. They
do, because entry metadata and this payload cannot be confused: entry-metadata
versions start at 3, this class's format version is constrained below it
(asserted at compile time in `lib/cache/headers_sidecar.cc`), so the metadata
parse never consumes a prefix of a sidecar payload. That constraint is the
reason the C surface needs no separate payload accessor — and therefore it may
not be relaxed without either giving the class one or breaking every consumer
that reads it the documented way. It costs the class one spare version value
(2), which PS_API 1.13 spends on the paired form below; a class that needs a
third takes a new id, which is cheaper than the alternative.

**Pairing (PS_API 1.13).** `ps_cache_write_headers_sidecar_site` can bind a
block to the durable original it belongs to, by that original's
`origin_html_hash` stamp, and stores it as payload format 2: format 1 with the
32-byte hash after the version byte. A reader that knows only format 1 reads a
paired block as absent, which is the safe answer. `ps_headers_sidecar_read`
parses either format into an owned block, and `ps_header_block_pairing` tells
a block that belongs to the stored original from one that does not. Unpaired
is a window by design, not a fault: a re-store writes the new block before the
new original. A paired block may carry no field.

The site-scoped HTML store surface (PS_API 1.13) carries three more
constraints of this kind.

**`ps_cache_remove_site` is not fenced against the optimizer.** A derivation
already in flight for the key can write its Markdown copy after the removal
returns. That copy is bound to the removed original's hash, so it is not served
unless the original is stored again with identical bytes, and in that case
serving it is correct.

**The withheld marker is never readable as a page.** `PS_SENTINEL_MARKDOWN_WITHHELD`
is sentinel-shaped, so no selection read returns it, and no exact-id reader of
another class asks for it; the generic sentinel write refuses it. A durable
original written for the key removes the key's marker in the same call. The id
is reserved for the optimizer's own writer and may never be reused.

**The per-site purge epoch is a max-merge, clamped to the present, and it
lives outside the volume.** It is one file per site,
`<volume_path>.purge-epoch.<site>` (64 lowercase hex), holding one
fixed-width record: `pspe1 ` plus 20 zero-padded decimal digits plus `\n`,
27 bytes. The file is updated in place, never renamed or replaced:

- A writer opens it, creating it 0660 if absent. The setgid cache directory
  gives it the cache group.
- It takes an exclusive advisory lock on one byte far past the record:
  `fcntl(F_SETLK)` on POSIX, `LockFileEx` on Windows. On Windows, byte-range
  locks are mandatory, so a lock on the record's own bytes would block its
  own reads and writes. The wait is bounded at about 2 seconds and then the
  write is `PS_ERR_IO`.
- It reads the record and, only for a larger value, writes the whole record
  at offset 0 and flushes it.
- Readers take a shared lock on the same byte. A process-wide mutex covers
  threads, since POSIX record locks belong to the process.

Because no directory entry changes after the first write, any user of the
cache group can update the file, also in the sticky cache directory where a
rename over another user's file would be refused. A power-loss tear of the
first write (or of a repair) leaves a record that does not parse; a tear of
an overwrite leaves a well-formed record that is never below the previous
value, since both are zero-padded to one width and the new one is larger.
The epoch never decreases: a stored value in the future (such a tear, or a
write made while the clock ran fast) is returned as it is and kept by every
later write, so it over-fences until the clock passes it, by design; lowering
it would un-purge entries stored under the fast clock. A value more than 5
seconds in the future is refused on write.

The epoch record has three documented properties:

- a lower value never replaces a higher one, across threads, processes and
  users of the cache group;
- a missing file reads 0, and any other read result than `PS_OK`
  (`PS_ERR_CORRUPTED`, `PS_ERR_IO`, anything) means "treat the whole site as
  purged", with the out-parameter left untouched. The next write replaces a
  corrupted record with the larger of its value and the current time;
- the record cannot be reclaimed. It is outside the volume because the
  volume's reclamation (per-stripe logs, full directory buckets, chain
  carry-forward) has no ordering against the entries the epoch fences, so a
  record inside it could vanish while older entries survive.

It is deliberately NOT keyed by the volume generation. A recreated volume
holds no entry from before, and the epoch only fences entries stored at or
before it, so an epoch that outlives a recreate can only fence more than
needed until the next store (fail closed), and a missing one fences nothing
the new volume holds. Keying by generation would instead lose the epoch on
any generation change that is not a recreate.

**Removal is per process for the RAM tier.** `ps_cache_remove_site` (like
`ps_cache_remove`) removes the key from the volume and evicts this process's
RAM-tier copies of it, so no later read in this process returns them.
Another process's RAM tier is its own: a peer can keep answering from a copy
it already holds. A caller whose correctness depends on a removal (a purge)
must therefore fence its peers itself, for example with the purge epoch
above, rather than rely on the removal reaching them.

**Legacy sidecar readers fail closed on the paired format.** The C++
`ParseHeadersSidecar` (fields only, used by the in-tree replay paths) reads a
format-2 block as absent, because it cannot check the pairing; a replay that
needs a block then falls through. Pairing-aware readers use
`ParseHeadersSidecarBlock` (and `ps_headers_sidecar_read` through the C API).

The HTML cacheability report entry points (`ps_html_store_classify`,
`ps_html_decision_format`, `ps_html_store_reason_name`, PS_API 1.12) are pure
functions of their arguments, and that is part of the documented behaviour: they
take no cache handle, perform no I/O, read no clock (the caller passes the
time), keep no state, and never touch the last-error message. No struct crosses
the boundary, so there is no layout to pin: inputs are scalars and the same
parallel `names`/`values` arrays the sidecar takes, outputs are out-parameters
and caller buffers. They decide and report; nothing in this API writes or serves
cached HTML.

**The numeric values are part of the interface.** The action returned (0 refuse,
3 would store, 4 would store without notify; 1 and 2 are reserved, so no value
means "store"), the reason integers (the closed name set returned by
`ps_html_store_reason_name`), the flag bits, and the mode values 0 and 1 are all
part of the ABI: changing one is a MAJOR change under the table above. A new
reason is appended at the end of its set and is a MINOR change; a caller must
treat a reason it does not know as "refused", which is how the library itself
treats an out-of-range value it is handed (`NULL` from the name function).
Reordering or renumbering is a MAJOR change.

`ps_html_store_classify` also reads the page's head: a Content-Security-Policy
nonce in a `<meta>` gives `nonce_csp`, and a `body_prefix` that ends before the
head does gives `incomplete`. So a caller passes the whole head, best the whole
body up to 1 MiB. No value, name or layout changed.

**The policy's strictness is the library's, not the caller's.** A page would be
stored only on an explicit lifetime or a validator, never on a heuristic one; a
request with credentials, or with `Cache-Control: no-store`, is refused;
a request with a blocking cookie passes only under the explicit-public
policy (request bit 16, PS_API 1.15) and when the response is explicitly
`public` or carries a valid `s-maxage`; a response that sets a cookie, `private`
or `no-store`, and a `Vary` beyond `Accept-Encoding` are refused; a body with a
per-client marker is refused with that reason in every mode; two `max-age` (or two
`s-maxage`) directives, or two `Expires` lines, count as lifetime 0. The
`request_flags` word of `ps_html_store_classify` carries the request facts
(1 has authorization, 2 authenticated user, 4 has a blocking cookie, 8
request no-store, 16 explicit-public policy). None of that is configurable per call, for the reason the sidecar's
allowlist is not: what makes a page personal is not safe to re-decide per
consumer. Narrowing it later is observable and is treated as an incompatible
change.

**The decision line's grammar is part of the interface too.**
`ps_html_decision_format` takes a closed key set and, per key, a closed value
grammar (names, counts, RFC 9110 tokens for a header name or Vary token; the
header documents the table) and refuses anything else with -2, so the line never
carries a header value or a cookie whatever it was handed. Widening a grammar (a
new action or reason name) is a MINOR change; narrowing one is observable and is
treated as an incompatible change.

The HTML serve policy (PS_API 1.14: `ps_html_serve_classify`,
`ps_html_serve_reason_name`, `ps_html_store_write_params`,
`ps_html_stored_facts_from_reads`, `ps_html_markdown_etag`,
`ps_if_none_match_matches_weak`, `ps_read_shared_config_html_mode`) keeps the
same rules and adds three structs. `ps_html_serve_request_t`,
`ps_html_stored_facts_t` and `ps_html_serve_verdict_t` carry `struct_size`, are
pinned in the golden, and grow by appending only. An input struct smaller than
its 1.14 size is a malformed call; the verdict is written only as far as the
caller's `struct_size` reaches. The facts carry their two content hashes as
fixed arrays, so no pointer into a read result outlives the call. The serve
reasons and actions, the `PS_HTML_FACTS_*` bits and the `PS_HTML_WITHHELD_*`
values are ABI the same way the store reasons are: append only, and a caller
treats an unknown reason as a fall-through. Two constraints are documented here
so that weakening either is versioned as an incompatible change:
`ps_html_store_write_params` is the only place the insert time is computed
(capture start, floored, moved back by the inbound `Age`), and a 304 is answered
only for a copy the same call would serve.

**The Markdown copy is bound to the stored original's stamp.** The worker
writes the copy (`0x7C`) with the stamp of the original it was derived from as
its `origin_html_hash`, and with the SHA-256 of its own bytes.
`ps_html_stored_facts_from_reads` sets `PS_HTML_FACTS_BINDING_LIVE` only when
the copy's recorded parent equals the original's stamp and that stamp is not
all zero, and only then fills `markdown_hash`. An original stored again with
other bytes therefore unbinds the copy at once, in every process, without a
removal: the copy gets no entity tag, no 304 and no serve (reason
`binding_stale`) until the worker derives it again. An original stored again
with identical bytes keeps the copy bound, which is correct, because the copy
was derived from exactly those bytes. A copy written without its own hash (by
an older worker) can bind but carries no entity tag.

**Serving cached HTML (PS_API 1.15).** The serve request grows by four
fields (`serve_scope`, `agent_class`, `html_max_lifetime_s`, `policy_stamp`,
with one reserved word), the stored facts by `entry_policy_stamp`, and
`ps_sidecar_write_params_t` by `policy_stamp` and `write_flags`, all appended
and pinned in the golden; the 1.14 (and for the sidecar params the 1.13) sizes
stay accepted, and every field past a caller's `struct_size` reads as zero.
The zeros are the fail-safe values: scope agents with an unknown agent class
refuses every HTML request in serve-cached-html (`scope`), and the 1.15
request bits (fresh-only, HTML fallback, conditional, explicit-public) are
read only from a 1.15-size request. The constraint that makes this safe in
both directions is stated here because nothing else enforces it: **a caller
must not send `PS_HTML_CACHE_SERVE_CACHED_HTML` to a library whose
`ps_version_minor()` is below 15.** A 1.14 library reads only the 1.14 prefix
of a larger request and would serve HTML with no scope, no cap and a
validation step the caller may not have. The same holds for the credentialed
policy, the entry check and the request guard in every serve mode, not only in
serve-cached-html: they exist only from 1.15, and a 1.14 library applies the
earlier cookie rule (an explicitly shared response is stored and served for a
cookie) and checks no entry record. A caller that relies on them in any mode
gates on `ps_version_minor() >= 15`, or accepts the 1.14 rules on an older
library.

The entry bits `PS_FLAG_HTML_STORE_V2` (0x80, the last free bit of the flags
byte) and `PS_FLAG_ANONYMOUS_RECORDED` (0x40, the bit other front ends already
stamp for an anonymously recorded entry, with the same meaning) are written by
`ps_html_store_write_params` and read back as `PS_HTML_FACTS_STORE_V2` and
`PS_HTML_FACTS_ANONYMOUS_RECORDED`. An HTML original without the first, which
is every one stored before 1.15, is `legacy_entry` for both bodies until a
miss records it again. A caller whose re-store skip ignores the entry bits
(an earlier module) keeps such an entry, unserved, until its re-store is due,
at most half its lifetime; that is the upgrade's cost.
The cookie rule became stricter in every serve mode at the same minor: a
caller that sets the cookie bit for a request without the explicit-public bit
gets `cookie_request` where 1.14 stored or served an explicitly shared page.

**Header block format 3** (`PS_SIDECAR_WRITE_POLICY_BLOCK`) is the paired
block plus an 8-byte policy stamp, carrying the response's `Cache-Control` and
`Expires` lines verbatim. It spends the class's last version value below the
entry-metadata range, 0 (formats 1 and 2 hold 1 and 2), so the metadata parse
still never consumes a prefix of a block, and a reader before 1.15 reads a
format-3 block as absent, which a serve path treats as a missing block. A
fourth format takes a new id. After a library downgrade, a front end purges
its sites so that the purge, not the unreadable block, is what its pages
report.

The request policy entry points (`ps_html_request_guard`,
`ps_html_classify_cookies`, `ps_html_ignore_cookie_guard`,
`ps_html_policy_stamp`, `ps_html_unsafe_method_invalidates`,
`ps_header_block_policy_stamp`, `ps_html_stored_facts_from_reads_ex`) are pure
like the classifiers. Their lists (the unkeyed request headers, the AJAX
markers, the cache-deception paths, the built-in ignore list and the session
names) are the library's, so every front end refuses the same requests; the
cookie rule (the built-in list, the session names and how names are
compared) carries `PS_HTML_COOKIE_LIST_VERSION`, the cookie rule's version,
which enters the policy stamp, so a change to the rule re-records every page
once. Widening a list
(refusing more) is a MINOR change; narrowing one is an incompatible change.

The session names widened within PS_API 1.16, with no export added and no struct
changed: `ps_html_classify_cookies` (and the library's own session test, which
it shares) also treats as session names the exact names `sid`, `auth`, `token`
and `jwt` (any case; no prefix or suffix of them), and reads `.` as `_` in the
name and the pattern alike, because PHP rewrites a `.` in a cookie name to `_`
(`wordpress.logged_in_x` is a WordPress login cookie). Only the session test
reads `.` that way; the ignore lists still compare names as sent, so `_pk_id.*`
matches as before. A request that carries such a cookie is blocking where it was
ignorable-only. The API minor did not move, so a front end cannot tell a 1.16
library with this change from one without it: these names are not ignored in any
library release that carries `PS_HTML_COOKIE_LIST_VERSION` 2 or later.


**The refusal set of `ps_html_ignore_cookie_guard` is fixed at what the 1.16
library refused.** It refuses exactly what the 1.16 library refused before this
change: the same 18 session patterns, compared with ASCII case folded and `.`
and `_` distinct. A front end refuses its whole configuration on a refused
addition, and a front end built against an older library calls this same symbol
on every newer one. Under these rules the set of this export does not grow at
any minor; a new refusal needs a new export, or a front end that first demotes
refusals to warnings. New session coverage arrives as a warning instead: an
addition that names one of the new session names (`sid`, `connect_sid`,
`wordpress.logged_in_x`) is accepted with `*out_warning` set and has no effect
on that name, because classification tests session names first, and so has a
prefix that matches only session names (`wordpress.logged_in*`); a prefix such
as `sidebar*` or `token_*` is accepted with the warning it always carried, and
keeps ignoring the names it matches that are not session names (`sidebar_x`,
`token_x`). `ps_html_classify_cookies` filters its additions through the same
fixed check, so an addition that loads takes effect. The rule above that
widening a list (refusing more) is a MINOR change is about the guard's refusals
here, and they did not widen. The classifier's session set widened in the strict
direction (it blocks more requests, never fewer): a verdict change allowed
within a minor and recorded in the changelog, like the 1.15 cookie-rule change,
and versioned by `PS_HTML_COOKIE_LIST_VERSION`, whose new value re-records what
the old rule recorded.

`PS_HTML_COOKIE_LIST_VERSION` is 2. It is the version of the cookie rule
(which requests are anonymous: the built-in ignore list, the session names
and how names are compared), not of the built-in ignore list alone, and it
enters every policy stamp through the library's own copy as well as the
caller's value. A page recorded under version 1, possibly from a request
whose `sid` or `token` cookie an operator's addition made look anonymous,
carries a stamp the current policy does not produce, so it falls through as
`policy_mismatch` and is recorded again on the next miss.

`PS_NOTIFY_FLAG_HTML_STORED` (0x8, PS_API 1.14) was added to the wire's flags byte
without a version bump: a worker that predates it refuses the frames that
carry it, and only those, which is why a front end sends it only to a worker
that publishes a Markdown HTML mode.

**Compressed Markdown copies (PS_API 1.16).** The optimizer stores a brotli
and a gzip copy of each Markdown copy, compressed once from the same bytes,
under two new ids, `PS_SENTINEL_MARKDOWN_BR` (0xDC) and
`PS_SENTINEL_MARKDOWN_GZIP` (0xEC). Each carries entry metadata that binds it
to the stored page (`origin_html_hash`) and to the plain copy it was
compressed from (`render_source_hash`, the SHA-256 of the plain Markdown
bytes). The binding is checked in the library, inside
`ps_html_stored_facts_from_reads_coded`, never by a front end; an entry that
does not parse, names another id or type, or holds another binding is treated
as missing. An entry with that metadata and no bytes is the optimizer's record
that the coding is not smaller than the plain copy.

The ids were free sentinel slots, which `ps_cache_write_sentinel` documented as
available to an embedder. Claiming them narrows that documented behaviour on
both sides: the call now refuses both, and an exact-id read of either
(`ps_cache_read_alternate`, `ps_cache_read_alternate_site`) returns not-found
for an entry without entry metadata. Data an embedder stored there under an
earlier library is therefore no longer readable, is never read as a Markdown
copy, and may be replaced by the optimizer. No other free id changes.

The serve request names the coding asked for in the word 1.15 reserved,
renamed `markdown_encoding` (both names stay, as an anonymous union, so the
golden keeps `reserved` at offset 76 and the request stays 88 bytes). A 1.15
caller's zero is identity, the plain copy, exactly as before; a value above 2
reads as identity. The verdict grows from 64 to 72 bytes with an appended
`markdown_encoding` that names the coding to send, followed by an explicit
zero `reserved_1_16` at 68, so the struct has no implicit tail padding and the
next verdict append starts at 72; a caller whose verdict
`struct_size` ends before it never has it written, and the library then
answers that caller in identity whatever it asked for, so no caller is sent
bytes it cannot label. The coding never changes which representation is sent,
only how its bytes are coded: the copy must pass every rule it passed before,
and a request that accepts no stored coding falls through
(`no_acceptable_encoding`). Each coding has its own entity tag of the same
form and length; the identity tag is the 1.14 tag unchanged, so stored client
tags still match.

`PS_NOTIFY_FLAG_MARKDOWN_COMPRESS` (0x10) joins the wire's flags byte the same
way the HTML-stored flag did, valid only beside it: a worker that predates it
refuses those frames, which is why a front end sends it only to a worker that
publishes its codings (`ps_read_shared_config_markdown_codings`). A worker
that predates the flag counts such a frame as malformed, not as version skew;
that happens only while a front end's timer-read advertisement is stale after
a worker downgrade. A library below 1.16 knows none of this, so a front end
that sees minor 15 or less serves the plain copy.

`ps_read_shared_config_module_markdown` (PS_API 1.17) is the worker's own
statement that it derives the Markdown copy of pages a front end stores
(1, 0, or -1 when it states nothing). From 1.17 the worker does so whenever
agent optimization is on and its html_mode is not off, `full` included, so
the earlier inference (only a `markdown-*` html_mode derives copies) is no
longer true of a new worker. The answer is -1 for a worker that predates the
key, and a front end that sees -1, or a library below 1.17 that lacks the
entry point, applies the earlier inference, which is exact for such a
worker. A front end built before 1.17 keeps the earlier inference against a
new worker too: it then gates on a narrower condition than the worker
accepts, which loses nothing.

**The grace window (PS_API 1.18).** The serve request grows by `grace_s`
and `stale_if_error_s` (96 bytes on 64-bit targets), the stored facts by
`origin_swr_s`, `origin_sie_s`, `stale_flags` and a reserved word (120), and
the verdict by `serve_flags` and `stale_s` (80), all appended and pinned in
the golden. Two serve reasons are appended, `stale_grace` (28) and
`stale_if_error` (29), and the decision line gains the serve-side key
`origin_status` and the engine reasons `grace_refresh`, `removed_stale`,
`swap_refused` and `error_page`. Only the "fresh" test of the serve rules
widens: an entry past its lifetime is still served while it is inside the
grace window, below the operator's cap, which is a hard ceiling for grace on
both bodies, and every refusal before and after that test applies unchanged.
The window is the smallest of `grace_s`, the origin's
`stale-while-revalidate` and one day, and it is zero for a request with
`max-age`, `min-fresh` or a blocking cookie, for an entry that needs
validation or says `must-revalidate` or `proxy-revalidate`, and for one with
`s-maxage` but no `stale-while-revalidate`. A malformed or conflicting
`stale-while-revalidate` reads as zero.

Zero is the refusing value of every new field: grace needs `PS_HTML_STALE_EVALUATED` in the facts, and the
library sets it only when it parses a format-3 header block
(`ps_html_stored_facts_from_reads_ex` and `_coded`), so the plain filler and
a NULL or older block never get a stale verdict. The library reads `grace_s`
only from a 1.18-size request whose verdict struct reaches `serve_flags`, so
an older caller, or a new request paired with an old verdict, is answered
fresh-only. A caller sends `grace_s` only to a library whose
`ps_version_minor()` is 18 or more; an older library reads the 1.15 prefix of
the request and serves fresh entries only. A front end or library built
before 1.18 serves fresh pages only, as before.

The 1.18 structures also carry stale-if-error fields, which are reserved and
have no effect in this release: the library reads `stale_if_error_s` and
`PS_HTML_SERVE_REQUEST_ORIGIN_ERROR` as zero and never returns
`PS_HTML_SERVE_FLAG_SIE_ELIGIBLE` or the reason `stale_if_error`. Grace and
its window are serve-time values and do not enter the policy stamp, so
turning grace on or retuning it does not re-record any page.

**The decision-log rule key (PS_API 1.19).** 1.19 adds the `rule` decision
key and the `rule_off` and `rule_noncanonical` reasons to
`ps_html_decision_format`. `rule` is the 25th key, after `origin_status`, and
is admitted on serve-side, store-side and report-only lines. Its value is
`<index>:<id8>`: the index a canonical decimal from 0 to 63, then `:`, then
exactly 8 lowercase hex digits. Any other value refuses the line (-2), so the
key cannot carry a rule's pattern or other configuration text. The two
reasons are front-end reasons, like `url_disagree`: they are admitted where
the front-end store refusals are, on report-only lines too, and they are not
added to the store or serve reason enumerations. No struct or symbol
changes, and no constant other than the minor version.

**Attaching to a volume (PS_API 1.20).** 1.20 adds `ps_cache_attach`, which
opens the volume another process owns by its size and never creates or resets
one. `ps_cache_open` behaves as before. The wait limit is an argument and not a
field of `ps_cache_config_t`, because `ps_cache_open` does not consult
`struct_size`: an appended field would be read past the end of an older caller's
struct. No struct changes.

**Language floor.** The anonymous union makes the header need C11 (or any
C++) from 1.16; a C99 compiler needs anonymous-union support as an extension.
`//test/lib/pagespeed:c_header_test` compiles the header as C11 with
`-pedantic-errors -Werror`, so a construct that is valid only in C++ fails the
build.

`ps_css_flatten_imports` states **the form its lookup is asked for**, because
a caller's lookup is keyed by it (API 1.16.1). Each import is asked for by its
URL as browsers resolve it against `css_url` (the WHATWG URL Standard:
lowercase host, no default port, percent-encoded), without its fragment. Under
an absolute `css_url`: first the absolute URL, then, for an import on
css_url's own origin (scheme, host and port) that this does not find, its path
and query (`/css/a.css?v=1`); a protocol-relative import is asked for with
css_url's scheme. Under a `css_url` that is a path (`/css/style.css`; a
decoded path is always a path on that host, also one that starts with `//`):
an import on that same host by its path and query only (a path that starts
with `//` written `/.//`), a protocol-relative one as
`//host/path`, an absolute one as its URL. An import whose target depends
on the scheme (`https:x.css` is a path under https and a host under http) is
not looked up. The path form names no host: a lookup that answers a path must
answer it for css_url's host. An import whose URL browsers cannot parse is not
looked up, and the stylesheet is returned unchanged. A `css_url` that is
neither an absolute URL nor a path (`style.css`, empty) is no URL to resolve
against: no import is looked up, and the stylesheet is returned unchanged.
Asking in another form, or asking for the path form of an import on another
origin, is a change to this documented behaviour.

## The gate

`tools/ci/check_abi.py`, run by the `abi-compat` CI job. It is checkout-only:
no build, no Bazel, no Docker.

It checks four things:

1. **Export-list consistency.** The set of `PS_EXPORT`ed functions in
   `pagespeed.h` equals the set in each of the three export lists. This is the
   check that would have caught four functions shipping unexported.
2. **The golden matches the header.** `abi/abi-golden.json` records the current
   symbol set **with each symbol's ELF version node**, the version triple, the
   `DT_SONAME`, the prefix `ps_write_params_init` clears, and every published
   struct's size **and every field's offset**. It is updated deliberately, in
   the same change that alters the ABI, with `tools/ci/check_abi.py --update`.
3. **Struct layouts are pinned.** The sizes *and offsets* in the golden must
   agree with the `static_assert`s in `test/lib/pagespeed/abi_layout_test.cc`,
   which are what actually fail the build — on every platform and every
   architecture CI compiles for, which is where an alignment difference would
   show up. Sizes alone are not enough: swapping two same-width fields leaves
   the size untouched and silently re-points every consumer's reads, so a
   struct pinned by size with no offset assertions fails the gate outright.
4. **The .NET mirrors still match.** `NativeStructs.cs` hand-mirrors a prefix of
   `ps_write_params_t` and all of `ps_cache_config_t` as explicit byte offsets,
   and nothing links the two files. The gate parses the C# and asserts every
   mirrored offset against the golden, and asserts `NativeWriteParams` is
   exactly the prefix `ps_write_params_init` clears — the number the whole
   prefix-only design rests on.
5. **Compatibility against the base branch.** Given the golden as it exists on
   the merge base (`--compat-base`): a removed symbol, a removed or **moved**
   field, a symbol changing version node, a shrunk struct or a changed soname
   demands a MAJOR bump; an added symbol or a grown struct demands a MINOR
   bump. Landing an incompatible change without moving the version is what
   fails.

To see it fail on purpose — worth doing after touching the gate itself — try
any of these and run `python3 tools/ci/check_abi.py`:

- delete or rename an exported symbol (surface check, then the compat check
  once the golden is regenerated);
- swap two same-size field offsets in `abi_layout_test.cc` (golden↔pin
  mismatch, then the compat check's moved-field rule);
- move a symbol between `PAGESPEED_1.0` and `PAGESPEED_1.2` in `symbols.lds`;
- change `Size = 48` on `NativeWriteParams`, or one of its `FieldOffset`s;
- drop `-Wl,-soname,` from `lib/pagespeed/BUILD`.

The self-test (`--self-test`) drives every decision branch and reports a
**counted** number of cases, not a literal — a hardcoded coverage count is the
thing most likely to rot into a comfortable lie.
