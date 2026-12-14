// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#include "lib/cache/origin_cache_control.h"

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

#include "lib/classify/alternate_metadata.h"

namespace pagespeed {
namespace {

// ASCII case-insensitive equality against a directive name.  Folds only A-Z,
// so directive matching cannot change meaning with the process locale.
bool AsciiEqualsIgnoreCase(std::string_view token, std::string_view name) {
  if (token.size() != name.size()) return false;
  for (size_t i = 0; i < token.size(); ++i) {
    auto ct = static_cast<unsigned char>(token[i]);
    auto cn = static_cast<unsigned char>(name[i]);
    if (ct >= 'A' && ct <= 'Z') ct = static_cast<unsigned char>(ct | 0x20);
    if (cn >= 'A' && cn <= 'Z') cn = static_cast<unsigned char>(cn | 0x20);
    if (ct != cn) return false;
  }
  return true;
}

// HTTP optional whitespace (RFC 9110 section 5.6.3).  The field syntax allows
// it around each list element; it is also tolerated around '=' and inside the
// quotes of a value, which the grammar does not allow.
bool IsOws(char c) { return c == ' ' || c == '\t'; }

std::string_view TrimOws(std::string_view s) {
  while (!s.empty() && IsOws(s.front())) s.remove_prefix(1);
  while (!s.empty() && IsOws(s.back())) s.remove_suffix(1);
  return s;
}

// RFC 9110 section 5.6.2 tchar.
bool IsTchar(char c) {
  if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
      (c >= '0' && c <= '9')) {
    return true;
  }
  switch (c) {
    case '!':
    case '#':
    case '$':
    case '%':
    case '&':
    case '\'':
    case '*':
    case '+':
    case '-':
    case '.':
    case '^':
    case '_':
    case '`':
    case '|':
    case '~':
      return true;
    default:
      return false;
  }
}

// The quote-aware split of a line that parses as a list of
// `token [OWS "=" OWS (token / quoted-string)]` elements.  Returns false, with
// `out` in an unspecified state, when the line does not.
bool SplitWellFormedList(std::string_view line,
                         std::vector<std::string_view>* out) {
  const size_t n = line.size();
  size_t i = 0;
  auto skip_ows = [&] {
    while (i < n && IsOws(line[i])) ++i;
  };
  while (true) {
    skip_ows();
    if (i == n) return true;
    if (line[i] == ',') {  // an empty list element
      ++i;
      continue;
    }
    const size_t start = i;
    while (i < n && IsTchar(line[i])) ++i;
    if (i == start) return false;
    skip_ows();
    if (i < n && line[i] == '=') {
      ++i;
      skip_ows();
      if (i < n && line[i] == '"') {
        ++i;
        bool closed = false;
        while (i < n) {
          if (line[i] == '"') {
            ++i;
            closed = true;
            break;
          }
          if (line[i] == '\\') {
            if (i + 1 >= n) return false;  // an escape at the end of the line
            i += 2;
            continue;
          }
          ++i;
        }
        if (!closed) return false;  // an unterminated quoted-string
      } else {
        const size_t t = i;
        while (i < n && IsTchar(line[i])) ++i;
        if (i == t) return false;  // `=` with no argument
      }
      skip_ows();
    }
    if (i < n && line[i] != ',') return false;  // junk after the element
    out->push_back(TrimOws(line.substr(start, i - start)));
  }
}

// A field name a `no-cache="..."` list may carry and still let the response
// be reused while fresh: one that is never stored and never replayed.
bool IsNeverReplayedFieldName(std::string_view name) {
  return AsciiEqualsIgnoreCase(name, "set-cookie") ||
         AsciiEqualsIgnoreCase(name, "set-cookie2");
}

// A strict, quote-aware reading of one Cache-Control line, used only to
// decide whether its qualified `no-cache` occurrences are safe to treat as
// not blanket.  It never sets or changes any other bit:
// SplitCacheControlDirectives stays the reader of record for everything
// else.
struct StrictNoCacheScan {
  // The line parsed as a list of `token [OWS "=" OWS (token /
  // quoted-string)]` elements, and no quoted-string outside a safe
  // `no-cache` list contains a comma.  A comma inside such a string is where
  // the comma split reads a directive the origin did not send, so the line's
  // `no-cache` occurrences are not trusted.
  bool well_formed = false;
  // `no-cache` elements whose argument is a quoted list of one or more
  // Set-Cookie / Set-Cookie2 tokens, or one such unquoted token.
  size_t safe_no_cache = 0;
};

StrictNoCacheScan ScanNoCacheStrict(std::string_view line) {
  StrictNoCacheScan scan;
  size_t i = 0;
  const size_t n = line.size();
  auto skip_ows = [&] {
    while (i < n && IsOws(line[i])) ++i;
  };
  while (true) {
    skip_ows();
    if (i == n) break;
    if (line[i] == ',') {  // an empty list element
      ++i;
      continue;
    }
    const size_t name_start = i;
    while (i < n && IsTchar(line[i])) ++i;
    if (i == name_start) return scan;
    const std::string_view name = line.substr(name_start, i - name_start);
    const bool is_no_cache = AsciiEqualsIgnoreCase(name, "no-cache");
    skip_ows();
    bool safe = false;
    if (i < n && line[i] == '=') {
      ++i;
      skip_ows();
      if (i < n && line[i] == '"') {
        ++i;
        // The quoted-string; record whether it holds only an OWS-separated
        // comma list of never-replayed field names.
        bool list_ok = true;
        bool has_comma = false;
        size_t tokens = 0;
        bool expect_token = true;
        bool closed = false;
        while (i < n) {
          const char c = line[i];
          if (c == '"') {
            ++i;
            closed = true;
            break;
          }
          if (c == '\\') {
            list_ok = false;
            if (i + 1 >= n) return scan;  // an escape at the end of the line
            if (line[i + 1] == ',') has_comma = true;  // the split still cuts
            i += 2;
            continue;
          }
          if (IsOws(c)) {
            ++i;
            continue;
          }
          if (c == ',') {
            has_comma = true;
            if (expect_token) list_ok = false;
            expect_token = true;
            ++i;
            continue;
          }
          if (IsTchar(c)) {
            const size_t t = i;
            while (i < n && IsTchar(line[i])) ++i;
            if (!expect_token ||
                !IsNeverReplayedFieldName(line.substr(t, i - t))) {
              list_ok = false;
            }
            expect_token = false;
            ++tokens;
            continue;
          }
          list_ok = false;
          ++i;
        }
        if (!closed) return scan;  // an unterminated quoted-string
        if (tokens == 0 || expect_token) list_ok = false;
        safe = is_no_cache && list_ok;
        if (has_comma && !safe) return scan;
      } else {
        const size_t t = i;
        while (i < n && IsTchar(line[i])) ++i;
        if (i == t) return scan;  // `=` with no argument
        safe = is_no_cache && IsNeverReplayedFieldName(line.substr(t, i - t));
      }
      skip_ows();
    }
    if (i < n && line[i] != ',') return scan;  // junk after the element
    if (safe) ++scan.safe_no_cache;
  }
  scan.well_formed = true;
  return scan;
}

}  // namespace

