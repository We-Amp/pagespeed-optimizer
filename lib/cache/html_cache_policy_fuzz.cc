// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.
//
// Fuzz harness for the HTML cache policy (lib/cache/html_cache_policy.h) and
// its decision line formatter (lib/cache/html_cache_decision.h).  Both run on
// untrusted input: response headers and a body prefix an origin chose, and a
// path a client chose.  Build optimized with a sanitizer so release behaviour
// is what gets exercised and AddressSanitizer is the memory-safety oracle:
//
//     bazel build -c opt --config=asan //lib/cache:html_cache_policy_fuzz
//
// One source, two build modes (mirrors lib/css/css_minify_fuzz.cc):
//   * default                       -> deterministic main() that replays the
//                                      embedded seeds and then every file
//                                      named on the command line.  Hermetic;
//                                      CI-friendly.  `--dump_corpus=DIR`
//                                      instead writes the embedded seed set
//                                      as seed-NN files into DIR (created if
//                                      missing) and exits.
//   * -DHTML_CACHE_POLICY_LIBFUZZER -> exposes LLVMFuzzerTestOneInput for
//                                      coverage-guided discovery when linked
//                                      with -fsanitize=fuzzer.
// A third mode, -DHTML_CACHE_POLICY_FUZZ_NO_MAIN, emits neither entry point:
// it is how the seed-replay test links the same oracle without libFuzzer.
//
// INPUT FORMAT.  One blob drives all the parsers.  It is split at the first
// blank line (`\n\n`) into a header block and a body prefix.  The header block
// is lines of `name: value` (a trailing CR is dropped; a line without a colon
// or with an empty name is dropped).  A line whose name starts with `:` is a
// harness control line, never a response header: `:method`, `:path`,
// `:status`, `:authorization`, `:authenticated`, `:cookie`, `:no-store`,
// `:req-max-age`, `:req-min-fresh`, `:incomplete`, `:body-bytes` and `:now`
// set the request, status, body facts and receipt time that a header block
// cannot carry.  `:req-accept`, `:req-cache-control`, `:req-range`,
// `:req-origin` and `:serve-method` set the request the serve verdict sees.
// C API 1.15: `:req-header` (a `Name: value` request header line for the
// request guard), `:cookie-line` (a Cookie line, classified with
// ClassifyHtmlCookies; a blocking one sets the cookie fact), `:ignore-cookie`
// (an operator addition), `:explicit-public`, `:scope` (agents or all),
// `:agent-class`, `:cap`, `:fresh-only`, `:html-fallback`, `:conditional` and
// `:stamp` (the request's policy stamp; entries are stamped 0).  C API 1.18:
// `:grace` (the operator's grace window, in seconds).
//
// WHAT RUNS.  (1) ClassifyHtmlForStore over the parsed request, headers and
// body prefix.  (2) FormatHtmlCacheDecisionLine over the header lines taken
// as key/value pairs (unknown keys are expected to be refused, not to crash)
// and then over a canonical field set built from the store verdict the way a
// front end would build it.  (3) ParseHttpDateSeconds over every header
// value.  (4) ClassifyHtmlForServe, in every mode, over facts derived from
// the store verdict.  (5) ClassifyHtmlForServe over the blob's serve request
// (Accept, Cache-Control, Range, Origin, method) against a live copy, a
// no-transform parent, a withheld copy, an entry recorded before the 1.15
// policy, one recorded from a request that was not anonymous and one past its
// lifetime, each also on the HTML fallback, and a serve-side decision line
// built from each verdict.  (6) HtmlRequestGuard over the path and the
// request header lines (a refusal is the store verdict, as a caller composes
// it), ClassifyHtmlCookies, HtmlCookiesCarrySessionOrMalformed,
// HtmlIgnoreCookieGuard, HtmlPolicyStamp and HtmlUnsafeMethodInvalidates.
//
// ORACLES.  Crash-free, with the sanitizer as the memory-safety backstop, and
// these invariants, each of which aborts on violation:
//   * a verdict that stores has an explicit lifetime or a validator, no
//     private/no-store flag, and only Accept-Encoding in its Vary tokens;
//   * THE DIFFERENTIAL ORACLE: whatever this policy stores, the gates that
//     already guard the shared cache accept too (VaryUncacheable is false,
//     ClassifyForHeadersSidecar is not a fall-through, no Set-Cookie, no
//     no-store or private directive).  The policy may be stricter than the
//     existing gates, never looser;
//   * a verdict's reason is in the closed set, its detail is a bounded token,
//     and the reason code built from them always fits the decision line's
//     `reason` grammar (as does the sidecar code built from the detail);
//   * no formatted line contains a line break, and a canonical field set
//     always formats (a fact the grammar cannot carry is left out, never
//     bent to fit);
//   * a stale entry is never served, in any mode, except inside the grace
//     window (see the 1.18 oracles below), an entry that cannot meet
//     the request's min-fresh is never served, and report-only never
//     enforces, never returns a storing action and never returns a serve
//     action;
//   * a request with Range, If-Range or Origin, or a method other than GET
//     or HEAD, is never served; Markdown is never served to a request that
//     did not prefer it, for a no-transform parent or for a withheld copy;
//   * a serve-side decision line built from a serve verdict always formats
//     and the C API's gate admits it;
//   * (1.15) an entry recorded before the policy, under another stamp, or
//     from a request that was not anonymous (without the explicit-public
//     policy and a shareable entry) is never served, for either body;
//     fresh-only never validates; an HTML entry is never served at or past
//     the cap, to a conditional request, under scope agents to an unknown
//     client without the fallback, or in serve-variants; a cookie verdict's
//     spans lie inside the lines, a blocking one hands out no values, and an
//     accepted addition never covers a session name; the stamp is never 0;
//   * (1.18) with no grace window the serve verdict equals the 1.17
//     classifier's (LegacyClassifyHtmlForServe117, kept as an oracle) for
//     every input; every stale serve is inside L' + G, below the cap, below
//     86400 s past L', on an entry and a request no veto covers, and the
//     same input with the entry's age at 0 serves too, with the same action;
//   * (1.19) the formatter takes a `rule` value exactly when an independent
//     reading of `<index>:<id8>` does (index 0 to 63 without a leading zero,
//     8 lowercase hex digits), so a header line named `rule` never puts other
//     text on the line.

#include "lib/cache/html_cache_policy_fuzz.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "lib/cache/cache_control_header.h"
#include "lib/cache/headers_sidecar.h"
#include "lib/cache/html_cache_decision.h"
#include "lib/cache/html_cache_policy.h"
#include "lib/cache/html_request_policy.h"
#include "lib/cache/origin_cache_control.h"
#include "lib/cache/vary_storability.h"
#include "lib/classify/alternate_metadata.h"
#include "lib/classify/capability_mask.h"

