// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// PageSpeed 2.0 - Font preload selection

#include "src/worker/font_preload.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "absl/container/flat_hash_map.h"
#include "absl/strings/ascii.h"
#include "absl/strings/match.h"
#include "absl/strings/numbers.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/str_split.h"
#include "absl/strings/strip.h"
#include "src/browser/optimization_profile.h"
#include "src/worker/font_url_extractor.h"
#include "src/worker/html_scanner.h"

namespace pagespeed {

std::string_view FontPreloadDropName(FontPreloadDrop reason) {
  switch (reason) {
    case FontPreloadDrop::kCrossOrigin:
      return "cross-origin";
    case FontPreloadDrop::kCssIncomplete:
      return "stylesheet not completely known";
    case FontPreloadDrop::kNotInCurrentCss:
      return "not a woff2 source of the current stylesheet";
    case FontPreloadDrop::kBadUnicodeRange:
      return "unicode-range does not parse";
    case FontPreloadDrop::kNoCharacters:
      return "no page text in its unicode-range";
    case FontPreloadDrop::kAuthorDuplicate:
      return "already preloaded by the page";
    case FontPreloadDrop::kUrlForm:
      return "no preload URL names it on every host the page is served under";
    case FontPreloadDrop::kCsp:
      return "Content-Security-Policy";
    case FontPreloadDrop::kGate:
      return "preload URL or sub-resource gate";
    case FontPreloadDrop::kCap:
      return "over the per-page cap";
  }
  return "unknown";
}

std::optional<std::vector<UnicodeRangeInterval>> ParseUnicodeRange(
    std::string_view range) {
  std::vector<UnicodeRangeInterval> out;
  range = absl::StripAsciiWhitespace(range);
  if (range.empty()) {
    out.push_back({0, 0x10FFFF});
    return out;
  }
  for (std::string_view part : absl::StrSplit(range, ',')) {
    part = absl::StripAsciiWhitespace(part);
    if (part.size() < 3 || (part[0] != 'U' && part[0] != 'u') ||
        part[1] != '+') {
      return std::nullopt;
    }
    part.remove_prefix(2);
    auto hex = [](std::string_view digits, uint32_t* value) {
      if (digits.empty() || digits.size() > 6) return false;
      uint32_t v = 0;
      for (char c : digits) {
        if (!absl::ascii_isxdigit(static_cast<unsigned char>(c))) return false;
        const char d = absl::ascii_tolower(static_cast<unsigned char>(c));
        v = v * 16 + static_cast<uint32_t>(d <= '9' ? d - '0' : d - 'a' + 10);
      }
      *value = v;
      return true;
    };
    UnicodeRangeInterval interval;
    const size_t dash = part.find('-');
    if (dash != std::string_view::npos) {
      if (!hex(part.substr(0, dash), &interval.lo) ||
          !hex(part.substr(dash + 1), &interval.hi)) {
        return std::nullopt;
      }
    } else if (part.find('?') != std::string_view::npos) {
      std::string lo(part);
      std::string hi(part);
      std::replace(lo.begin(), lo.end(), '?', '0');
      std::replace(hi.begin(), hi.end(), '?', 'F');
      if (!hex(lo, &interval.lo) || !hex(hi, &interval.hi)) {
        return std::nullopt;
      }
    } else {
      if (!hex(part, &interval.lo)) return std::nullopt;
      interval.hi = interval.lo;
    }
    if (interval.lo > interval.hi) return std::nullopt;
    interval.hi = std::min<uint32_t>(interval.hi, 0x10FFFF);
    out.push_back(interval);
  }
  return out;
}

namespace {

// `resolved` (ResolveAgainstBase's forms) as an absolute URL without its
// fragment: a hostless result is a path on the page's own origin.
std::string AbsoluteWithoutFragment(std::string_view resolved,
                                    std::string_view origin) {
  std::string out = resolved.starts_with("/") && !resolved.starts_with("//")
                        ? absl::StrCat(origin, resolved)
                        : std::string(resolved);
  const size_t hash = out.find('#');
  if (hash != std::string::npos) out.resize(hash);
  return out;
}

bool IsAbsoluteHttp(std::string_view url) {
  return absl::StartsWithIgnoreCase(url, "https://") ||
         absl::StartsWithIgnoreCase(url, "http://");
}

bool IsRootRelative(std::string_view url) {
  return url.starts_with("/") && !url.starts_with("//");
}

// A reference that resolves against the document's own host: no scheme and
// not protocol-relative. (The browser strips leading and trailing C0 and
// spaces; a reference with them counts as not host-relative.)
bool IsHostRelativeReference(std::string_view href) {
  auto slash = [](char c) { return c == '/' || c == '\\'; };
  // Two slashes of either kind start a protocol-relative reference.
  if (href.size() >= 2 && slash(href[0]) && slash(href[1])) return false;
  const size_t delim = href.find_first_of(":/?#\\");
  if (delim != std::string_view::npos && href[delim] == ':') return false;
  return href.empty() || (static_cast<unsigned char>(href.front()) > 0x20 &&
                          static_cast<unsigned char>(href.back()) > 0x20);
}

}  // namespace

FontPreloadPage FontPreloadPageFor(const HtmlScanResult& scan,
                                   std::string_view page_url,
                                   std::string_view page_host,
                                   std::string_view page_scheme,
                                   std::string_view combined_css,
                                   bool combined_css_missing) {
  FontPreloadPage page;
  // Without the scan's font preload inputs nothing can be checked: an empty
  // origin drops every candidate.
  // An unknown scheme leaves the page's origin unknown.
  if (page_host.empty() || page_scheme.empty() ||
      !scan.font_preload_inputs_collected) {
    return page;
  }
  page.origin = absl::StrCat(absl::AsciiStrToLower(page_scheme), "://",
                             absl::AsciiStrToLower(page_host));
  page.body_code_points = &scan.body_code_points;
  const std::vector<DocumentBase> bases =
      PossibleDocumentBases(page_url, scan, page_host, page_scheme);
  const std::string own_prefix = page.origin + "/";

  // Complete: every declared sheet gathered, the whole document scanned, and
  // every sheet on the page's own origin, where a root-relative font URL in
  // it names the same font it names in the document.
  page.css_complete = !combined_css_missing && !scan.passed_through;
  for (const StylesheetLink& sheet : scan.stylesheets) {
    if (!page.css_complete) break;
    const std::optional<std::string> resolved =
        ResolveUnderEveryBase(bases, sheet.href);
    if (!resolved.has_value() ||
        !AbsoluteWithoutFragment(*resolved, page.origin)
             .starts_with(own_prefix)) {
      page.css_complete = false;
    }
  }

  // A root-relative font source names the same font on every host the
  // stored page is served under only when it resolves against the visitor's
  // host: no <base href> may apply, and every sheet must be linked by a
  // host-relative reference.
  bool root_relative_is_portable =
      !scan.has_base_href && scan.candidate_base_hrefs.empty();
  for (const StylesheetLink& sheet : scan.stylesheets) {
    if (!IsHostRelativeReference(sheet.href)) {
      root_relative_is_portable = false;
    }
  }

  if (page.css_complete) {
    const std::vector<std::string> sources =
        ExtractFontUrls(combined_css, kMaxCssFontSources);
    if (sources.size() >= kMaxCssFontSources) page.css_complete = false;
    absl::flat_hash_map<std::string, size_t> index_of;
    index_of.reserve(sources.size());
    for (const std::string& source : sources) {
      const bool root_relative = IsRootRelative(source);
      if (!root_relative && !IsAbsoluteHttp(source)) continue;
      const std::optional<std::string> resolved =
          ResolveUnderEveryBase(bases, source);
      if (!resolved.has_value() || resolved->empty()) continue;
      FontPreloadPage::CssFontSource font;
      font.absolute = AbsoluteWithoutFragment(*resolved, page.origin);
      if (!root_relative) {
        font.href = font.absolute;
      } else if (root_relative_is_portable &&
                 font.absolute.starts_with(own_prefix)) {
        // The resolved path, as the browser requests it on any host.
        font.href = font.absolute.substr(page.origin.size());
      }
      // First seen keeps its place; the index holds its own copy of each
      // key, since css_fonts moves its strings as it grows.
      const auto [it, inserted] =
          index_of.try_emplace(font.absolute, page.css_fonts.size());
      if (inserted) {
        page.css_fonts.push_back(std::move(font));
      } else if (page.css_fonts[it->second].href != font.href) {
        page.css_fonts[it->second].href.clear();  // written both ways
      }
    }
  }

  for (const std::string& href : scan.font_preload_hrefs) {
    const std::optional<std::string> resolved =
        ResolveUnderEveryBase(bases, href);
    if (!resolved.has_value() || resolved->empty()) continue;
    page.author_preloads.push_back(
        AbsoluteWithoutFragment(*resolved, page.origin));
  }
  return page;
}

FontPreloadSelection SelectFontPreloadCandidates(
    const std::vector<FontPreloadCandidate>& ranked,
    const FontPreloadPage& page) {
  FontPreloadSelection out;
  const std::string origin_prefix = page.origin + "/";
  for (const FontPreloadCandidate& candidate : ranked) {
    auto drop = [&](FontPreloadDrop reason) {
      out.dropped.push_back({candidate.url, reason});
    };
    if (page.origin.empty() || !candidate.url.starts_with(origin_prefix)) {
      drop(FontPreloadDrop::kCrossOrigin);
      continue;
    }
    if (!page.css_complete) {
      drop(FontPreloadDrop::kCssIncomplete);
      continue;
    }
    auto font = std::find_if(
        page.css_fonts.begin(), page.css_fonts.end(),
        [&](const auto& f) { return f.absolute == candidate.url; });
    if (font == page.css_fonts.end()) {
      drop(FontPreloadDrop::kNotInCurrentCss);
      continue;
    }
    if (font->href.empty()) {
      drop(FontPreloadDrop::kUrlForm);
      continue;
    }
    const auto intervals = ParseUnicodeRange(candidate.unicode_range);
    if (!intervals.has_value()) {
      drop(FontPreloadDrop::kBadUnicodeRange);
      continue;
    }
    if (page.body_code_points != nullptr) {
      bool any = false;
      for (const UnicodeRangeInterval& interval : *intervals) {
        if (page.body_code_points->MayIntersect(interval.lo, interval.hi)) {
          any = true;
          break;
        }
      }
      if (!any) {
        drop(FontPreloadDrop::kNoCharacters);
        continue;
      }
    }
    if (std::find(page.author_preloads.begin(), page.author_preloads.end(),
                  candidate.url) != page.author_preloads.end()) {
      drop(FontPreloadDrop::kAuthorDuplicate);
      continue;
    }
    if (std::find(out.urls.begin(), out.urls.end(), font->href) !=
        out.urls.end()) {
      continue;  // listed twice in the profile: one preload
    }
    out.urls.push_back(font->href);
  }
  return out;
}

namespace {

enum class SourceVerdict : uint8_t { kAllows, kNoMatch, kUnsure };

struct Origin {
  std::string scheme;
  std::string host;
  int port = 0;
};

int DefaultPort(std::string_view scheme) {
  if (scheme == "https") return 443;
  if (scheme == "http") return 80;
  return -1;
}

std::optional<Origin> ParseOrigin(std::string_view origin) {
  const size_t sep = origin.find("://");
  if (sep == std::string_view::npos) return std::nullopt;
  Origin o;
  o.scheme = absl::AsciiStrToLower(origin.substr(0, sep));
  std::string_view authority = origin.substr(sep + 3);
  if (authority.empty() || authority.find('/') != std::string_view::npos ||
      authority.find('@') != std::string_view::npos ||
      authority.front() == '[') {
    return std::nullopt;
  }
  const size_t colon = authority.rfind(':');
  o.port = DefaultPort(o.scheme);
  if (colon != std::string_view::npos) {
    if (!absl::SimpleAtoi(authority.substr(colon + 1), &o.port)) {
      return std::nullopt;
    }
    authority = authority.substr(0, colon);
  }
  if (o.port < 0 || authority.empty()) return std::nullopt;
  o.host = absl::AsciiStrToLower(authority);
  return o;
}

// One source expression of a source list, for a font or a script file on
// the page's own origin.
SourceVerdict MatchSource(std::string_view token, const Origin& self) {
  const std::string lower = absl::AsciiStrToLower(token);
  if (lower == "'self'" || lower == "*") return SourceVerdict::kAllows;
  if (lower == "'none'") return SourceVerdict::kNoMatch;
  if (lower.starts_with("'")) {
    // Nonces, hashes, 'unsafe-*', 'strict-dynamic', 'report-sample': none
    // of them allow a URL.
    return SourceVerdict::kNoMatch;
  }
  // scheme-source ("https:").
  if (lower.ends_with(":") && lower.find('/') == std::string::npos &&
      lower.find('.') == std::string::npos) {
    const std::string_view scheme(lower.data(), lower.size() - 1);
    if (scheme == self.scheme) return SourceVerdict::kAllows;
    if (scheme == "http" && self.scheme == "https") {
      return SourceVerdict::kAllows;
    }
    return SourceVerdict::kNoMatch;
  }
  // host-source: [scheme://]host[:port][/path]
  std::string_view rest(lower);
  std::string scheme;
  const size_t sep = rest.find("://");
  if (sep != std::string_view::npos) {
    scheme = std::string(rest.substr(0, sep));
    rest.remove_prefix(sep + 3);
  }
  const size_t slash = rest.find('/');
  if (slash != std::string_view::npos) {
    if (rest.substr(slash) != "/") return SourceVerdict::kUnsure;  // a path
    rest = rest.substr(0, slash);
  }
  std::string_view host = rest;
  int port = -1;  // -1: the scheme's default
  bool any_port = false;
  const size_t colon = rest.rfind(':');
  if (colon != std::string_view::npos) {
    const std::string_view p = rest.substr(colon + 1);
    host = rest.substr(0, colon);
    if (p == "*") {
      any_port = true;
    } else if (!absl::SimpleAtoi(p, &port)) {
      return SourceVerdict::kUnsure;
    }
  }
  if (host.empty() || host.find('@') != std::string_view::npos ||
      host.front() == '[') {
    return SourceVerdict::kUnsure;
  }
  if (!scheme.empty() && scheme != self.scheme &&
      !(scheme == "http" && self.scheme == "https")) {
    return SourceVerdict::kNoMatch;
  }
  bool host_matches = false;
  if (host.starts_with("*.")) {
    const std::string_view suffix = host.substr(1);  // ".example.com"
    host_matches = self.host.size() > suffix.size() &&
                   std::string_view(self.host).ends_with(suffix);
  } else if (host.find('*') != std::string_view::npos) {
    return SourceVerdict::kUnsure;
  } else {
    host_matches = host == self.host;
  }
  if (!host_matches) return SourceVerdict::kNoMatch;
  if (any_port) return SourceVerdict::kAllows;
  if (port < 0) {
    // No port: the default port of the source's scheme, else the page's.
    // An upgrade from http's 80 to https's 443 is allowed too.
    const int expected = DefaultPort(scheme.empty() ? self.scheme : scheme);
    if (self.port == expected ||
        (expected == 80 && self.scheme == "https" && self.port == 443)) {
      return SourceVerdict::kAllows;
    }
    return SourceVerdict::kNoMatch;
  }
  return port == self.port ? SourceVerdict::kAllows : SourceVerdict::kNoMatch;
}

// The policy's directives, in the order they apply (the first one present
// governs), and the sandbox keyword the request needs.
struct RequestKind {
  std::vector<std::string_view> directives;
  std::string_view sandbox_keyword;
  bool is_script;
};

// One policy (no top-level commas).
bool PolicyAllows(std::string_view policy, const std::optional<Origin>& self,
                  const RequestKind& kind) {
  std::vector<std::optional<std::string_view>> lists(kind.directives.size());
  for (std::string_view directive : absl::StrSplit(policy, ';')) {
    directive = absl::StripAsciiWhitespace(directive);
    if (directive.empty()) continue;
    const size_t space = directive.find_first_of(" \t\n\r\f");
    const std::string name = absl::AsciiStrToLower(directive.substr(0, space));
    const std::string_view value = space == std::string_view::npos
                                       ? std::string_view()
                                       : directive.substr(space + 1);
    // A sandboxed document without allow-same-origin has an opaque origin,
    // and its font requests are not the ones a preload made for the page's
    // origin matches. Without allow-scripts it runs no scripts.
    if (name == "sandbox") {
      bool keyword_seen = false;
      for (std::string_view token : absl::StrSplit(
               value, absl::ByAnyChar(" \t\n\r\f"), absl::SkipEmpty())) {
        if (absl::EqualsIgnoreCase(token, kind.sandbox_keyword)) {
          keyword_seen = true;
        }
      }
      if (!keyword_seen) return false;
    }
    // The first occurrence of a directive wins.
    for (size_t i = 0; i < lists.size(); ++i) {
      if (name == kind.directives[i] && !lists[i].has_value()) {
        lists[i] = value;
      }
    }
  }
  std::optional<std::string_view> list;
  for (const auto& candidate : lists) {
    if (candidate.has_value()) {
      list = candidate;
      break;
    }
  }
  if (!list.has_value()) return true;
  if (!self.has_value()) return false;
  if (kind.is_script) {
    // 'strict-dynamic' makes browsers ignore 'self', hosts and schemes.
    for (std::string_view token : absl::StrSplit(
             *list, absl::ByAnyChar(" \t\n\r\f"), absl::SkipEmpty())) {
      if (absl::EqualsIgnoreCase(token, "'strict-dynamic'")) return false;
    }
  }
  // A source list allows what any of its sources allows. A source this does
  // not read with certainty (kUnsure) allows nothing here, so a list whose
  // only match might be such a source counts as blocking.
  for (std::string_view token :
       absl::StrSplit(*list, absl::ByAnyChar(" \t\n\r\f"), absl::SkipEmpty())) {
    if (MatchSource(token, *self) == SourceVerdict::kAllows) return true;
  }
  return false;
}

bool EveryPolicyAllows(const std::vector<std::string>& csps,
                       std::string_view origin, const RequestKind& kind) {
  if (csps.empty()) return true;
  const std::optional<Origin> self = ParseOrigin(origin);
  for (const std::string& csp : csps) {
    for (std::string_view policy : absl::StrSplit(csp, ',')) {
      if (absl::StripAsciiWhitespace(policy).empty()) continue;
      if (!PolicyAllows(policy, self, kind)) return false;
    }
  }
  return true;
}

}  // namespace

bool FontPreloadAllowedByCsps(const std::vector<std::string>& csps,
                              std::string_view origin) {
  return EveryPolicyAllows(csps, origin,
                           {.directives = {"font-src", "default-src"},
                            .sandbox_keyword = "allow-same-origin",
                            .is_script = false});
}

bool SameOriginScriptAllowedByCsps(const std::vector<std::string>& csps,
                                   std::string_view origin) {
  return EveryPolicyAllows(
      csps, origin,
      {.directives = {"script-src-elem", "script-src", "default-src"},
       .sandbox_keyword = "allow-scripts",
       .is_script = true});
}

}  // namespace pagespeed
