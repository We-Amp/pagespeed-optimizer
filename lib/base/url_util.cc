// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// PageSpeed 2.0 - URL utility functions

#include "lib/base/url_util.h"

#include <algorithm>
#include <array>
#include <cstdint>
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

std::optional<AdaUrl> Parse(std::string_view input,
                            const AdaUrl* base = nullptr) {
  ++parses;
  ada::result<AdaUrl> url = ada::parse<AdaUrl>(input, base);
  if (!url) return std::nullopt;
  return std::move(*url);
}

// Parses of a base spelling done on this thread (UrlBaseParsesForTest).
thread_local size_t base_parses = 0;

// Base spellings parsed on this thread, so a page's references, which
// resolve against the same few bases (each read under up to four
// spellings), parse each spelling once rather than once per reference. A
// page has at most 18 possible bases (html_scanner.h). The cache is bounded
// in entries and in bytes, and a spelling longer than kMaxCachedBaseBytes
// (a page may write a <base href> of any length) is parsed without being
// kept. It is emptied only between ResolveUrl calls (TrimBaseCache), so a
// pointer from ParseBase stays valid for the rest of the call that got it,
// until the next ParseBase call for an uncached spelling.
constexpr size_t kMaxCachedBases = 256;
constexpr size_t kMaxCachedBaseBytes = 8 * 1024;
constexpr size_t kMaxBaseCacheBytes = 1024 * 1024;

struct BaseCache {
  std::unordered_map<std::string, std::optional<AdaUrl>> entries;
  size_t bytes = 0;  // the spellings' sizes, each counted twice (key, href)
  std::optional<AdaUrl> uncached;
};

BaseCache& Cache() {
  thread_local BaseCache cache;
  return cache;
}

void TrimBaseCache() {
  BaseCache& cache = Cache();
  if (cache.entries.size() >= kMaxCachedBases ||
      cache.bytes > kMaxBaseCacheBytes) {
    cache.entries.clear();
    cache.bytes = 0;
  }
}

// `base` parsed (cached when it is short enough); null when it is no URL.
const AdaUrl* ParseBase(const std::string& base) {
  BaseCache& cache = Cache();
  auto it = cache.entries.find(base);
  if (it != cache.entries.end()) {
    return it->second.has_value() ? &*it->second : nullptr;
  }
  ++base_parses;
  if (base.size() > kMaxCachedBaseBytes) {
    cache.uncached = Parse(base);
    return cache.uncached.has_value() ? &*cache.uncached : nullptr;
  }
  cache.bytes += 2 * base.size();
  it = cache.entries.emplace(base, Parse(base)).first;
  return it->second.has_value() ? &*it->second : nullptr;
}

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

// `reference` under `scheme` + "://" + host + `path`, read with kHostB and
// with kHostA when `hostless`: a result with kHostB under the first and
// kHostA under the second took its host from the base (a reference that
// names either host has it under both).
Reading ReadUnder(std::string_view reference, const std::string& scheme,
                  std::string_view path_or_authority, bool hostless) {
  Reading reading;
  const AdaUrl* base =
      ParseBase(hostless ? scheme + "://" + std::string(kHostB) +
                               std::string(path_or_authority)
                         : scheme + ":" + std::string(path_or_authority));
  if (base == nullptr) return reading;
  reading.url = Parse(reference, base);
  if (!hostless || !reading.url.has_value() ||
      reading.url->get_host() != kHostB) {
    return reading;
  }
  const AdaUrl* other = ParseBase(scheme + "://" + std::string(kHostA) +
                                  std::string(path_or_authority));
  if (other == nullptr) return reading;
  const std::optional<AdaUrl> other_url = Parse(reference, other);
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

// `reference` under a base without a scheme (`hostless`: a path; else
// "//authority/path"), read under `scheme` when it is known. When it is not,
// the reference is read under both http and https: where the two readings
// name the same resource (the same path on the base's host, or the same URL
// on a host the reference names, but for the scheme), that is the result;
// where they do not ("https:x" is a path under an https base and a host
// under an http one), the resource depends on the scheme, and there is no
// result.
std::optional<std::string> ResolveUnderUnknownParts(
    std::string_view reference, std::string_view path_or_authority,
    std::string_view scheme, bool hostless) {
  if (!scheme.empty()) {
    const Reading reading =
        ReadUnder(reference, std::string(scheme), path_or_authority, hostless);
    if (!reading.url.has_value()) return std::nullopt;
    return Written(reading);
  }
  const Reading https =
      ReadUnder(reference, "https", path_or_authority, hostless);
  const Reading http =
      ReadUnder(reference, "http", path_or_authority, hostless);
  if (!https.url.has_value() || !http.url.has_value()) return std::nullopt;
  if (https.on_base_host != http.on_base_host) return std::nullopt;
  if (https.on_base_host) {
    std::string written = HostlessForm(*https.url);
    if (HostlessForm(*http.url) != written) return std::nullopt;
    return written;
  }
  if (https.url->get_href() == http.url->get_href()) {
    return std::string(https.url->get_href());
  }
  std::string schemeless = SchemelessForm(*https.url);
  if (https.url->get_protocol() == "https:" &&
      http.url->get_protocol() == "http:" &&
      SchemelessForm(*http.url) == schemeless) {
    return schemeless;
  }
  return std::nullopt;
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

std::optional<std::string> ResolveUrl(std::string_view base,
                                      std::string_view reference,
                                      std::string_view base_scheme) {
  TrimBaseCache();
  if (base.starts_with("//")) {
    return ResolveUnderUnknownParts(reference, base, base_scheme,
                                    /*hostless=*/false);
  }
  if (!base.starts_with('/')) {
    const AdaUrl* parsed = ParseBase(std::string(base));
    if (parsed == nullptr) return std::nullopt;
    const std::optional<AdaUrl> url = Parse(reference, parsed);
    if (!url.has_value()) return std::nullopt;
    return std::string(url->get_href());
  }
  // A path: on a host the caller knows and the parser is not told.
  return ResolveUnderUnknownParts(reference, EscapeDecodedPath(base),
                                  base_scheme,
                                  /*hostless=*/true);
}

size_t UrlBaseParsesForTest() { return base_parses; }

size_t UrlParsesForTest() { return parses; }

size_t UrlBaseCacheBytesForTest() { return Cache().bytes; }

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
  const AdaUrl* base_a = ParseBase(document_a);
  const std::optional<AdaUrl> url_a = Parse(reference, base_a);
  const AdaUrl* base_b = ParseBase(document_b);
  const std::optional<AdaUrl> url_b = Parse(reference, base_b);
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
  TrimBaseCache();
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

std::string PercentEncodeNonAscii(std::string_view text) {
  return ada::unicode::percent_encode(text, kNonAsciiEncodeSet.data());
}

std::string PercentEncodeQuery(std::string_view query) {
  return ada::unicode::percent_encode(
      query, ada::character_sets::SPECIAL_QUERY_PERCENT_ENCODE);
}

}  // namespace pagespeed