namespace pagespeed::fuzz {

namespace {

uint32_t LegacySaturateU32(int64_t v) {
  if (v <= 0) return 0;
  if (v > static_cast<int64_t>(UINT32_MAX)) return UINT32_MAX;
  return static_cast<uint32_t>(v);
}

}  // namespace

// The serve classifier exactly as C API 1.17 shipped it, before the grace
// window: the oracle for property (a).  Do not edit it to follow a change of
// ClassifyHtmlForServe; a change that should alter verdicts without grace
// must say so by changing this oracle in the same commit, deliberately.
HtmlServeVerdict LegacyClassifyHtmlForServe117(const HtmlServeRequest& request,
                                               const StoredHtmlFacts& stored) {
  HtmlServeVerdict v;
  v.enforce = request.mode == HtmlCacheMode::kServeVariants ||
              request.mode == HtmlCacheMode::kServeCachedHtml;
  auto done = [&v](HtmlServeAction action, HtmlServeReason reason) {
    v.action = action;
    v.reason = reason;
    return v;
  };
  constexpr HtmlServeAction kFall = HtmlServeAction::kFallThrough;

  // 1. Mode.  Nothing is stored in report-only, so it has no serve verdict.
  if (request.mode == HtmlCacheMode::kOff ||
      request.mode == HtmlCacheMode::kReportOnly) {
    return done(kFall, HtmlServeReason::kMode);
  }
  const bool cached_html = request.mode == HtmlCacheMode::kServeCachedHtml;
  // The path this request takes: the HTML one in kServeCachedHtml for a
  // request without a Markdown preference, or one asking again after a
  // Markdown fall-through; the Markdown one for every other preference.
  const bool html_path =
      cached_html && (!request.wants_markdown || request.html_fallback);
  const bool markdown_path = request.wants_markdown && !html_path;

  // 1a. Request shape.
  if (!request.method_cacheable) return done(kFall, HtmlServeReason::kMethod);
  if (request.has_range) return done(kFall, HtmlServeReason::kRange);
  if (request.has_origin) return done(kFall, HtmlServeReason::kCors);

  // 2. Absent entry.
  if (!stored.present) return done(kFall, HtmlServeReason::kAbsent);

  // 2a. Skew.
  if (static_cast<int64_t>(stored.stored_at) >
      static_cast<int64_t>(request.now_seconds) + kHtmlServeSkewSeconds) {
    return done(kFall, HtmlServeReason::kSkew);
  }

  const int64_t elapsed =
      std::max<int64_t>(0, static_cast<int64_t>(request.now_seconds) -
                               static_cast<int64_t>(stored.stored_at));
  v.age_s =
      LegacySaturateU32(static_cast<int64_t>(stored.age_at_store) + elapsed);
  const int64_t age = v.age_s;

  // 3. Credentials.
  if (request.has_authorization || request.authenticated_user) {
    return done(kFall, HtmlServeReason::kAuthRequest);
  }
  // 4. Cookie request: a blocking cookie is answered only under the
  // explicit-public policy, and only from an explicitly shareable entry.
  if (request.has_cookie &&
      !(request.explicit_public &&
        HtmlCookieRequestMayShare(request.has_cookie,
                                  stored.explicit_shared))) {
    return done(kFall, HtmlServeReason::kCookieRequest);
  }
  // 5. Client no-cache.
  if (request.cache_control_no_cache ||
      (request.pragma_no_cache && !request.has_cache_control)) {
    return done(kFall, HtmlServeReason::kClientNoCache);
  }
  // 6. Purged.
  if (stored.purged) return done(kFall, HtmlServeReason::kPurged);
  // 7. Header replay.
  if (stored.headers_not_reproducible) {
    return done(kFall, HtmlServeReason::kHeadersNotReproducible);
  }
  if (stored.sidecar_required && !stored.sidecar_present) {
    return done(kFall, HtmlServeReason::kSidecarMissing);
  }

  // 7a. The entry's own record, the same for both bodies.
  if (!stored.store_v2) return done(kFall, HtmlServeReason::kLegacyEntry);
  if (stored.entry_policy_stamp != request.policy_stamp) {
    return done(kFall, HtmlServeReason::kPolicyMismatch);
  }
  if (!stored.anonymous_recorded &&
      !(request.explicit_public && stored.explicit_shared)) {
    return done(kFall, HtmlServeReason::kCredentialed);
  }

  // 7b. Serve scope, on the HTML path.  An agent class outside the known
  // range is unknown.
  if (html_path) {
    const bool known_agent =
        request.agent_class >= 1 && request.agent_class <= kHtmlMaxAgentClass;
    const bool admitted = request.scope == HtmlServeScope::kAll ||
                          known_agent ||
                          (request.html_fallback && request.wants_markdown);
    if (!admitted) return done(kFall, HtmlServeReason::kScope);
  }

  // 8. Freshness.  Stale entries are never served.
  const bool must_validate = stored.needs_validation || stored.lifetime_s == 0;
  const int64_t lifetime = static_cast<int64_t>(stored.lifetime_s);
  bool fresh = !must_validate && age < lifetime;
  if (request.max_age >= 0 && age > request.max_age) fresh = false;
  if (request.min_fresh >= 0) {
    // RFC 9111 section 5.2.1.3: the entry must still be fresh min_fresh
    // seconds from now, i.e. age + min_fresh <= lifetime, written without a
    // sum that can overflow.
    if (request.min_fresh > lifetime || age > lifetime - request.min_fresh) {
      fresh = false;
    }
  }
  // A 304 the origin answered just now counts only in kServeCachedHtml with
  // its validation step; kServeVariants and fresh-only serving have none, so
  // the flag is not consulted there.
  const bool validates = cached_html && !request.fresh_only;
  const bool validated = validates && stored.validated_this_request;
  if (!fresh && !validated) {
    const HtmlServeAction action =
        validates ? HtmlServeAction::kValidate : kFall;
    if (markdown_path) return done(action, HtmlServeReason::kParentStale);
    // With a validation step, a lifetime of 0 is the same condition as
    // no-cache.  Without one (fresh-only), only an entry that itself asks to
    // be validated says so; one whose lifetime has run out, 0 included, is
    // stale.
    const bool needs =
        request.fresh_only ? stored.needs_validation : must_validate;
    return done(action, needs ? HtmlServeReason::kNeedsValidation
                              : HtmlServeReason::kStale);
  }
  // The operator's cap, on the HTML path only: it shortens the origin's
  // lifetime and never extends it (an entry past its lifetime is stale
  // above, whatever the cap).
  if (html_path && request.html_max_lifetime_s != 0 &&
      age >= static_cast<int64_t>(request.html_max_lifetime_s)) {
    return done(kFall, HtmlServeReason::kCapped);
  }

  // 9. Markdown.  The copy is served only while age < min(lifetime,
  // render_ttl_s).  An entry the origin confirmed this request drops the
  // parent-lifetime term (the parent was just confirmed) and keeps the
  // render bound, so a copy older than its own lifetime is still refused.
  if (markdown_path) {
    if (stored.no_transform || request.request_no_transform) {
      return done(kFall, HtmlServeReason::kNoTransform);
    }
    if (stored.withheld) return done(kFall, HtmlServeReason::kWithheld);
    if (!stored.variant_present) return done(kFall, HtmlServeReason::kAbsent);
    if (!stored.binding_live)
      return done(kFall, HtmlServeReason::kBindingStale);
    const int64_t bound =
        validated ? static_cast<int64_t>(stored.render_ttl_s)
                  : std::min<int64_t>(lifetime, stored.render_ttl_s);
    if (age >= bound) return done(kFall, HtmlServeReason::kParentStale);
    // 9a. The coding.  The requested coding when its copy is bound to this
    // page and to the plain copy; else the plain copy when the request
    // accepts identity; else nothing this request accepts exists.  Asking
    // for identity is accepting it.  A coding never changes which
    // representation is sent, only how its bytes are coded.
    if (request.no_acceptable_coding) {
      return done(kFall, HtmlServeReason::kNoAcceptableEncoding);
    }
    const bool coded_bound =
        (request.markdown_coding == MarkdownCoding::kGzip &&
         stored.gzip_copy_bound) ||
        (request.markdown_coding == MarkdownCoding::kBrotli &&
         stored.brotli_copy_bound);
    if (request.markdown_coding == MarkdownCoding::kIdentity) {
      v.markdown_coding = MarkdownCoding::kIdentity;
    } else if (coded_bound) {
      v.markdown_coding = request.markdown_coding;
    } else if (request.identity_ok) {
      v.markdown_coding = MarkdownCoding::kIdentity;
    } else {
      return done(kFall, HtmlServeReason::kNoAcceptableEncoding);
    }
    return done(HtmlServeAction::kServeMarkdown, HtmlServeReason::kFresh);
  }

  // 10. HTML.  A stored no-transform does not refuse: the stored page goes
  // through the same rewriter as a miss, which honours it.  A request that
  // forbids transformation, or that is conditional, goes to the origin.
  if (html_path) {
    if (request.request_no_transform) {
      return done(kFall, HtmlServeReason::kNoTransform);
    }
    if (request.conditional) return done(kFall, HtmlServeReason::kConditional);
    return done(HtmlServeAction::kServeHtml, HtmlServeReason::kFresh);
  }
  return done(kFall, HtmlServeReason::kMode);
}

namespace {

// ASCII case-insensitive header-name match.
bool NameIs(std::string_view name, std::string_view lower) {
  if (name.size() != lower.size()) return false;
  for (size_t i = 0; i < name.size(); ++i) {
    const auto u = static_cast<unsigned char>(name[i]);
    const char c =
        (u >= 'A' && u <= 'Z') ? static_cast<char>(u | 0x20) : name[i];
    if (c != lower[i]) return false;
  }
  return true;
}

[[noreturn]] void Violation(const char* what) {
  std::fprintf(stderr, "html cache policy fuzz oracle violation: %s\n", what);
  std::abort();
}

struct ParsedBlob {
  std::vector<std::pair<std::string, std::string>> headers;
  std::string body;
  std::string method = "GET";
  std::string path = "/index.html";
  int status = 200;
  bool authorization = false;
  bool authenticated = false;
  bool cookie = false;
  bool no_store = false;
  int64_t req_max_age = -1;
  int64_t req_min_fresh = -1;
  bool incomplete = false;
  uint64_t body_bytes = 0;
  bool body_bytes_given = false;
  uint32_t now = 784111777;
  // The serve request.
  std::optional<std::string> req_accept;
  std::optional<std::string> req_cache_control;
  bool req_range = false;
  bool req_origin = false;
  std::string serve_method = "GET";
  // C API 1.15.
  std::vector<std::pair<std::string, std::string>> req_headers;
  std::vector<std::string> cookie_lines;
  std::vector<std::string> ignore_cookies;
  bool explicit_public = false;
  HtmlServeScope scope = HtmlServeScope::kAgents;
  uint8_t agent_class = 0;
  uint32_t cap = 0;
  bool fresh_only = false;
  bool html_fallback = false;
  bool conditional = false;
  uint64_t stamp = 0;
  // C API 1.18.
  uint32_t grace = 0;
};

uint64_t ParseUnsigned(std::string_view v) {
  uint64_t out = 0;
  for (char c : v) {
    if (c < '0' || c > '9') break;
    if (out > (UINT64_MAX - 9) / 10) return UINT64_MAX;
    out = out * 10 + static_cast<uint64_t>(c - '0');
  }
  return out;
}

ParsedBlob ParseBlob(std::string_view blob) {
  ParsedBlob parsed;
  std::string_view head = blob;
  const size_t split = blob.find("\n\n");
  if (split != std::string_view::npos) {
    head = blob.substr(0, split);
    parsed.body = std::string(blob.substr(split + 2));
  }
  while (!head.empty()) {
    const size_t eol = head.find('\n');
    std::string_view line = head.substr(0, eol);
    head = eol == std::string_view::npos ? std::string_view()
                                         : head.substr(eol + 1);
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    const bool control = !line.empty() && line.front() == ':';
    const size_t colon = line.find(':', control ? 1 : 0);
    if (colon == std::string_view::npos || colon == 0 ||
        (control && colon == 1)) {
      continue;
    }
    std::string_view name = line.substr(0, colon);
    std::string_view value = line.substr(colon + 1);
    while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) {
      value.remove_prefix(1);
    }
    if (!control) {
      parsed.headers.emplace_back(std::string(name), std::string(value));
    } else if (name == ":method") {
      parsed.method = std::string(value);
    } else if (name == ":path") {
      parsed.path = std::string(value);
    } else if (name == ":status") {
      parsed.status = static_cast<int>(ParseUnsigned(value) & 0xFFFF);
    } else if (name == ":authorization") {
      parsed.authorization = true;
    } else if (name == ":authenticated") {
      parsed.authenticated = true;
    } else if (name == ":cookie") {
      parsed.cookie = true;
    } else if (name == ":no-store") {
      parsed.no_store = true;
    } else if (name == ":req-max-age") {
      parsed.req_max_age = static_cast<int64_t>(ParseUnsigned(value));
    } else if (name == ":req-min-fresh") {
      parsed.req_min_fresh = static_cast<int64_t>(ParseUnsigned(value));
    } else if (name == ":incomplete") {
      parsed.incomplete = true;
    } else if (name == ":body-bytes") {
      parsed.body_bytes = ParseUnsigned(value);
      parsed.body_bytes_given = true;
    } else if (name == ":now") {
      parsed.now = static_cast<uint32_t>(ParseUnsigned(value));
    } else if (name == ":req-accept") {
      parsed.req_accept = std::string(value);
    } else if (name == ":req-cache-control") {
      parsed.req_cache_control = std::string(value);
    } else if (name == ":req-range") {
      parsed.req_range = true;
    } else if (name == ":req-origin") {
      parsed.req_origin = true;
    } else if (name == ":serve-method") {
      parsed.serve_method = std::string(value);
    } else if (name == ":req-header") {
      const size_t sep = value.find(':');
      if (sep != std::string_view::npos && sep != 0) {
        std::string_view v = value.substr(sep + 1);
        while (!v.empty() && v.front() == ' ') v.remove_prefix(1);
        parsed.req_headers.emplace_back(std::string(value.substr(0, sep)),
                                        std::string(v));
      }
    } else if (name == ":cookie-line") {
      parsed.cookie_lines.emplace_back(value);
    } else if (name == ":ignore-cookie") {
      parsed.ignore_cookies.emplace_back(value);
    } else if (name == ":explicit-public") {
      parsed.explicit_public = true;
    } else if (name == ":scope") {
      parsed.scope =
          value == "all" ? HtmlServeScope::kAll : HtmlServeScope::kAgents;
    } else if (name == ":agent-class") {
      parsed.agent_class = static_cast<uint8_t>(ParseUnsigned(value) & 0xFF);
    } else if (name == ":cap") {
      parsed.cap = static_cast<uint32_t>(ParseUnsigned(value));
    } else if (name == ":fresh-only") {
      parsed.fresh_only = true;
    } else if (name == ":html-fallback") {
      parsed.html_fallback = true;
    } else if (name == ":conditional") {
      parsed.conditional = true;
    } else if (name == ":stamp") {
      parsed.stamp = ParseUnsigned(value);
    } else if (name == ":grace") {
      parsed.grace = static_cast<uint32_t>(
          std::min<uint64_t>(ParseUnsigned(value), UINT32_MAX));
    }
  }
  return parsed;
}

std::vector<HeaderField> Fields(const ParsedBlob& parsed) {
  std::vector<HeaderField> fields;
  fields.reserve(parsed.headers.size());
  for (const auto& [name, value] : parsed.headers) {
    fields.push_back({name, value});
  }
  return fields;
}

std::vector<std::string_view> Views(const std::vector<std::string>& v) {
  return std::vector<std::string_view>(v.begin(), v.end());
}

}  // namespace