std::vector<std::string_view> SplitCacheControlDirectives(
    std::string_view line) {
  std::vector<std::string_view> elements;
  if (SplitWellFormedList(line, &elements)) return elements;
  // Not a well-formed list: split at every comma.
  elements.clear();
  while (!line.empty()) {
    const size_t comma = line.find(',');
    std::string_view element = line.substr(0, comma);
    line.remove_prefix(comma == std::string_view::npos ? line.size()
                                                       : comma + 1);
    element = TrimOws(element);
    if (!element.empty()) elements.push_back(element);
  }
  return elements;
}

uint32_t ParseCacheControlSeconds(std::string_view val) {
  // Skip surrounding optional whitespace.
  val = TrimOws(val);
  // Strip quotes.
  if (!val.empty() && val.front() == '"') val.remove_prefix(1);
  if (!val.empty() && val.back() == '"') val.remove_suffix(1);
  val = TrimOws(val);
  if (val.empty()) return 0;
  uint64_t result = 0;
  for (char c : val) {
    if (c < '0' || c > '9') return 0;  // Non-numeric.
    result = result * 10 + static_cast<uint64_t>(c - '0');
    if (result > UINT32_MAX) return UINT32_MAX;
  }
  return static_cast<uint32_t>(result);
}

void AccumulateOriginCacheControl(std::string_view header_value,
                                  OriginCacheControl* out) {
  if (out == nullptr) return;

  // The header line was present, whatever it turns out to say.  A present
  // but empty Cache-Control still answers "the origin sent one".
  out->cc_flags |= AlternateMetadata::kCCOriginHeaderPresent;

  // `no-cache` occurrences the split sees on this line, and how many of
  // them carried an argument; checked against the strict scan below.
  size_t no_cache_seen = 0;
  size_t no_cache_qualified_seen = 0;

  // Parse each directive; elements arrive trimmed and non-empty.
  for (const std::string_view token :
       SplitCacheControlDirectives(header_value)) {
    // Split name=value.
    std::string_view name = token;
    std::string_view value;
    size_t eq = token.find('=');
    if (eq != std::string_view::npos) {
      name = token.substr(0, eq);
      value = token.substr(eq + 1);
      name = TrimOws(name);
    }

    // Table-driven Cache-Control directive lookup.
    static constexpr struct {
      std::string_view name;
      uint16_t flag;
    } kCCDirectives[] = {
        {"no-cache", AlternateMetadata::kCCOriginNoCache},
        {"must-revalidate", AlternateMetadata::kCCOriginMustRevalidate},
        {"proxy-revalidate", AlternateMetadata::kCCOriginProxyRevalidate},
        {"no-store", AlternateMetadata::kCCOriginNoStore},
        {"private", AlternateMetadata::kCCOriginPrivate},
        {"public", AlternateMetadata::kCCOriginPublic},
        {"immutable", AlternateMetadata::kCCOriginImmutable},
        {"no-transform", AlternateMetadata::kCCOriginNoTransform},
    };
    // Does this occurrence carry an argument?  `private="Set-Cookie"` is
    // the QUALIFIED form (RFC 9111 §5.2.2.7): only the listed field-names
    // are restricted, the remainder MAY be stored.
    //
    // The test is the PRESENCE of '=', not a non-empty value: §5.2.2.7's
    // ABNF permits an empty field-name list, so `private=""` is a legal
    // qualified form that restricts nothing — and must not be mistaken
    // for the blanket directive.
    //
    // On a malformed line the split is not quoted-string aware, but that
    // cannot corrupt this classification: `private="A, B` arrives as
    // `private="A` (still has '=', still qualified), and a stranded
    // fragment like `B` matches no directive name at all.  Critically,
    // the split can never manufacture a BARE `private`/`no-cache` token
    // out of a quoted field list, which is what the bare bit relies on.
    const bool has_argument = (eq != std::string_view::npos);

    bool matched = false;
    for (const auto& d : kCCDirectives) {
      if (AsciiEqualsIgnoreCase(name, d.name)) {
        out->cc_flags |= d.flag;
        // Record the FORM of this occurrence.  Both directions are
        // tracked because cc_flags is OR-accumulated across every token
        // of every header line: "bare seen" is monotone under OR and is
        // what a destructive consumer must key on, while "qualified
        // seen" only distinguishes a parsed qualified-only response from
        // legacy metadata that predates both bits.  See
        // alternate_metadata.h for the full decision rule.
        if (d.flag == AlternateMetadata::kCCOriginPrivate) {
          out->cc_flags |= has_argument
                               ? AlternateMetadata::kCCOriginPrivateQualified
                               : AlternateMetadata::kCCOriginPrivateBare;
        } else if (d.flag == AlternateMetadata::kCCOriginNoCache) {
          out->cc_flags |= has_argument
                               ? AlternateMetadata::kCCOriginNoCacheQualified
                               : AlternateMetadata::kCCOriginNoCacheBare;
          ++no_cache_seen;
          if (has_argument) ++no_cache_qualified_seen;
        }
        matched = true;
        break;
      }
    }
    if (!matched) {
      if (AsciiEqualsIgnoreCase(name, "max-age")) {
        out->max_age = ParseCacheControlSeconds(value);
      } else if (AsciiEqualsIgnoreCase(name, "s-maxage")) {
        out->s_maxage = ParseCacheControlSeconds(value);
        if ((out->cc_flags & AlternateMetadata::kCCOriginSMaxagePresent) != 0) {
          out->cc_flags |= AlternateMetadata::kCCOriginSMaxageRepeated;
        }
        out->cc_flags |= AlternateMetadata::kCCOriginSMaxagePresent;
      }
    }
  }

  // Qualified `no-cache` (RFC 9111 section 5.2.2.4).  The line is marked
  // Verified only when EVERY `no-cache` the split saw on it is matched
  // by a safe occurrence in the strict scan: a quoted list of, or a single
  // unquoted, Set-Cookie / Set-Cookie2 name, on a line the strict scan reads
  // the same way the split does.  Anything else qualified on the line counts
  // as bare: the response is revalidated as before, and `no-cache` is relayed
  // downstream as the plain directive.  Both bits are monotone under the OR
  // across lines, and Bare wins (NoCacheIsBlanket).
  if (no_cache_seen > 0) {
    const StrictNoCacheScan scan = ScanNoCacheStrict(header_value);
    if (scan.well_formed && scan.safe_no_cache == no_cache_seen) {
      out->cc_flags |= AlternateMetadata::kCCOriginNoCacheVerified;
    } else if (no_cache_qualified_seen > 0) {
      out->cc_flags |= AlternateMetadata::kCCOriginNoCacheBare;
    }
  }
}

}  // namespace pagespeed
