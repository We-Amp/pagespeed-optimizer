// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// PageSpeed 2.0 - URL utility functions

#include "lib/base/url_util.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "ada.h"

namespace pagespeed {

namespace {

using AdaUrl = ada::url_aggregator;

// Parses done on this thread (UrlParsesForTest).
thread_local size_t parses = 0;

// URLs refused for the length of their host on this thread (Resolve reports
// whether a reference was one).
thread_local size_t host_refusals = 0;

// The longest authority (host, with any userinfo and port) a URL is parsed
// with, as written. It keeps the parser's host processing (IDNA, whose cost
// grows faster than the host's length) from running on a page's longest
// strings. A host written longer may still name one a browser fetches (IDNA
// drops soft hyphens), so callers learn when a URL was refused for it
// (ResolveUrl's host_too_long).
constexpr size_t kMaxHostBytes = 1024;

// Whether the `size` lowercase bytes at `scheme` are a scheme the URL
// Standard calls special: the schemes whose host the parser reads as a
// domain (with IDNA).
bool IsSpecialScheme(const char* scheme, size_t size) {
  static constexpr std::string_view kSpecial[] = {"http", "https", "ws",
                                                  "wss",  "ftp",   "file"};
  const std::string_view name(scheme, size);
  for (std::string_view special : kSpecial) {
    if (name == special) return true;
  }
  return false;
}

// Tab, LF and CR: the parser drops them anywhere in a URL.
bool Skipped(char c) { return c == '\t' || c == '\n' || c == '\r'; }

// An upper bound on the length of the host the URL parser reads from
// `input`, found in one pass without parsing it: after the parser's own
// preprocessing (C0 controls and spaces around it ignored, every tab, LF and
// CR skipped), the span after a special scheme's ':' and any slashes or
// backslashes, or after two or more leading ones, up to the next '/', '\\',
// '?' or '#' (userinfo and port included). Zero when `input` gives no such
// span (a path, or a non-special URL, whose host the parser does not read as
// a domain). It counts at most one per byte of `input`.
size_t HostSpanBound(std::string_view input) {
  while (!input.empty() && static_cast<unsigned char>(input.front()) <= 0x20) {
    input.remove_prefix(1);
  }
  while (!input.empty() && static_cast<unsigned char>(input.back()) <= 0x20) {
    input.remove_suffix(1);
  }
  if (input.empty()) return 0;
  size_t i = 0;
  const auto alpha = [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
  };
  if (alpha(input[0])) {
    // A scheme: ALPHA *( ALPHA / DIGIT / "+" / "-" / "." ) ":". Only one of
    // the special schemes (five letters at most) gives a span: any other
    // scheme is not read as a domain, and input that starts with a letter
    // but has no scheme has no leading slashes.
    char scheme[5];
    size_t size = 0;
    for (;; ++i) {
      if (i == input.size()) return 0;
      const char c = input[i];
      if (Skipped(c)) continue;
      if (c == ':') break;
      if (!alpha(c)) return 0;  // also a digit, '+', '-' or '.': not special
      if (size == sizeof(scheme)) return 0;
      scheme[size++] = static_cast<char>(c | 0x20);
    }
    if (!IsSpecialScheme(scheme, size)) return 0;
    ++i;  // the ':'
  }
  const bool has_scheme = i != 0;
  size_t slashes = 0;
  for (; i < input.size(); ++i) {
    const char c = input[i];
    if (c == '/' || c == '\\') {
      ++slashes;
    } else if (!Skipped(c)) {
      break;
    }
  }
  if (!has_scheme && slashes < 2) return 0;
  // The whole authority counts: userinfo too (a file: URL has none, and
  // reads an '@' as part of its host).
  size_t length = 0;
  for (; i < input.size(); ++i) {
    const char c = input[i];
    if (c == '/' || c == '\\' || c == '?' || c == '#') break;
    if (!Skipped(c)) ++length;
  }
  return length;
}

// Whether `input` names a host longer than the bound. The span is never
// longer than `input`, so input no longer than the bound is not scanned.
bool HostSpanExceeds(std::string_view input) {
  return input.size() > kMaxHostBytes && HostSpanBound(input) > kMaxHostBytes;
}

std::optional<AdaUrl> Parse(std::string_view input,
                            const AdaUrl* base = nullptr) {
  // A host written longer than the bound is refused before the parser's
  // host processing.
  if (HostSpanExceeds(input)) {
    ++host_refusals;
    return std::nullopt;
  }
  ++parses;
  ada::result<AdaUrl> url = ada::parse<AdaUrl>(input, base);
  if (!url) return std::nullopt;
  // The same bound on what the parser wrote (IDNA and percent-encoding may
  // lengthen it, and a reference without a host takes the base's), so a URL
  // this returns is one it reads again.
  if (HostSpanExceeds(url->get_href())) {
    ++host_refusals;
    return std::nullopt;
  }
  return std::move(*url);
}

// Parses of a base spelling done on this thread (UrlBaseParsesForTest).
thread_local size_t base_parses = 0;

// Two hosts a hostless base is read under. A result that has the one its
// base had, and the other under the other base, took its host from the base;
// one with the same host under both named it itself. Two different ones are
// needed because a reference can name either ("//b.base.invalid/x").
constexpr std::string_view kHostA = "a.base.invalid";
constexpr std::string_view kHostB = "b.base.invalid";

// `url` from the start of its path: path, query and fragment, with a path
// that starts with "//" written "/.//", as the URL Standard serializes a URL
// without a host whose path starts with an empty segment.
std::string HostlessForm(const AdaUrl& url) {
  const std::string_view href = url.get_href();
  const std::string_view rest =
      href.substr(url.get_components().pathname_start);
  std::string out;
  if (rest.starts_with("//")) out = "/.";
  out.append(rest);
  return out;
}

// `url` without its scheme and ':' ("//host/path").
std::string SchemelessForm(const AdaUrl& url) {
  const std::string_view href = url.get_href();
  return std::string(href.substr(url.get_components().protocol_end));
}

// How `reference` resolves under one spelling of a base whose host may not
// be known: the result, and whether it is on the base's own (unknown) host.
struct Reading {
  std::optional<AdaUrl> url;
  bool on_base_host = false;
};

// One scheme's spelling of a base without a scheme, parsed: with kHostB, and
// for a path base also with kHostA. A result with kHostB under the first
// and kHostA under the second took its host from the base (a reference that
// names either host has it under both).
struct Spelling {
  std::optional<AdaUrl> with_host_b;
  std::optional<AdaUrl> with_host_a;
};

Reading ReadUnder(std::string_view reference, const Spelling& spelling) {
  Reading reading;
  if (!spelling.with_host_b.has_value()) return reading;
  reading.url = Parse(reference, &*spelling.with_host_b);
  if (!spelling.with_host_a.has_value() || !reading.url.has_value() ||
      reading.url->get_host() != kHostB) {
    return reading;
  }
  const std::optional<AdaUrl> other_url =
      Parse(reference, &*spelling.with_host_a);
  reading.on_base_host =
      other_url.has_value() && other_url->get_host() == kHostA;
  return reading;
}

// A reading as ResolveUrl writes it: on the base's own host the hostless
// form, else the URL.
std::string Written(const Reading& reading) {
  return reading.on_base_host ? HostlessForm(*reading.url)
                              : std::string(reading.url->get_href());
}

// `base` parsed (counted as a base parse).
std::optional<AdaUrl> ParseBase(std::string_view base) {
  ++base_parses;
  return Parse(base);
}

// Bytes above 0x7F: the code points a UTF-8 page's URL percent-encodes in
// every part (ada's 32-byte bitmap, one bit per byte value).
constexpr std::array<uint8_t, 32> kNonAsciiEncodeSet = [] {
  std::array<uint8_t, 32> set{};
  for (size_t i = 16; i < 32; ++i) set[i] = 0xFF;
  return set;
}();

}  // namespace

std::string_view UrlDirectory(std::string_view url) {
  // Strip query string and fragment.
  size_t q = url.find('?');
  if (q != std::string_view::npos) url = url.substr(0, q);
  q = url.find('#');
  if (q != std::string_view::npos) url = url.substr(0, q);

  size_t last_slash = url.rfind('/');
  if (last_slash == std::string_view::npos) return {};
  return url.substr(0, last_slash + 1);
}

// A base parsed once, in every spelling ResolveUrl reads it under.
struct UrlResolver::Impl {
  enum class Kind : std::uint8_t { kInvalid, kAbsolute, kSchemeless, kPath };
  Kind kind = Kind::kInvalid;
  std::optional<AdaUrl> absolute;
  // Under the known scheme, or https when it is not known.
  Spelling primary;
  // Under http when the scheme is not known.
  std::optional<Spelling> http;
};

UrlResolver::UrlResolver() = default;

UrlResolver::UrlResolver(std::string_view base, std::string_view base_scheme) {
  auto impl = std::make_shared<Impl>();
  const bool known_scheme = !base_scheme.empty();
  const std::string scheme(known_scheme ? base_scheme : "https");
  if (base.starts_with("//")) {
    impl->kind = Impl::Kind::kSchemeless;
    impl->primary.with_host_b = ParseBase(scheme + ":" + std::string(base));
    if (!known_scheme) {
      impl->http = Spelling{ParseBase("http:" + std::string(base)), {}};
    }
  } else if (!base.starts_with('/')) {
    impl->absolute = ParseBase(base);
    if (impl->absolute.has_value()) impl->kind = Impl::Kind::kAbsolute;
  } else {
    // A path: on a host the caller knows and the parser is not told.
    impl->kind = Impl::Kind::kPath;
    const std::string path = EscapeDecodedPath(base);
    const auto spell = [&path](const std::string& on_scheme) {
      return Spelling{
          ParseBase(on_scheme + "://" + std::string(kHostB) + path),
          ParseBase(on_scheme + "://" + std::string(kHostA) + path)};
    };
    impl->primary = spell(scheme);
    if (!known_scheme) impl->http = spell("http");
  }
  impl_ = std::move(impl);
}

std::optional<std::string> UrlResolver::Resolve(std::string_view reference,
                                                bool* host_too_long) const {
  const size_t refusals = host_refusals;
  std::optional<std::string> url = ResolveReference(reference);
  if (host_too_long != nullptr) *host_too_long = host_refusals != refusals;
  return url;
}

std::optional<std::string> UrlResolver::ResolveReference(
    std::string_view reference) const {
  if (impl_ == nullptr) return std::nullopt;
  const Impl& impl = *impl_;
  switch (impl.kind) {
    case Impl::Kind::kInvalid:
      return std::nullopt;
    case Impl::Kind::kAbsolute: {
      const std::optional<AdaUrl> url = Parse(reference, &*impl.absolute);
      if (!url.has_value()) return std::nullopt;
      return std::string(url->get_href());
    }
    case Impl::Kind::kSchemeless:
    case Impl::Kind::kPath:
      break;
  }
  const Reading primary = ReadUnder(reference, impl.primary);
  if (!primary.url.has_value()) return std::nullopt;
  if (!impl.http.has_value()) return Written(primary);
  // The scheme is not known: read under https (primary) and http. Where the
  // two readings name the same resource (the same path on the base's host,
  // or the same URL on a host the reference names, but for the scheme),
  // that is the result; where they do not ("https:x" is a path under an
  // https base and a host under an http one), the resource depends on the
  // scheme, and there is no result.
  const Reading http = ReadUnder(reference, *impl.http);
  if (!http.url.has_value()) return std::nullopt;
  if (primary.on_base_host != http.on_base_host) return std::nullopt;
  if (primary.on_base_host) {
    std::string written = HostlessForm(*primary.url);
    if (HostlessForm(*http.url) != written) return std::nullopt;
    return written;
  }
  if (primary.url->get_href() == http.url->get_href()) {
    return std::string(primary.url->get_href());
  }
  std::string schemeless = SchemelessForm(*primary.url);
  if (primary.url->get_protocol() == "https:" &&
      http.url->get_protocol() == "http:" &&
      SchemelessForm(*http.url) == schemeless) {
    return schemeless;
  }
  return std::nullopt;
}

std::optional<std::string> ResolveUrl(std::string_view base,
                                      std::string_view reference,
                                      std::string_view base_scheme,
                                      bool* host_too_long) {
  if (host_too_long != nullptr) *host_too_long = false;
  return UrlResolver(base, base_scheme).Resolve(reference, host_too_long);
}

size_t UrlBaseParsesForTest() { return base_parses; }

size_t UrlParsesForTest() { return parses; }

size_t UrlHostSpanBoundForTest(std::string_view input) {
  return HostSpanBound(input);
}

bool UrlHostSpanExceedsBoundForTest(std::string_view input) {
  return HostSpanExceeds(input);
}

// A path base as the parser must read it to mean the path it names: the
// worker's page URL is the percent-decoded request path, where '\' is a
// byte of a segment, not a '/', and a space or control byte is part of the
// path, not something to trim.
std::string EscapeDecodedPath(std::string_view path) {
  static constexpr char kHex[] = "0123456789ABCDEF";
  std::string out;
  out.reserve(path.size());
  // The path only: a query keeps its bytes as written.
  const size_t end = std::min(path.find_first_of("?#"), path.size());
  for (size_t i = 0; i < end; ++i) {
    const char c = path[i];
    const auto byte = static_cast<unsigned char>(c);
    if (c == '\\' || byte <= 0x20) {
      out.push_back('%');
      out.push_back(kHex[byte >> 4]);
      out.push_back(kHex[byte & 0xF]);
    } else {
      out.push_back(c);
    }
  }
  out.append(path.substr(end));
  return out;
}

std::string PageUrlBase(std::string_view page_url) {
  std::string base;
  if (page_url.starts_with("//")) {
    // "/." and then the path: the URL parser drops the "." segment, so the
    // base is that path on the page's host (the HostlessForm spelling).
    base.reserve(page_url.size() + 2);
    base.append("/.");
  }
  base.append(page_url);
  return base;
}

std::string UrlHostname(std::string_view url) {
  const std::optional<AdaUrl> parsed = Parse(url);
  if (!parsed.has_value()) return {};
  return std::string(parsed->get_host());
}

std::string UrlScheme(std::string_view url) {
  const std::optional<AdaUrl> parsed = Parse(url);
  if (!parsed.has_value()) return {};
  std::string_view protocol = parsed->get_protocol();
  protocol.remove_suffix(1);  // ':'
  return std::string(protocol);
}

std::string UrlOrigin(std::string_view url) {
  const std::optional<AdaUrl> parsed = Parse(url);
  if (!parsed.has_value()) return {};
  const ada::scheme::type type = parsed->type;
  if (type != ada::scheme::HTTP && type != ada::scheme::HTTPS) return {};
  return parsed->get_origin();
}

namespace {

// The two bases UrlReferenceIsEmpty and UrlReferenceIsDocumentOnly read a
// reference under: they differ in file name and query, so only a reference
// that keeps the base's path reads as the same document under both.
struct DocumentReading {
  bool same_document = false;  // the base's path, under both bases
  bool same_url = false;       // the base URL itself, under both bases
};

// `reference` read under two documents of `scheme` that differ in file name
// and query, so only a reference that keeps the base's path reads as the
// same document under both.
DocumentReading ReadAgainstDocuments(std::string_view reference,
                                     std::string_view scheme) {
  const std::string document_a =
      std::string(scheme) + "://a.base.invalid/d/a?a";
  const std::string document_b =
      std::string(scheme) + "://a.base.invalid/d/b?b";
  // The four documents, parsed once.
  static const AdaUrl* const kHttpsA =
      new AdaUrl(*Parse("https://a.base.invalid/d/a?a"));
  static const AdaUrl* const kHttpsB =
      new AdaUrl(*Parse("https://a.base.invalid/d/b?b"));
  static const AdaUrl* const kHttpA =
      new AdaUrl(*Parse("http://a.base.invalid/d/a?a"));
  static const AdaUrl* const kHttpB =
      new AdaUrl(*Parse("http://a.base.invalid/d/b?b"));
  const bool https = scheme == "https";
  const std::optional<AdaUrl> url_a =
      Parse(reference, https ? kHttpsA : kHttpA);
  const std::optional<AdaUrl> url_b =
      Parse(reference, https ? kHttpsB : kHttpB);
  DocumentReading reading;
  if (!url_a.has_value() || !url_b.has_value()) return reading;
  const auto names = [](const AdaUrl& url, std::string_view document) {
    const std::string_view href = url.get_href();
    return href.substr(0, href.find_first_of("?#")) ==
           document.substr(0, document.find('?'));
  };
  reading.same_document =
      names(*url_a, document_a) && names(*url_b, document_b);
  reading.same_url =
      url_a->get_href() == document_a && url_b->get_href() == document_b;
  return reading;
}

// Read under https and under http documents: a reference such as "http:"
// names the document on an http page only. Either counts (the scheme of the
// page is not known here).
DocumentReading ReadAgainstDocuments(std::string_view reference) {
  const DocumentReading https = ReadAgainstDocuments(reference, "https");
  const DocumentReading http = ReadAgainstDocuments(reference, "http");
  return {https.same_document || http.same_document,
          https.same_url || http.same_url};
}

}  // namespace

std::optional<std::string> UrlReferenceRawQuery(std::string_view reference) {
  // The URL parser's preprocessing: C0 controls and spaces trimmed, every
  // tab, LF and CR removed. Then the query is what follows the first '?'
  // up to a '#' (neither can be part of a scheme, host or path).
  while (!reference.empty() &&
         static_cast<unsigned char>(reference.front()) <= 0x20) {
    reference.remove_prefix(1);
  }
  while (!reference.empty() &&
         static_cast<unsigned char>(reference.back()) <= 0x20) {
    reference.remove_suffix(1);
  }
  const size_t hash = reference.find('#');
  const size_t question = reference.find('?');
  if (question == std::string_view::npos || question > hash) {
    return std::nullopt;
  }
  const std::string_view query = reference.substr(
      question + 1, hash == std::string_view::npos ? std::string_view::npos
                                                   : hash - question - 1);
  std::string out;
  out.reserve(query.size());
  for (char c : query) {
    if (c != '\t' && c != '\n' && c != '\r') out.push_back(c);
  }
  return out;
}

bool UrlReferenceIsEmpty(std::string_view reference) {
  return ReadAgainstDocuments(reference).same_url;
}

bool UrlReferenceIsDocumentOnly(std::string_view reference) {
  return ReadAgainstDocuments(reference).same_document;
}

bool UrlReferenceNamesNoHost(std::string_view reference) {
  while (!reference.empty() &&
         static_cast<unsigned char>(reference.front()) <= 0x20) {
    reference.remove_prefix(1);
  }
  const auto slash = [](char c) { return c == '/' || c == '\\'; };
  // Two leading slashes or backslashes (tabs, LF and CR between them
  // skipped) start an authority.
  size_t seen = 0;
  for (const char c : reference) {
    if (Skipped(c)) continue;
    if (!slash(c)) break;
    if (++seen == 2) return false;
  }
  // A scheme is letters, digits, '+', '-' and '.' up to a ':', so a ':'
  // before the first '/', '\\', '?' or '#' is the only way to write one.
  for (const char c : reference) {
    if (c == ':') return false;
    if (slash(c) || c == '?' || c == '#') return true;
  }
  return true;
}

std::string PercentEncodeNonAscii(std::string_view text) {
  return ada::unicode::percent_encode(text, kNonAsciiEncodeSet.data());
}

std::string PercentEncodeQuery(std::string_view query) {
  return ada::unicode::percent_encode(
      query, ada::character_sets::SPECIAL_QUERY_PERCENT_ENCODE);
}

}  // namespace pagespeed