std::optional<bool> SessionOrMalformedByClassifier(
    std::span<const std::string_view> lines) {
  if (lines.empty()) return false;
  // Each round makes the first blocking name ignorable with an exact
  // addition, so the classifier moves on to the next blocking cookie.  A
  // name that still blocks once an accepted exact addition names it, or one
  // the guard refuses (the name is a token, so nothing but a session pattern
  // refuses it), is a session name.  A name holding a `*` cannot be spelled
  // exactly by an addition.  A session name or a malformed pair blocks
  // whatever the additions, so the walk ends on one exactly when the lines
  // hold one.
  std::vector<std::string> names;
  constexpr size_t kMaxRounds = 64;
  for (size_t round = 0; round <= kMaxRounds; ++round) {
    const std::vector<std::string_view> additions(names.begin(), names.end());
    const HtmlCookieVerdict v =
        ClassifyHtmlCookies(lines, /*ignore_builtin=*/false, additions);
    if (v.cookie_class != HtmlCookieClass::kBlocking) return false;
    if (v.malformed) return true;
    const std::string_view name = lines[v.first_blocking.line].substr(
        v.first_blocking.offset, v.first_blocking.length);
    if (name.find('*') != std::string_view::npos) return std::nullopt;
    if (!names.empty() && names.back() == name) return true;
    if (!HtmlIgnoreCookieGuard(name).accepted) return true;
    names.emplace_back(name);
  }
  return std::nullopt;
}

namespace {

// The cookie fact a caller derives: a blocking Cookie line, or the harness's
// own `:cookie` switch.  Checks the classification's own invariants on the
// way.
bool BlockingCookie(const ParsedBlob& parsed) {
  if (parsed.cookie_lines.empty()) return parsed.cookie;
  const std::vector<std::string_view> lines = Views(parsed.cookie_lines);
  const std::vector<std::string_view> additions = Views(parsed.ignore_cookies);
  const HtmlCookieVerdict v =
      ClassifyHtmlCookies(lines, /*ignore_builtin=*/true, additions);
  const auto inside = [&lines](const HtmlCookieSpan& span) {
    return span.line < lines.size() && span.offset <= lines[span.line].size() &&
           span.length <= lines[span.line].size() - span.offset;
  };
  if (v.cookie_class == HtmlCookieClass::kNone) {
    Violation("Cookie lines classified as no cookie");
  }
  if (v.cookie_class == HtmlCookieClass::kBlocking) {
    if (!v.ignorable_values.empty()) {
      Violation("a blocking verdict handed out values");
    }
    if (!inside(v.first_blocking)) Violation("first blocking span outside");
    if (v.malformed && v.first_blocking.length != 0) {
      Violation("a malformed verdict named a cookie");
    }
  }
  for (const HtmlCookieSpan& span : v.ignorable_values) {
    if (!inside(span)) Violation("an ignorable value span lies outside");
  }
  // The session-or-malformed test agrees with the classifier: it finds what
  // the classifier blocks on whatever the ignore lists say.
  const bool session_or_malformed = HtmlCookiesCarrySessionOrMalformed(lines);
  if (v.malformed && !session_or_malformed) {
    Violation("a malformed Cookie line passed the session test");
  }
  if (session_or_malformed && v.cookie_class != HtmlCookieClass::kBlocking) {
    Violation("a session or malformed Cookie line classified ignorable");
  }
  const std::optional<bool> by_classifier =
      SessionOrMalformedByClassifier(lines);
  if (by_classifier.has_value() && *by_classifier != session_or_malformed) {
    Violation("the session test disagrees with the classifier");
  }
  for (std::string_view a : additions) {
    const HtmlIgnoreCookieGuardVerdict g = HtmlIgnoreCookieGuard(a);
    if (!g.accepted) continue;
    // An accepted addition never makes a session name ignorable.
    for (std::string_view session :
         {"PHPSESSID", "JSESSIONID", "sessionid", "wordpress_logged_in_x",
          "wordpress.logged_in_x", "SESSabc", "my_session", "SID", "jwt"}) {
      const std::string line = std::string(session) + "=v";
      const std::string_view line_view[] = {line};
      const std::string_view add[] = {a};
      if (ClassifyHtmlCookies(line_view, true, add).cookie_class !=
          HtmlCookieClass::kBlocking) {
        Violation("an accepted addition made a session name ignorable");
      }
    }
  }
  const uint64_t stamp = HtmlPolicyStamp(
      parsed.explicit_public ? HtmlCredentialedPolicy::kExplicitPublic
                             : HtmlCredentialedPolicy::kAnonymousOnly,
      true, kHtmlCookieListVersion, additions);
  if (stamp == 0) Violation("a zero policy stamp");
  return v.cookie_class == HtmlCookieClass::kBlocking;
}

HtmlStoreVerdict Classify(const ParsedBlob& parsed) {
  const std::vector<HeaderField> fields = Fields(parsed);
  // The request guard first, as a caller runs it: its refusal is the verdict.
  std::vector<HeaderField> request_headers;
  request_headers.reserve(parsed.req_headers.size());
  for (const auto& [name, value] : parsed.req_headers) {
    request_headers.push_back({name, value});
  }
  const HtmlGuardVerdict guard =
      HtmlRequestGuard(parsed.path, request_headers, "https");
  if (guard.reason != HtmlGuardReason::kNone) {
    if (guard.reason == HtmlGuardReason::kRequestHeader &&
        (guard.header_index < 0 ||
         static_cast<size_t>(guard.header_index) >= request_headers.size())) {
      Violation("a header refusal without the header's index");
    }
    HtmlStoreVerdict refused;
    refused.reason = guard.reason == HtmlGuardReason::kPath
                         ? HtmlStoreReason::kPath
                         : HtmlStoreReason::kRequestHeader;
    return refused;
  }
  // A passed request's X-Original-URL names the keyed target itself.
  for (const HeaderField& h : request_headers) {
    std::string folded(h.name);
    for (char& c : folded) {
      if (c >= 'A' && c <= 'Z') c = static_cast<char>(c | 0x20);
      if (c == '_') c = '-';
    }
    if (folded != "x-original-url") continue;
    std::string_view v = h.value;
    while (!v.empty() && (v.front() == ' ' || v.front() == '\t')) {
      v.remove_prefix(1);
    }
    while (!v.empty() && (v.back() == ' ' || v.back() == '\t')) {
      v.remove_suffix(1);
    }
    if (h.name.find('_') != std::string_view::npos || v.empty() ||
        v != parsed.path ||
        v.substr(0, v.find('?')).find("//") != std::string_view::npos) {
      Violation("an X-Original-URL other than the target passed the guard");
    }
  }
  {
    const bool safe = parsed.method == "GET" || parsed.method == "HEAD" ||
                      parsed.method == "OPTIONS" || parsed.method == "TRACE";
    if (HtmlUnsafeMethodInvalidates(parsed.method, 200) == safe ||
        HtmlUnsafeMethodInvalidates(parsed.method, 404) ||
        HtmlUnsafeMethodInvalidates(parsed.method, parsed.status) !=
            (!safe && parsed.status >= 200 && parsed.status <= 399)) {
      Violation("unsafe-method predicate disagrees with its rule");
    }
  }
  HtmlStoreRequest request;
  request.method = parsed.method;
  request.url_path = parsed.path;
  request.has_authorization = parsed.authorization;
  request.authenticated_user = parsed.authenticated;
  request.has_cookie = BlockingCookie(parsed);
  request.request_no_store = parsed.no_store;
  request.explicit_public = parsed.explicit_public;
  HtmlStoreResponse response;
  response.status = parsed.status;
  response.headers = fields;
  response.body_bytes =
      parsed.body_bytes_given ? parsed.body_bytes : parsed.body.size();
  response.body_complete = !parsed.incomplete;
  response.body_prefix = parsed.body;
  HtmlStorePolicy policy;
  policy.now_seconds = parsed.now;
  policy.mode = HtmlCacheMode::kReportOnly;
  if (ClassifyHtmlForStore(request, response, policy).stores()) {
    Violation("report-only returned a storing action");
  }
  policy.mode = HtmlCacheMode::kOff;
  if (ClassifyHtmlForStore(request, response, policy).action !=
      HtmlStoreAction::kRefuse) {
    Violation("off did not refuse");
  }
  policy.mode = HtmlCacheMode::kServeVariants;
  return ClassifyHtmlForStore(request, response, policy);
}

void CheckStoreVerdict(const ParsedBlob& parsed, const HtmlStoreVerdict& v) {
  if (static_cast<uint8_t>(v.reason) >= kHtmlStoreReasonCount) {
    Violation("store reason out of range");
  }
  if (v.detail.size() > kMaxHtmlStoreDetailBytes) Violation("detail too long");
  if (!v.detail.empty() && !IsHttpToken(v.detail)) {
    Violation("detail is not a token");
  }
  // What a front end passes straight into the formatter must always fit.
  if (!HtmlCacheDecisionValueFits("reason", v.reason_code())) {
    Violation("reason code outside the decision line grammar");
  }
  if (v.reason == HtmlStoreReason::kHeaders && !v.detail.empty() &&
      !HtmlCacheDecisionValueFits("sidecar", "fall_through:" + v.detail)) {
    Violation("sidecar code outside the decision line grammar");
  }
  if (v.stores() && v.request_anonymous && parsed.authorization) {
    Violation("an authorized request recorded as anonymous");
  }
  if (v.stores()) {
    if (!v.lifetime_explicit && !v.has_validators) {
      Violation("stored with neither a lifetime nor a validator");
    }
    if (v.needs_validation && !v.has_validators) {
      Violation("stored a must-revalidate response with no validator");
    }
    if ((v.cc_flags & (AlternateMetadata::kCCOriginPrivate |
                       AlternateMetadata::kCCOriginNoStore)) != 0) {
      Violation("stored a private or no-store response");
    }
    for (const std::string& token : v.vary_tokens) {
      if (token != "accept-encoding") Violation("stored a varying response");
    }
    if (!v.sidecar.swap_eligible()) Violation("stored a non-reproducible set");

    // The differential oracle: the existing gates, asked independently over
    // the same headers, must accept everything this policy stores.
    std::string combined_vary;
    bool sets_cookie = false;
    OriginCacheControl cc;
    for (const auto& [name, value] : parsed.headers) {
      if (NameIs(name, "vary")) {
        if (!combined_vary.empty()) combined_vary.push_back(',');
        combined_vary.append(value);
      } else if (NameIs(name, "set-cookie") || NameIs(name, "set-cookie2")) {
        sets_cookie = true;
      } else if (NameIs(name, "cache-control")) {
        AccumulateOriginCacheControl(value, &cc);
      }
    }
    if (VaryUncacheable(combined_vary)) {
      Violation("stored a response the Vary gate refuses");
    }
    if (ClassifyForHeadersSidecar(Fields(parsed)).verdict !=
        SidecarVerdict::kSwapEligible) {
      Violation("stored a response the sidecar gate refuses");
    }
    if (sets_cookie) Violation("stored a response that sets a cookie");
    if ((cc.cc_flags & (AlternateMetadata::kCCOriginPrivate |
                        AlternateMetadata::kCCOriginNoStore)) != 0) {
      Violation("stored a response the directive gate refuses");
    }
  }
}

// A stored-entry view of a store verdict, aged past its lifetime.
void CheckServe(const ParsedBlob& parsed, const HtmlStoreVerdict& v) {
  StoredHtmlFacts facts;
  facts.present = true;
  facts.stored_at = 1000;
  facts.lifetime_s = v.lifetime_s;
  facts.needs_validation = v.needs_validation;
  facts.explicit_shared = v.explicit_shared;
  facts.variant_present = true;
  facts.binding_live = true;
  facts.store_v2 = true;
  facts.anonymous_recorded = v.request_anonymous;
  for (HtmlCacheMode mode :
       {HtmlCacheMode::kOff, HtmlCacheMode::kReportOnly,
        HtmlCacheMode::kServeVariants, HtmlCacheMode::kServeCachedHtml}) {
    for (bool markdown : {false, true}) {
      HtmlServeRequest request;
      request.mode = mode;
      request.wants_markdown = markdown;
      request.scope = HtmlServeScope::kAll;
      request.fresh_only = parsed.fresh_only;
      // One second past expiry (or simply later, for lifetime 0).  Computed
      // in 64 bits; a lifetime that saturates has no representable "later",
      // so the staleness check is skipped for it.
      const uint64_t later =
          uint64_t{facts.stored_at} + uint64_t{v.lifetime_s} + 1;
      if (later <= UINT32_MAX) {
        request.now_seconds = static_cast<uint32_t>(later);
        const HtmlServeVerdict stale = ClassifyHtmlForServe(request, facts);
        if (stale.action == HtmlServeAction::kServeHtml ||
            stale.action == HtmlServeAction::kServeMarkdown) {
          Violation("served a stale entry");
        }
        if ((mode == HtmlCacheMode::kOff ||
             mode == HtmlCacheMode::kReportOnly) &&
            stale.enforce) {
          Violation("a non-enforcing mode enforced");
        }
      }
      // A request that wants more freshness than the entry has at all is
      // never served from it, whatever the other request values are (RFC
      // 9111 section 5.2.1.3: age + min_fresh must not exceed the lifetime).
      request.now_seconds = facts.stored_at;
      request.max_age = parsed.req_max_age;
      request.min_fresh = parsed.req_min_fresh;
      if (parsed.req_min_fresh > static_cast<int64_t>(v.lifetime_s)) {
        const HtmlServeVerdict wanted = ClassifyHtmlForServe(request, facts);
        if (wanted.action == HtmlServeAction::kServeHtml ||
            wanted.action == HtmlServeAction::kServeMarkdown) {
          Violation("served an entry that cannot meet min-fresh");
        }
      }
      const HtmlServeVerdict fresh = ClassifyHtmlForServe(request, facts);
      if (mode == HtmlCacheMode::kReportOnly &&
          fresh.action != HtmlServeAction::kFallThrough) {
        Violation("report-only returned a serve action");
      }
      if (static_cast<uint8_t>(fresh.reason) >= kHtmlServeReasonCount) {
        Violation("serve reason out of range");
      }
      if ((mode == HtmlCacheMode::kOff || mode == HtmlCacheMode::kReportOnly) &&
          fresh.enforce) {
        Violation("a non-enforcing mode enforced");
      }
    }
  }
}

bool SameVerdict(const HtmlServeVerdict& a, const HtmlServeVerdict& b) {
  return a.action == b.action && a.reason == b.reason &&
         a.enforce == b.enforce && a.age_s == b.age_s &&
         a.markdown_coding == b.markdown_coding && a.stale == b.stale &&
         a.stale_s == b.stale_s;
}

bool Serves(const HtmlServeVerdict& v) {
  return v.action == HtmlServeAction::kServeHtml ||
         v.action == HtmlServeAction::kServeMarkdown;
}

// Property (a): no grace window means the 1.17 verdict.
void CheckMatchesLegacy(const HtmlServeRequest& request,
                        const StoredHtmlFacts& facts) {
  HtmlServeRequest no_grace = request;
  no_grace.grace_s = 0;
  if (!SameVerdict(ClassifyHtmlForServe(no_grace, facts),
                   LegacyClassifyHtmlForServe117(no_grace, facts))) {
    Violation("without grace the verdict differs from the 1.17 verdict");
  }
}

// Property (b) and the window's bounds, for one request and entry.
void CheckGraceVerdict(const HtmlServeRequest& request,
                       const StoredHtmlFacts& facts) {
  CheckMatchesLegacy(request, facts);
  const HtmlServeVerdict v = ClassifyHtmlForServe(request, facts);
  if (v.stale != (v.reason == HtmlServeReason::kStaleGrace)) {
    Violation("the stale flag and the reason disagree");
  }
  if (v.reason == HtmlServeReason::kStaleIfError) {
    Violation("a reserved reason was returned");
  }
  if (!v.stale) {
    if (v.stale_s != 0) Violation("stale_s on a verdict that is not stale");
    return;
  }
  if (!Serves(v)) Violation("a stale verdict that does not serve");
  const uint32_t g = HtmlGraceWindowSeconds(request, facts);
  if (g == 0 || g > kHtmlMaxGraceSeconds || g > request.grace_s) {
    Violation("served stale outside any grace window");
  }
  if (!facts.stale_evaluated || facts.no_stale || facts.needs_validation ||
      facts.lifetime_s == 0 || request.has_cookie || request.max_age >= 0 ||
      request.min_fresh >= 0 || (facts.s_maxage && !facts.origin_swr_present)) {
    Violation("served stale past a veto");
  }
  if (facts.origin_swr_present && g > facts.origin_swr_s) {
    Violation("grace beyond the origin's stale-while-revalidate");
  }
  if (request.html_max_lifetime_s != 0 &&
      v.age_s >= request.html_max_lifetime_s) {
    Violation("served stale at or past the cap");
  }
  if (v.stale_s >= g) Violation("served stale past the grace window");
  if (v.age_s < v.stale_s) Violation("stale_s exceeds the age");
  // (b): the same input with the entry's age at 0 serves, the same way.
  StoredHtmlFacts young = facts;
  young.age_at_store = 0;
  young.stored_at = request.now_seconds;
  const HtmlServeVerdict y = ClassifyHtmlForServe(request, young);
  if (y.action != v.action || y.stale) {
    Violation("a stale serve that a fresh entry would not get");
  }
}

// The grace window swept around its edges: the lifetime, the window's end
// and the cap, one second either side, on both paths, over facts derived
// from the store verdict and the response's own Cache-Control lines.
void CheckGrace(const ParsedBlob& parsed, const HtmlStoreVerdict& v) {
  std::vector<std::string_view> cc_lines;
  for (const auto& [name, value] : parsed.headers) {
    if (NameIs(name, "cache-control")) cc_lines.emplace_back(value);
  }
  const HtmlStaleDirectives d = ParseHtmlStaleDirectives(cc_lines);
  StoredHtmlFacts facts;
  facts.present = true;
  facts.lifetime_s = v.lifetime_s;
  facts.needs_validation = v.needs_validation;
  facts.explicit_shared = v.explicit_shared;
  facts.variant_present = true;
  facts.binding_live = true;
  facts.store_v2 = true;
  facts.anonymous_recorded = v.request_anonymous;
  facts.stale_evaluated = true;
  // As the C API's fillers set it: any no-cache, the Set-Cookie-only form
  // included, rules out a stale serve.
  facts.no_stale = d.must_revalidate || d.proxy_revalidate ||
                   (v.cc_flags & AlternateMetadata::kCCOriginNoCache) != 0;
  facts.s_maxage = d.s_maxage;
  facts.origin_swr_present = d.swr_present;
  facts.origin_swr_s = d.swr_s;
  facts.render_ttl_s = 86400;
  const uint32_t grace = parsed.grace != 0 ? parsed.grace : 600;
  const int64_t l = v.lifetime_s;
  const int64_t c = parsed.cap;
  std::vector<int64_t> ages;
  for (int64_t edge : {int64_t{0}, l, l + grace, c, int64_t{86400}}) {
    for (int64_t d2 : {int64_t{-1}, int64_t{0}, int64_t{1}}) {
      if (edge + d2 >= 0 && edge + d2 <= INT32_MAX) ages.push_back(edge + d2);
    }
  }
  for (HtmlCacheMode mode :
       {HtmlCacheMode::kServeVariants, HtmlCacheMode::kServeCachedHtml}) {
    for (bool markdown : {false, true}) {
      for (bool evaluated : {true, false}) {
        HtmlServeRequest request;
        request.mode = mode;
        request.wants_markdown = markdown;
        request.scope = HtmlServeScope::kAll;
        request.fresh_only = true;
        request.grace_s = grace;
        request.html_max_lifetime_s = parsed.cap;
        request.has_cookie = BlockingCookie(parsed);
        request.explicit_public = parsed.explicit_public;
        if (parsed.req_cache_control.has_value()) {
          ApplyHtmlRequestCacheControl(*parsed.req_cache_control, &request);
        }
        request.now_seconds = 2000000000u;
        StoredHtmlFacts f = facts;
        f.stale_evaluated = evaluated;
        for (int64_t age : ages) {
          f.stored_at = request.now_seconds;
          f.age_at_store = static_cast<uint32_t>(age);
          CheckGraceVerdict(request, f);
          const HtmlServeVerdict out = ClassifyHtmlForServe(request, f);
          if (!evaluated && out.stale) {
            Violation("served stale from facts that were not evaluated");
          }
        }
      }
    }
  }
}

void CheckLine(const std::optional<std::string>& line);

// The serve verdicts for the blob's own serve request: against a live copy,
// a no-transform parent and a withheld copy, in both serve modes.
std::vector<HtmlServeVerdict> ServeRequestVerdicts(const ParsedBlob& parsed) {
  HtmlServeRequest request;
  request.wants_markdown =
      parsed.req_accept.has_value() && WantsAgentMarkdown(*parsed.req_accept);
  request.method_cacheable =
      parsed.serve_method == "GET" || parsed.serve_method == "HEAD";
  request.has_range = parsed.req_range;
  request.has_origin = parsed.req_origin;
  request.has_cookie = parsed.cookie;
  request.has_authorization = parsed.authorization;
  if (parsed.req_cache_control.has_value()) {
    ApplyHtmlRequestCacheControl(*parsed.req_cache_control, &request);
  }
  request.now_seconds = parsed.now;
  request.has_cookie = BlockingCookie(parsed);
  request.explicit_public = parsed.explicit_public;
  request.scope = parsed.scope;
  request.agent_class = parsed.agent_class;
  request.html_max_lifetime_s = parsed.cap;
  request.fresh_only = parsed.fresh_only;
  request.conditional = parsed.conditional;
  request.policy_stamp = parsed.stamp;
  request.grace_s = parsed.grace;
  StoredHtmlFacts live;
  live.present = true;
  live.stored_at = parsed.now;
  live.lifetime_s = 300;
  live.variant_present = true;
  live.binding_live = true;
  live.store_v2 = true;
  live.anonymous_recorded = true;
  std::vector<HtmlServeVerdict> out;
  for (HtmlCacheMode mode :
       {HtmlCacheMode::kServeVariants, HtmlCacheMode::kServeCachedHtml}) {
    request.mode = mode;
    for (bool fallback : {false, true}) {
      request.html_fallback = fallback || parsed.html_fallback;
      for (int shape = 0; shape < 7; ++shape) {
        StoredHtmlFacts facts = live;
        facts.no_transform = shape == 1;
        facts.withheld = shape == 2;
        facts.store_v2 = shape != 3;
        facts.anonymous_recorded = shape != 4;
        // Past its lifetime: aged before the request's time.
        if (shape == 5) facts.age_at_store = facts.lifetime_s;
        // Fresh, but two minutes old: a cap below that refuses it.
        if (shape == 6) facts.age_at_store = 120;
        // The shapes carry no evaluated stale facts, so grace never applies
        // to them: every verdict is the 1.17 one.
        const HtmlServeVerdict v = ClassifyHtmlForServe(request, facts);
        CheckGraceVerdict(request, facts);
        if (v.stale)
          Violation("served stale from facts that were not evaluated");
        const bool served = v.action == HtmlServeAction::kServeHtml ||
                            v.action == HtmlServeAction::kServeMarkdown;
        if (served && (request.has_range || request.has_origin ||
                       !request.method_cacheable)) {
          Violation("served a request the cache never answers");
        }
        if (v.action == HtmlServeAction::kServeMarkdown &&
            (!request.wants_markdown || facts.no_transform || facts.withheld ||
             (request.html_fallback &&
              mode == HtmlCacheMode::kServeCachedHtml))) {
          Violation("served Markdown that may not be served");
        }
        if (served && (!facts.store_v2 ||
                       facts.entry_policy_stamp != request.policy_stamp ||
                       (!facts.anonymous_recorded &&
                        !(request.explicit_public && facts.explicit_shared)))) {
          Violation("served an entry this policy did not record for anyone");
        }
        if (served && shape == 5) Violation("served a stale entry");
        if (request.fresh_only && v.action == HtmlServeAction::kValidate) {
          Violation("fresh-only validated");
        }
        if (v.action == HtmlServeAction::kServeHtml) {
          if (mode != HtmlCacheMode::kServeCachedHtml) {
            Violation("served HTML outside serve-cached-html");
          }
          if (request.html_max_lifetime_s != 0 &&
              v.age_s >= request.html_max_lifetime_s) {
            Violation("served HTML at or past the cap");
          }
          if (request.conditional) Violation("served HTML to a conditional");
          const bool known = request.agent_class >= 1 &&
                             request.agent_class <= kHtmlMaxAgentClass;
          if (request.scope == HtmlServeScope::kAgents && !known &&
              !(request.html_fallback && request.wants_markdown)) {
            Violation("served HTML outside its scope");
          }
        }
        if (static_cast<uint8_t>(v.reason) >= kHtmlServeReasonCount) {
          Violation("serve reason out of range");
        }
        out.push_back(v);
      }
    }
  }
  return out;
}

// A serve-side line from each verdict, built the way a front end builds it.
void FormatServeLines(const ParsedBlob& parsed,
                      const std::vector<HtmlServeVerdict>& verdicts) {
  for (const HtmlServeVerdict& v : verdicts) {
    const std::string age = std::to_string(v.age_s);
    std::vector<HtmlCacheDecisionField> fields = {
        {"ts_ms", "1700000000000"},
        {"host", "fuzz.example"},
        {"mode", HtmlCacheModeName(HtmlCacheMode::kServeVariants)},
        {"action", HtmlServeActionName(v.action)},
        {"reason", HtmlServeReasonName(v.reason)},
        {"request", parsed.req_accept.has_value() ? "accept_markdown" : "none"},
        {"variant", "markdown"},
        {"binding",
         v.reason == HtmlServeReason::kBindingStale ? "stale" : "live"},
        {"age_s", age},
    };
    const std::string agent_class = std::to_string(
        parsed.agent_class <= kHtmlMaxAgentClass ? parsed.agent_class : 0);
    fields.push_back(
        {"scope", parsed.scope == HtmlServeScope::kAll ? "all" : "agents"});
    fields.push_back({"agent_class", agent_class});
    if (!parsed.req_headers.empty() &&
        IsHttpToken(parsed.req_headers.front().first) &&
        parsed.req_headers.front().first.size() <= kMaxHtmlStoreDetailBytes) {
      fields.push_back({"detail", parsed.req_headers.front().first});
    }
    if (!HtmlCacheDecisionCApiAdmits(fields)) {
      Violation("the C API gate refused a serve-side line");
    }
    const std::optional<std::string> line = FormatHtmlCacheDecisionLine(fields);
    if (!line.has_value()) Violation("a serve-side line was refused");
    CheckLine(line);
  }
}

void CheckLine(const std::optional<std::string>& line) {
  if (!line.has_value()) return;
  if (line->empty() || line->front() != '{' || line->back() != '}') {
    Violation("decision line is not an object");
  }
  if (line->find_first_of("\r\n") != std::string::npos) {
    Violation("decision line contains a line break");
  }
}

// The qualified no-cache oracle.  It reads every `no-cache` element of every
// Cache-Control line, as CacheControlDirectiveSplitter splits the line (so a
// `no-cache` inside a quoted argument of a well-formed line, such as
// `ext="x, no-cache=Link"`, is text, not a directive), and reads its argument
// itself.  When the parsed flags say the response's no-cache is NOT blanket,
// every such element must carry an argument, and every name in it must be
// Set-Cookie or Set-Cookie2.  The parser may be stricter than this (it reads
// more lines as blanket, e.g. a quoted comma anywhere on a line), never
// looser.
bool LowerEquals(std::string_view s, std::string_view lower) {
  return NameIs(s, lower);
}

std::string_view TrimSpaces(std::string_view s) {
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) {
    s.remove_prefix(1);
  }
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) {
    s.remove_suffix(1);
  }
  return s;
}

bool OnlyCookieNames(std::string_view list) {
  bool any = false;
  while (true) {
    const size_t comma = list.find(',');
    const std::string_view name = TrimSpaces(list.substr(0, comma));
    if (!LowerEquals(name, "set-cookie") && !LowerEquals(name, "set-cookie2")) {
      return false;
    }
    any = true;
    if (comma == std::string_view::npos) break;
    list.remove_prefix(comma + 1);
  }
  return any;
}

void CheckNoCacheVerified(const ParsedBlob& parsed) {
  OriginCacheControl cc;
  std::vector<std::string_view> lines;
  for (const auto& [name, value] : parsed.headers) {
    if (!NameIs(name, "cache-control")) continue;
    AccumulateOriginCacheControl(value, &cc);
    lines.emplace_back(value);
  }
  const uint16_t f = cc.cc_flags;
  if ((f & AlternateMetadata::kCCOriginNoCacheVerified) != 0 &&
      (f & AlternateMetadata::kCCOriginNoCacheQualified) == 0) {
    Violation("no-cache verified without a qualified no-cache");
  }
  if ((f & AlternateMetadata::kCCOriginNoCache) == 0 || NoCacheIsBlanket(f)) {
    return;
  }
  for (std::string_view line : lines) {
    CacheControlDirectiveSplitter split(line);
    for (std::string_view element; split.Next(&element);) {
      const size_t eq = element.find('=');
      if (!LowerEquals(TrimSpaces(element.substr(0, eq)), "no-cache")) {
        continue;
      }
      if (eq == std::string_view::npos) {
        Violation("a bare no-cache read as not blanket");
      }
      std::string_view rest = TrimSpaces(element.substr(eq + 1));
      std::string_view names;
      if (!rest.empty() && rest.front() == '"') {
        rest.remove_prefix(1);
        names = rest.substr(0, rest.find('"'));
      } else {
        names = rest;
      }
      if (!OnlyCookieNames(names)) {
        Violation("a no-cache naming another field read as not blanket");
      }
    }
  }
}

// The directive names a verdict's Cache-Control bits stand for, as the
// decision line's `cc` grammar takes them.
std::string CacheControlNames(uint16_t flags) {
  struct Bit {
    uint16_t bit;
    std::string_view name;
  };
  static constexpr Bit kBits[] = {
      {AlternateMetadata::kCCOriginImmutable, "immutable"},
      {AlternateMetadata::kCCOriginMustRevalidate, "must-revalidate"},
      {AlternateMetadata::kCCOriginNoCache, "no-cache"},
      {AlternateMetadata::kCCOriginNoStore, "no-store"},
      {AlternateMetadata::kCCOriginNoTransform, "no-transform"},
      {AlternateMetadata::kCCOriginPrivate, "private"},
      {AlternateMetadata::kCCOriginProxyRevalidate, "proxy-revalidate"},
      {AlternateMetadata::kCCOriginPublic, "public"},
      {AlternateMetadata::kCCOriginSMaxagePresent, "s-maxage"},
  };
  std::string out;
  for (const Bit& b : kBits) {
    if ((flags & b.bit) == 0) continue;
    if (!out.empty()) out.push_back(',');
    out.append(b.name);
  }
  return out;
}

// The `rule` grammar (C API 1.19) read a second way, by shape: one or two
// decimal digits (no leading zero, at most 63), a colon, then exactly eight
// lowercase hex digits.
bool RuleRefByShape(std::string_view v) {
  const auto hex = [](char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
  };
  const auto digit = [](char c) { return c >= '0' && c <= '9'; };
  if (v.size() == 10) {
    if (!digit(v[0]) || v[1] != ':') return false;
  } else if (v.size() == 11) {
    if (!digit(v[0]) || !digit(v[1]) || v[2] != ':') return false;
    if (v[0] == '0' || (v[0] - '0') * 10 + (v[1] - '0') > 63) return false;
  } else {
    return false;
  }
  return std::all_of(v.end() - 8, v.end(), hex);
}

void CheckRuleValue(std::string_view value) {
  if (HtmlCacheDecisionValueFits("rule", value) != RuleRefByShape(value)) {
    Violation("the rule grammar disagrees with its shape");
  }
  const std::vector<HtmlCacheDecisionField> fields = {
      {"mode", "report-only"}, {"reason", "rule_off"}, {"rule", value}};
  const std::optional<std::string> line = FormatHtmlCacheDecisionLine(fields);
  if (line.has_value() != RuleRefByShape(value)) {
    Violation("a rule line formatted outside the rule grammar");
  }
  if (line.has_value() && !HtmlCacheDecisionCApiAdmits(fields)) {
    Violation("the C API gate refused a report-only rule line");
  }
}

void FormatOne(const ParsedBlob& parsed, const HtmlStoreVerdict& v) {
  // The header lines as key/value pairs: mostly unknown keys, and values
  // outside every grammar, which must be refused cleanly.
  std::vector<HtmlCacheDecisionField> raw;
  raw.reserve(parsed.headers.size());
  for (const auto& [name, value] : parsed.headers) {
    raw.push_back({name, value});
    if (name == "rule") CheckRuleValue(value);
  }
  CheckLine(FormatHtmlCacheDecisionLine(raw));
  (void)HtmlCacheDecisionDedupKey(raw);

  // The canonical field set for this verdict, each value built the way a
  // front end builds it.  A fact the grammar cannot carry (a path with a
  // query, a raw Vary token that is not a token) is left out rather than
  // bent to fit: an absent key is how the line says "null".  What is given
  // must format.
  const std::string status = std::to_string(parsed.status);
  const std::string size = std::to_string(parsed.body_bytes);
  const std::string lifetime = std::to_string(v.lifetime_s);
  const std::string before = std::to_string(HtmlCacheFnv1a64(parsed.body));
  const std::string cc = CacheControlNames(v.cc_flags);
  const std::string reason = v.reason_code();
  std::string vary;
  bool vary_fits = !v.vary_tokens.empty();
  for (const std::string& token : v.vary_tokens) {
    if (!IsHttpToken(token)) {
      vary_fits = false;
      break;
    }
    if (!vary.empty()) vary.push_back(',');
    vary.append(token);
  }
  vary_fits = vary_fits && HtmlCacheDecisionValueFits("vary", vary);
  std::string validators;
  bool etag = false;
  bool last_modified = false;
  for (const auto& [name, value] : parsed.headers) {
    if (NameIs(name, "etag")) etag = true;
    if (NameIs(name, "last-modified")) last_modified = true;
  }
  if (etag) validators = "etag";
  if (last_modified)
    validators += validators.empty() ? "last_modified" : ",last_modified";
  if (validators.empty()) validators = "none";
  std::string request_facts;
  if (parsed.authorization) request_facts = "authorization";
  if (parsed.cookie)
    request_facts += request_facts.empty() ? "cookie" : ",cookie";
  if (request_facts.empty()) request_facts = "none";
  std::string sidecar;
  if (v.sidecar_evaluated) {
    switch (v.sidecar.verdict) {
      case SidecarVerdict::kSwapEligible:
        sidecar =
            v.sidecar.payload.empty() ? "eligible_empty" : "eligible_block";
        break;
      case SidecarVerdict::kFallThrough:
        sidecar = "fall_through";
        if (v.reason == HtmlStoreReason::kHeaders && !v.detail.empty()) {
          sidecar.push_back(':');
          sidecar.append(v.detail);
        }
        break;
      case SidecarVerdict::kNeverOptimized:
        sidecar = v.reason == HtmlStoreReason::kNonceLink ? "never:nonce_link"
                                                          : "never:nonce_csp";
        break;
    }
  }
  const std::string_view path = std::string_view(parsed.path).substr(0, 300);
  bool path_fits = !path.empty();
  for (char c : path) {
    const auto u = static_cast<unsigned char>(c);
    if (u <= 0x1F || u == 0x7F || c == '?' || c == '#' || c == '%' ||
        c == ';') {
      path_fits = false;
    }
  }

  std::vector<HtmlCacheDecisionField> canonical = {
      {"ts_ms", "1700000000000"},
      {"host", "fuzz.example"},
      {"mode", HtmlCacheModeName(HtmlCacheMode::kServeVariants)},
      {"action", HtmlStoreActionName(v.action)},
      {"reason", reason},
      {"status", status},
      {"size", size},
      {"lifetime_s", lifetime},
      {"validators", validators},
      {"request", request_facts},
      {"before", before},
  };
  if (path_fits) canonical.push_back({"path", path});
  if (!cc.empty()) canonical.push_back({"cc", cc});
  if (vary_fits) canonical.push_back({"vary", vary});
  if (!sidecar.empty()) canonical.push_back({"sidecar", sidecar});
  if (v.reason == HtmlStoreReason::kPersonalisationSignal) {
    canonical.push_back({"personalisation", v.detail});
  }
  for (const HtmlCacheDecisionField& field : canonical) {
    if (!HtmlCacheDecisionValueFits(field.key, field.value)) {
      Violation("a canonical decision value is outside its grammar");
    }
  }
  const std::optional<std::string> line =
      FormatHtmlCacheDecisionLine(canonical);
  if (!line.has_value()) Violation("canonical decision fields were refused");
  CheckLine(line);
  (void)HtmlCacheDecisionDedupKey(canonical);
}

std::string Blob(std::initializer_list<std::string_view> lines,
                 std::string_view body = "<html><body>ok</body></html>") {
  std::string out;
  for (std::string_view line : lines) {
    out.append(line);
    out.push_back('\n');
  }
  out.push_back('\n');
  out.append(body);
  return out;
}

std::vector<std::string> BuildSeeds() {
  constexpr std::string_view kType = "Content-Type: text/html; charset=utf-8";
  constexpr std::string_view kAge = "Cache-Control: max-age=300";
  std::vector<std::string> seeds;
  // Serve requests.
  seeds.push_back(Blob({":req-accept: text/markdown", kType, kAge}));
  seeds.push_back(
      Blob({":req-accept: text/markdown", ":req-range: 1", kType, kAge}));
  seeds.push_back(
      Blob({":req-accept: text/markdown", ":req-origin: 1", kType, kAge}));
  seeds.push_back(
      Blob({":req-accept: text/markdown", ":serve-method: POST", kType, kAge}));
  seeds.push_back(
      Blob({":req-accept: text/markdown;q=0.5, text/html",
            ":req-cache-control: max-age=abc, No-Cache", kType, kAge}));
  seeds.push_back(Blob({":req-accept: text/markdown",
                        ":req-cache-control: min-fresh=400", kType, kAge}));
  seeds.push_back(Blob({":req-accept: */*", ":serve-method: HEAD",
                        ":req-cache-control: min-fresh=99999999999999999999",
                        kType, kAge}));
  // A storable response.
  seeds.push_back(Blob({kType, kAge, "ETag: \"v1\""}));
  // Request-side facts.
  seeds.push_back(Blob({":no-store: 1", kType, kAge}));
  seeds.push_back(Blob({":req-min-fresh: 9223372036854775807",
                        ":req-max-age: 9223372036854775807", kType, kAge}));
  // Saturating and conflicting lifetimes.
  seeds.push_back(Blob({kType, "Cache-Control: max-age=99999999999"}));
  seeds.push_back(Blob({kType, "Cache-Control: max-age=0",
                        "Cache-Control: max-age=86400", "ETag: \"v1\""}));
  // One per refusal reason, in rule order.
  seeds.push_back(Blob({":method: HEAD", kType, kAge}));
  seeds.push_back(Blob({":status: 404", kType, kAge}));
  seeds.push_back(Blob({":incomplete: 1", kType, kAge}));
  seeds.push_back(Blob({kType, kAge, "Content-Range: bytes 0-9/100"}));
  seeds.push_back(Blob({":path: /search?q=1", kType, kAge}));
  seeds.push_back(
      Blob({":path: /img/a.jpg.pagespeed.ce.HASH.html", kType, kAge}));
  seeds.push_back(Blob({"Content-Type: application/xhtml+xml", kAge}));
  seeds.push_back(Blob({kType, kAge, "Content-Encoding: gzip"}));
  seeds.push_back(Blob({":authorization: 1", kType, kAge}));
  seeds.push_back(Blob({kType, kAge, "Set-Cookie: sid=1; HttpOnly"}));
  seeds.push_back(
      Blob({kType, "Cache-Control: private=\"Set-Cookie\", max-age=60"}));
  seeds.push_back(Blob({kType, "Cache-Control: no-store"}));
  seeds.push_back(Blob({":cookie: 1", kType, kAge}));
  seeds.push_back(Blob({kType, kAge, "Vary: *"}));
  seeds.push_back(Blob({kType, kAge, "Vary: Accept-Encoding, Cookie"}));
  seeds.push_back(Blob({kType, kAge, "Vary: \"x\""}));
  seeds.push_back(Blob({kType, kAge, "X-Request-Id: abc123"}));
  seeds.push_back(Blob(
      {kType, kAge, "Content-Security-Policy: script-src 'nonce-r4nd0m'"}));
  seeds.push_back(
      Blob({kType, kAge, "Link: </a.css>; rel=preload; nonce=r4nd0m"}));
  seeds.push_back(Blob({kType}));
  seeds.push_back(Blob({kType, "Cache-Control: no-cache"}));
  // Qualified no-cache: Set-Cookie only is reusable while fresh, any other
  // name (or a list the comma split reads differently) is blanket.
  seeds.push_back(
      Blob({kType, "Cache-Control: max-age=60, no-cache=\"Set-Cookie\""}));
  seeds.push_back(Blob({":grace: 3600", kType,
                        "Cache-Control: max-age=60, no-cache=Set-Cookie2"}));
  seeds.push_back(Blob({kType, kAge, "Set-Cookie: sid=1",
                        "Cache-Control: max-age=60, no-cache=\"Set-Cookie\""}));
  seeds.push_back(Blob({kType, "ETag: \"v\"",
                        "Cache-Control: max-age=60, no-cache=\"Set-Cookie\", "
                        "ext=\"x, no-cache=Link\""}));
  seeds.push_back(
      Blob({kType, "ETag: \"v\"", "Cache-Control: no-cache=\"Set-Cookie\"",
            "Cache-Control: no-cache=\"X-Foo\", max-age=60"}));
  // A no-cache inside a quoted argument on a line of its own is text, not a
  // second no-cache.
  seeds.push_back(Blob({kType, "ETag: \"v\"",
                        "Cache-Control: max-age=60, no-cache=\"Set-Cookie\"",
                        "Cache-Control: ext=\"x, no-cache=Link\""}));
  seeds.push_back(Blob({kType, "ETag: \"v\"",
                        "Cache-Control: max-age=60, no-cache=\"Set-Cookie\"",
                        "Cache-Control: ext=\"x, no-cache, y\""}));
  seeds.push_back(Blob(
      {kType, "ETag: \"v\"", "Cache-Control: no-cache=\"x, max-age=99999\""}));
  seeds.push_back(Blob({":body-bytes: 99999999999", kType, kAge}));
  // Lifetime sources.
  seeds.push_back(Blob({kType, "Date: Sun, 06 Nov 1994 08:49:37 GMT",
                        "Expires: Sun, 06 Nov 1994 08:50:37 GMT"}));
  seeds.push_back(Blob(
      {kType, "Expires: 0", "Last-Modified: Sun, 06 Nov 1994 08:49:37 GMT"}));
  seeds.push_back(
      Blob({kType, "Cache-Control: s-maxage=60, max-age=0", "ETag: W/\"x\""}));
  seeds.push_back(Blob({kType, "Date: Sunday, 06-Nov-94 08:49:37 GMT",
                        "Expires: Sun Nov  6 08:50:37 1994"}));
  seeds.push_back(Blob({kType, kAge, "Vary: ,", "Vary: Accept-Encoding , "}));
  seeds.push_back(Blob({kType,
                        "Cache-Control: max-age=60, "
                        "stale-while-revalidate=600, stale-if-error=86400"}));
  seeds.push_back(Blob({kType, "Cache-Control: max-age=60, no-transform"}));
  // One per personalisation signal.
  for (std::string_view body : {
           "<meta name=\"csrf-token\" content=\"x\">",
           "<meta name=\"csrf-param\" content=\"y\">",
           "<input type=\"hidden\" name=\"_token\" value=\"x\">",
           "<input type=\"hidden\" name=\"csrf_value\" value=\"x\">",
           "<input type=\"hidden\" name=\"authenticity_token\" value=\"x\">",
           "<input type=\"hidden\" name=\"__RequestVerificationToken\">",
           "<input name=\"csrfmiddlewaretoken\" type=\"hidden\" value=\"x\">",
           "<input name=\"_wpnonce\" type=\"hidden\" value=\"x\">",
           "<form method=\"post\" action=\"/account/login\">",
           "<FORM METHOD=POST ACTION=/shop/Checkout>",
       }) {
    seeds.push_back(Blob({kType, kAge}, body));
  }
  seeds.push_back(
      Blob({kType, kAge},
           "<input data-x=\"" + std::string(5000, 'a') + "\" type=hidden>"));
  // Hostile shapes.
  seeds.push_back(Blob({kType, kAge, "X-Big: " + std::string(70000, 'a')}));
  seeds.push_back(Blob({kType, kAge, std::string(300, 'N') + ": v"}));
  seeds.push_back(Blob({kType, kAge}, std::string(70000, '<')));
  seeds.push_back(
      std::string("Date: Sun, 06 Nov 1994 08:49:37 GMT\r\nExpires:\tMon, 07 "
                  "Nov 1994 08:49:37 GMT\r\n\r\n"));
  seeds.push_back(
      std::string("\x01\x02: \xff\xfe\n:status\n: x\n::\nhost: \n\n"));
  seeds.push_back(std::string());
  // C API 1.15: the request guard, cookies and the serve scope.
  seeds.push_back(
      Blob({":req-header: X-Forwarded-Host: attacker.example", kType, kAge}));
  seeds.push_back(
      Blob({":req-header: X-Forwarded-Proto: http",
            ":req-header: X-Requested-With: XMLHttpRequest", kType, kAge}));
  seeds.push_back(Blob({":path: /a?b=1", ":req-header: X-Original-URL: /a?b=1",
                        ":req-header: X-Original-URL: /a?b=2", kType, kAge}));
  seeds.push_back(Blob(
      {":path: /a/b", ":req-header: X-Original-URL: /a/b/c", kType, kAge}));
  seeds.push_back(
      Blob({":path: /a/b", ":req-header: X-Original-URL: /A/b", kType, kAge}));
  seeds.push_back(Blob(
      {":path: /a%20b", ":req-header: X-Original-URL: /a%2520b", kType, kAge}));
  seeds.push_back(Blob(
      {":path: /a//b", ":req-header: X-Original-URL: /a//b", kType, kAge}));
  seeds.push_back(Blob({":path: /a/%2e%2e/b.css", kType, kAge}));
  seeds.push_back(Blob({":path: /a\\b", kType, kAge}));
  seeds.push_back(
      Blob({":cookie-line: _ga=GA1.2.3; _gid=GA1.2.4", kType, kAge}));
  seeds.push_back(Blob({":cookie-line: _ga=1; sid=abc", ":explicit-public: 1",
                        kType, "Cache-Control: public, max-age=300"}));
  seeds.push_back(
      Blob({":cookie-line: abtest_home=b; =x", ":ignore-cookie: abtest_*",
            ":ignore-cookie: sess*", kType, kAge}));
  seeds.push_back(Blob({":cookie-line: \"", ":cookie-line: ;;", kType, kAge}));
  seeds.push_back(
      Blob({":cookie-line: sidebar=1; tokenizer=2; wordpress.logged_in_x=a",
            ":ignore-cookie: sidebar", ":ignore-cookie: tokenizer",
            ":ignore-cookie: wordpress.logged_in*", kType, kAge}));
  seeds.push_back(Blob({":cookie-line: _pk_id.1.abc=x; SID=1",
                        ":ignore-cookie: sid", kType, kAge}));
  seeds.push_back(
      Blob({":req-accept: text/html", ":scope: agents", ":agent-class: 3",
            ":fresh-only: 1", ":cap: 60", kType, kAge}));
  seeds.push_back(Blob({":req-accept: text/html", ":scope: all",
                        ":agent-class: 9", ":conditional: 1", kType, kAge}));
  seeds.push_back(Blob({":req-accept: text/markdown", ":html-fallback: 1",
                        ":fresh-only: 1", ":stamp: 7", kType, kAge}));
  // C API 1.18: the grace window and every stored-side veto.
  seeds.push_back(Blob({":req-accept: text/html", ":scope: all", ":grace: 3600",
                        ":cap: 7200", kType, "Cache-Control: max-age=60"}));
  seeds.push_back(
      Blob({":req-accept: text/markdown", ":grace: 3600", kType,
            "Cache-Control: max-age=60, stale-while-revalidate=30"}));
  seeds.push_back(Blob(
      {":grace: 3600", kType, "Cache-Control: max-age=60, must-revalidate"}));
  seeds.push_back(Blob(
      {":grace: 3600", kType, "Cache-Control: max-age=60, proxy-revalidate"}));
  seeds.push_back(
      Blob({":grace: 3600", kType, "Cache-Control: public, s-maxage=60"}));
  seeds.push_back(
      Blob({":grace: 3600", kType,
            "Cache-Control: s-maxage=60, stale-while-revalidate=120"}));
  seeds.push_back(Blob({":grace: 3600", kType,
                        "Cache-Control: max-age=60, stale-while-revalidate=x",
                        "Cache-Control: stale-if-error=5, stale-if-error=6"}));
  seeds.push_back(Blob({":grace: 3600", kType,
                        "Cache-Control: max-age=60, community=\"x, "
                        "stale-while-revalidate=30"}));
  seeds.push_back(Blob({":grace: 3600", ":req-cache-control: max-age=7200",
                        kType, "Cache-Control: max-age=60"}));
  seeds.push_back(
      Blob({":grace: 90000", ":cookie-line: sid=1", ":explicit-public: 1",
            kType, "Cache-Control: public, max-age=60"}));
  // C API 1.19: the rule key, in and out of its grammar.
  seeds.push_back(Blob({kType, kAge, "rule: 63:0a1b2c3d"}));
  seeds.push_back(Blob({kType, kAge, "rule: 64:0a1b2c3d"}));
  seeds.push_back(Blob({kType, kAge, "rule: 01:0A1B2C3D"}));
  seeds.push_back(Blob({kType, kAge, "rule: /cart*"}));
  return seeds;
}

}  // namespace

HtmlStoreVerdict ClassifyHtmlCachePolicyFuzzBlob(std::string_view blob) {
  return Classify(ParseBlob(blob));
}

std::vector<HtmlServeVerdict> ServeHtmlCachePolicyFuzzBlob(
    std::string_view blob) {
  return ServeRequestVerdicts(ParseBlob(blob));
}

void HtmlCachePolicyFuzzOne(std::string_view blob) {
  const ParsedBlob parsed = ParseBlob(blob);
  const HtmlStoreVerdict verdict = Classify(parsed);
  CheckStoreVerdict(parsed, verdict);
  if (parsed.no_store && verdict.stores()) {
    Violation("stored a response to a no-store request");
  }
  CheckServe(parsed, verdict);
  CheckGrace(parsed, verdict);
  CheckNoCacheVerified(parsed);
  FormatOne(parsed, verdict);
  FormatServeLines(parsed, ServeRequestVerdicts(parsed));
  for (const auto& [name, value] : parsed.headers) {
    (void)ParseHttpDateSeconds(value, parsed.now);
  }
  (void)FindPersonalisationSignal(parsed.body);
}

std::vector<std::pair<std::string, std::string>> HtmlCachePolicyFuzzBlobHeaders(
    std::string_view blob) {
  return ParseBlob(blob).headers;
}

const std::vector<std::string>& HtmlCachePolicyFuzzSeeds() {
  static const std::vector<std::string> seeds = BuildSeeds();
  return seeds;
}

int DumpHtmlCachePolicyFuzzCorpus(const std::string& dir) {
  // Create the directory ourselves: a corpus-seeding step should not depend
  // on the caller having made it.
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  if (ec) {
    std::fprintf(stderr, "dump_corpus: cannot create %s: %s\n", dir.c_str(),
                 ec.message().c_str());
    return 1;
  }
  size_t written = 0;
  for (const std::string& seed : HtmlCachePolicyFuzzSeeds()) {
    char path[4096];
    std::snprintf(path, sizeof(path), "%s/seed-%02zu", dir.c_str(), written);
    FILE* f = std::fopen(path, "wb");
    if (f == nullptr) {
      std::fprintf(stderr, "dump_corpus: cannot write %s\n", path);
      return 1;
    }
    if (!seed.empty() &&
        std::fwrite(seed.data(), 1, seed.size(), f) != seed.size()) {
      std::fprintf(stderr, "dump_corpus: short write on %s\n", path);
      std::fclose(f);
      return 1;
    }
    if (std::fclose(f) != 0) {
      std::fprintf(stderr, "dump_corpus: close failed on %s\n", path);
      return 1;
    }
    ++written;
  }
  std::fprintf(stderr, "dump_corpus: %zu seeds written to %s\n", written,
               dir.c_str());
  return 0;
}

}  // namespace pagespeed::fuzz

#if defined(HTML_CACHE_POLICY_FUZZ_NO_MAIN)
// Linked into the seed-replay test, which supplies its own entry point.
#elif defined(HTML_CACHE_POLICY_LIBFUZZER)
// Coverage-guided entry point.  Link with -fsanitize=fuzzer,address.
extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  pagespeed::fuzz::HtmlCachePolicyFuzzOne(
      std::string_view(reinterpret_cast<const char*>(data), size));
  return 0;
}
#else
int main(int argc, char** argv) {
  if (argc > 1) {
    const std::string_view arg1(argv[1]);
    constexpr std::string_view kDumpPrefix = "--dump_corpus=";
    if (arg1.substr(0, kDumpPrefix.size()) == kDumpPrefix) {
      return pagespeed::fuzz::DumpHtmlCachePolicyFuzzCorpus(
          std::string(arg1.substr(kDumpPrefix.size())));
    }
  }
  size_t n = 0;
  for (const std::string& seed : pagespeed::fuzz::HtmlCachePolicyFuzzSeeds()) {
    pagespeed::fuzz::HtmlCachePolicyFuzzOne(seed);
    ++n;
  }
  for (int i = 1; i < argc; ++i) {
    FILE* f = std::fopen(argv[i], "rb");
    if (f == nullptr) {
      std::fprintf(stderr, "skip: cannot open %s\n", argv[i]);
      continue;
    }
    std::string buf;
    char chunk[65536];
    size_t got;
    while ((got = std::fread(chunk, 1, sizeof(chunk), f)) > 0) {
      buf.append(chunk, got);
    }
    std::fclose(f);
    pagespeed::fuzz::HtmlCachePolicyFuzzOne(buf);
    ++n;
  }
  std::fprintf(stderr,
               "html cache policy fuzz harness: %zu inputs processed clean\n",
               n);
  return 0;
}
#endif
