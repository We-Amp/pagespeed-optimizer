// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#include "lib/classify/url_normalizer.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "lib/base/string_util.h"
#include "lib/classify/hostname.h"

namespace pagespeed {
namespace {

// RFC 3986 unreserved characters: A-Za-z0-9 - . _ ~
bool IsUnreserved(char c) {
  return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
         (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_' || c == '~';
}

char UpperHexDigit(int v) {
  return static_cast<char>(v < 10 ? '0' + v : 'A' + v - 10);
}

// Normalize percent-encoding: decode unreserved chars, uppercase remaining hex.
std::string NormalizePercentEncoding(std::string_view input) {
  using net_instaweb::TransformPercentEncoded;
  return TransformPercentEncoded(
      input,
      [](std::string& out, char decoded, int hi, int lo) {
        if (IsUnreserved(decoded)) {
          out.push_back(decoded);
        } else {
          out.push_back('%');
          out.push_back(UpperHexDigit(hi));
          out.push_back(UpperHexDigit(lo));
        }
      },
      [](std::string& out, char c) { out.push_back(c); });
}

struct QueryParam {
  std::string_view key;
  std::string_view value;
  bool has_equals;
};

// Parse query string into key=value pairs.
std::vector<QueryParam> ParseQueryParams(std::string_view query) {
  std::vector<QueryParam> params;
  if (query.empty()) return params;

  size_t pos = 0;
  while (pos < query.size()) {
    size_t amp = query.find('&', pos);
    if (amp == std::string_view::npos) amp = query.size();

    std::string_view param = query.substr(pos, amp - pos);
    pos = amp + 1;

    if (param.empty()) continue;

    size_t eq = param.find('=');
    if (eq == std::string_view::npos) {
      params.push_back({param, {}, false});
    } else {
      params.push_back({param.substr(0, eq), param.substr(eq + 1), true});
    }
  }
  return params;
}

// Strip scheme+authority if present (e.g., "https://host/path" → "/path").
// nginx stores cache entries with path-only keys; the purge API may receive
// full URLs from users.  Stripping here ensures consistent keys everywhere.
// Only match "://" that appears before the first "/" to avoid false matches
// on path-only URLs with "://" in the query string (e.g., "/page?url=https://x").
std::string_view ExtractSchemeAndAuthority(std::string_view url) {
  auto first_slash = url.find('/');
  if (auto scheme_end = url.find("://");
      scheme_end != std::string_view::npos &&
      (first_slash == std::string_view::npos || scheme_end < first_slash)) {
    auto authority_end = url.find('/', scheme_end + 3);
    if (authority_end != std::string_view::npos) {
      return url.substr(authority_end);  // "/path?query#frag"
    }
    return "/";  // "https://host" with no path
  }
  return url;
}

// Strip the fragment and split the remainder into path and query.
// has_query is false when there is no '?' (the query view is then empty).
struct PathAndQuery {
  std::string_view path;
  std::string_view query;
  bool has_query;
};

PathAndQuery ExtractPathAndQuery(std::string_view url) {
  // Strip fragment (should not appear in cache URLs, but defense-in-depth).
  auto hash = url.find('#');
  if (hash != std::string_view::npos) {
    url = url.substr(0, hash);
  }

  auto qmark = url.find('?');
  if (qmark == std::string_view::npos) {
    return {url, {}, false};
  }
  return {url.substr(0, qmark), url.substr(qmark + 1), true};
}

}  // namespace

std::string ExtractLowercaseExtension(std::string_view url) {
  // Strip query and fragment.
  std::string_view path = url;
  auto q = path.find('?');
  if (q != std::string_view::npos) path = path.substr(0, q);
  auto h = path.find('#');
  if (h != std::string_view::npos) path = path.substr(0, h);

  // Find the last path segment (after final '/').
  auto slash = path.rfind('/');
  std::string_view segment =
      (slash != std::string_view::npos) ? path.substr(slash + 1) : path;

  // Find the last dot in the segment.
  auto dot = segment.rfind('.');
  if (dot == std::string_view::npos || dot == segment.size() - 1) {
    return {};
  }

  std::string ext;
  ext.reserve(segment.size() - dot);
  for (size_t i = dot; i < segment.size(); ++i) {
    ext.push_back(net_instaweb::LowerChar(segment[i]));
  }
  return ext;
}

std::vector<std::string> ExpandExtensionGroup(std::string_view group) {
  if (group == "images") {
    return {".jpg",  ".jpeg", ".png", ".gif", ".webp",
            ".avif", ".svg",  ".ico", ".bmp", ".tiff"};
  }
  if (group == "static") {
    return {".css", ".js", ".woff", ".woff2", ".ttf", ".eot"};
  }
  return {};
}

std::string NormalizeCacheUrl(std::string_view url,
                              const UrlNormalizationConfig& config) {
  // Strip scheme+authority (full URL → path-only), then split path and query.
  // ExtractPathAndQuery operates on the scheme-stripped view, not the original
  // url, and also strips any fragment.
  std::string_view effective_url = ExtractSchemeAndAuthority(url);
  PathAndQuery split = ExtractPathAndQuery(effective_url);
  if (!split.has_query) {
    // No query string — still normalize percent-encoding on path.
    return NormalizePercentEncoding(split.path);
  }

  std::string_view path = split.path;
  std::string_view query = split.query;

  // Normalize percent-encoding on path and query separately.
  std::string norm_path = NormalizePercentEncoding(path);
  std::string norm_query = NormalizePercentEncoding(query);

  // Extension check: strip query entirely for static assets.
  if (!config.strip_query_extensions.empty()) {
    std::string ext = ExtractLowercaseExtension(norm_path);
    if (!ext.empty() && (config.strip_query_extensions.count(ext) != 0u)) {
      return norm_path;
    }
  }

  // Parse, filter, sort, dedup query params.
  auto params = ParseQueryParams(norm_query);

  // Remove stripped params.
  if (!config.strip_query_params.empty()) {
    std::erase_if(params, [&config](const auto& p) {
      return config.strip_query_params.count(std::string(p.key));
    });
  }

  // Sort by key, then by value for same key.
  std::sort(params.begin(), params.end(), [](const auto& a, const auto& b) {
    if (a.key != b.key) return a.key < b.key;
    return a.value < b.value;
  });

  // Dedup identical key=value pairs.
  params.erase(std::unique(params.begin(), params.end(),
                           [](const auto& a, const auto& b) {
                             return a.key == b.key && a.value == b.value;
                           }),
               params.end());

  // Reassemble.
  if (params.empty()) {
    return norm_path;
  }

  std::string result = std::move(norm_path);
  result.push_back('?');
  for (size_t i = 0; i < params.size(); ++i) {
    if (i > 0) result.push_back('&');
    result.append(params[i].key);
    if (params[i].has_equals) {
      result.push_back('=');
      result.append(params[i].value);
    }
  }
  return result;
}

namespace {

int HexValue(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

void AppendPercentEncoded(unsigned char byte, std::string* out) {
  out->push_back('%');
  out->push_back(UpperHexDigit(byte >> 4));
  out->push_back(UpperHexDigit(byte & 0xF));
}

// Where the path of `url` starts: after "scheme://authority" or
// "//authority", else 0.
size_t PathStartOf(std::string_view url) {
  size_t authority = std::string_view::npos;
  const size_t first_slash = url.find('/');
  const size_t scheme_end = url.find("://");
  if (scheme_end != std::string_view::npos &&
      (first_slash == std::string_view::npos || scheme_end < first_slash)) {
    authority = scheme_end + 3;
  } else if (url.starts_with("//")) {
    authority = 2;
  }
  if (authority == std::string_view::npos) return 0;
  const size_t path = url.find_first_of("/?#", authority);
  return path == std::string_view::npos ? url.size() : path;
}

struct UrlParts {
  std::string_view prefix;  // scheme and authority
  std::string_view path;
  std::string_view query;  // without its '?'
  bool has_query = false;
};

UrlParts SplitUrl(std::string_view url) {
  UrlParts parts;
  const size_t path_start = PathStartOf(url);
  parts.prefix = url.substr(0, path_start);
  std::string_view rest = url.substr(path_start);
  rest = rest.substr(0, rest.find('#'));
  const size_t q = rest.find('?');
  parts.path = rest.substr(0, q);
  if (q != std::string_view::npos) {
    parts.has_query = true;
    parts.query = rest.substr(q + 1);
  }
  return parts;
}

bool IsQueryEncoded(unsigned char c) {
  return c <= 0x20 || c > 0x7E || c == '"' || c == '#' || c == '<' ||
         c == '>' || c == '\'';
}

std::string Assemble(const UrlParts& parts, std::string_view path,
                     std::string_view query) {
  std::string out(parts.prefix);
  out.append(path);
  if (parts.has_query) {
    out.push_back('?');
    out.append(query);
  }
  return out;
}

std::string EncodedQuery(std::string_view query) {
  std::string out;
  out.reserve(query.size());
  for (char c : query) {
    const auto byte = static_cast<unsigned char>(c);
    if (IsQueryEncoded(byte)) {
      AppendPercentEncoded(byte, &out);
    } else {
      out.push_back(c);
    }
  }
  return out;
}

std::string DecodedPath(std::string_view path) {
  std::string out;
  out.reserve(path.size());
  for (size_t i = 0; i < path.size(); ++i) {
    if (path[i] == '%' && i + 2 < path.size()) {
      const int hi = HexValue(path[i + 1]);
      const int lo = HexValue(path[i + 2]);
      if (hi >= 0 && lo >= 0) {
        out.push_back(static_cast<char>(hi * 16 + lo));
        i += 2;
        continue;
      }
    }
    out.push_back(path[i]);
  }
  return out;
}

}  // namespace

std::string FrontEndKeyUrl(std::string_view url) {
  const UrlParts parts = SplitUrl(url);
  return Assemble(parts, DecodedPath(parts.path), EncodedQuery(parts.query));
}

namespace {

// Whether `path` holds an encoded '/', '?', '#', '%' or NUL.
bool HasAmbiguousEscape(std::string_view path) {
  for (size_t i = path.find('%'); i != std::string_view::npos;
       i = path.find('%', i + 1)) {
    if (i + 2 >= path.size()) continue;
    const int hi = HexValue(path[i + 1]);
    const int lo = HexValue(path[i + 2]);
    if (hi < 0 || lo < 0) continue;
    const int byte = hi * 16 + lo;
    if (byte == '/' || byte == '?' || byte == '#' || byte == '%' || byte == 0) {
      return true;
    }
  }
  return false;
}

// Whether the decoded `path` still holds a '%' before two hex digits: a
// "%%34%31" decodes to "%41", which NormalizeCacheUrl would decode again.
bool HasEscapeAfterDecoding(std::string_view path) {
  for (size_t i = path.find('%'); i != std::string_view::npos;
       i = path.find('%', i + 1)) {
    if (i + 2 < path.size() && HexValue(path[i + 1]) >= 0 &&
        HexValue(path[i + 2]) >= 0) {
      return true;
    }
  }
  return false;
}

// `path` with each run of '/' written as one.
std::string MergedSlashes(std::string_view path) {
  std::string out;
  out.reserve(path.size());
  for (char c : path) {
    if (c == '/' && !out.empty() && out.back() == '/') continue;
    out.push_back(c);
  }
  return out;
}

}  // namespace

bool FrontEndKeyIsExact(std::string_view url) {
  const UrlParts parts = SplitUrl(url);
  return parts.path.find("//") == std::string_view::npos &&
         !HasAmbiguousEscape(parts.path) &&
         !HasEscapeAfterDecoding(DecodedPath(parts.path));
}

std::optional<std::string> FrontEndReadKeyUrl(std::string_view url) {
  const UrlParts parts = SplitUrl(url);
  if (HasAmbiguousEscape(parts.path)) return std::nullopt;
  std::string decoded = DecodedPath(parts.path);
  if (HasEscapeAfterDecoding(decoded)) return std::nullopt;
  return Assemble(parts, decoded, EncodedQuery(parts.query));
}

std::optional<std::string> NginxRequestUri(std::string_view path,
                                           bool merge_slashes) {
  // A transcription of ngx_http_parse_complex_uri (src/http/ngx_http_parse.c,
  // nginx 1.30, without its NGX_WIN32 branches) over the path alone: a '?'
  // or '#' sent as it is ends the path, and is not part of `path`.
  if (!path.starts_with('/')) return std::nullopt;
  enum class State : std::uint8_t {
    kUsual,
    kSlash,
    kDot,
    kDotDot,
    kQuoted,
    kQuotedSecond
  };
  State state = State::kUsual;
  State quoted_state = State::kUsual;
  int decoded = 0;
  std::string u;
  u.reserve(path.size());
  // nginx's "u -= 4" and the scan back to the previous '/': `u` ends in
  // "/..", and loses that and the segment before it. False where nginx
  // rejects the request (a ".." above the root).
  const auto up = [&u]() {
    if (u.size() < 4) return false;
    for (size_t i = u.size() - 4;; --i) {
      if (u[i] == '/') {
        u.resize(i + 1);
        return true;
      }
      if (i == 0) return false;
    }
  };
  size_t next = 0;
  // The byte after the path is never read as part of it: the loop ends
  // first, as nginx's does at r->uri_end.
  const auto read = [&path, &next]() -> unsigned char {
    const unsigned char c =
        next < path.size() ? static_cast<unsigned char>(path[next]) : ' ';
    ++next;
    return c;
  };
  unsigned char ch = read();
  while (next <= path.size()) {
    switch (state) {
      case State::kUsual:
        if (ch == '/') {
          state = State::kSlash;
          u.push_back('/');
        } else if (ch == '%') {
          quoted_state = state;
          state = State::kQuoted;
        } else if (ch == '?' || ch == '#') {
          return std::nullopt;
        } else {
          u.push_back(static_cast<char>(ch));
        }
        ch = read();
        break;
      case State::kSlash:
        if (ch == '/') {
          if (!merge_slashes) u.push_back('/');
        } else if (ch == '.') {
          state = State::kDot;
          u.push_back('.');
        } else if (ch == '%') {
          quoted_state = state;
          state = State::kQuoted;
        } else if (ch == '?' || ch == '#') {
          return std::nullopt;
        } else {
          state = State::kUsual;
          u.push_back(static_cast<char>(ch));
        }
        ch = read();
        break;
      case State::kDot:
        if (ch == '/') {
          state = State::kSlash;
          u.pop_back();
        } else if (ch == '.') {
          state = State::kDotDot;
          u.push_back('.');
        } else if (ch == '%') {
          quoted_state = state;
          state = State::kQuoted;
        } else if (ch == '?' || ch == '#') {
          return std::nullopt;
        } else {
          state = State::kUsual;
          u.push_back(static_cast<char>(ch));
        }
        ch = read();
        break;
      case State::kDotDot:
        if (ch == '/') {
          if (!up()) return std::nullopt;
          state = State::kSlash;
        } else if (ch == '%') {
          quoted_state = state;
          state = State::kQuoted;
        } else if (ch == '?' || ch == '#') {
          return std::nullopt;
        } else {
          state = State::kUsual;
          u.push_back(static_cast<char>(ch));
        }
        ch = read();
        break;
      case State::kQuoted:
        decoded = HexValue(static_cast<char>(ch));
        if (decoded < 0) return std::nullopt;
        state = State::kQuotedSecond;
        ch = read();
        break;
      case State::kQuotedSecond: {
        const int lo = HexValue(static_cast<char>(ch));
        if (lo < 0) return std::nullopt;
        const auto byte = static_cast<unsigned char>(decoded * 16 + lo);
        if (byte == 0) return std::nullopt;
        if (byte == '%' || byte == '#' || byte == '?') {
          // Kept as a byte, never read as one sent so.
          state = State::kUsual;
          u.push_back(static_cast<char>(byte));
          ch = read();
          break;
        }
        // Any other decoded byte is read again in the state before the '%'.
        state = quoted_state;
        ch = byte;
        break;
      }
    }
  }
  if (state == State::kQuoted || state == State::kQuotedSecond) {
    return std::nullopt;
  }
  if (state == State::kDot) {
    u.pop_back();
  } else if (state == State::kDotDot) {
    if (!up()) return std::nullopt;
  }
  return u;
}

std::vector<std::string> FrontEndKeyUrlForms(std::string_view url) {
  std::vector<std::string> forms;
  auto add = [&forms](std::string form) {
    if (std::find(forms.begin(), forms.end(), form) == forms.end()) {
      forms.push_back(std::move(form));
    }
  };
  const UrlParts parts = SplitUrl(url);
  const std::string decoded = DecodedPath(parts.path);
  const std::string query = EncodedQuery(parts.query);
  add(Assemble(parts, decoded, query));
  add(std::string(url.substr(0, url.find('#'))));
  // nginx's merge_slashes: "//" in the decoded path is one '/'. The path
  // starts where `url`'s does, so a decoded path that starts with "//"
  // ("/%2Fx/y.js") is all path, and a decoded '?' does not end it.
  add(Assemble(parts, MergedSlashes(decoded), query));
  // nginx's r->uri, which also removes the "." and ".." segments a decoded
  // '/' or '.' makes ("/a%2F..%2Fb.js" is "/b.js"). A URL without a path is
  // requested as "/".
  const std::string_view sent =
      parts.path.empty() && !parts.prefix.empty() ? "/" : parts.path;
  for (const bool merge_slashes : {true, false}) {
    std::optional<std::string> uri = NginxRequestUri(sent, merge_slashes);
    if (uri.has_value()) add(Assemble(parts, *uri, query));
  }
  return forms;
}

namespace {

bool IsUnreservedOrSlash(char c) { return IsUnreserved(c) || c == '/'; }

void AppendKeyParamEscaped(std::string_view bytes, std::string* out) {
  for (char c : bytes) {
    if (IsUnreservedOrSlash(c)) {
      out->push_back(c);
    } else {
      AppendPercentEncoded(static_cast<unsigned char>(c), out);
    }
  }
}

// The value of `key_url`'s kRewrittenKeyParam parameter, and the key without
// that parameter.  A parameter is the text between '&' separators of the
// query (the part after the first '?'), named by what precedes its '='.
struct SplitRewrittenKey {
  std::string client;
  std::optional<std::string_view> target;
};

SplitRewrittenKey SplitRewrittenKeyParam(std::string_view key_url) {
  SplitRewrittenKey out;
  const size_t q = key_url.find('?');
  if (q == std::string_view::npos ||
      key_url.find(kRewrittenKeyParam, q) == std::string_view::npos) {
    out.client = std::string(key_url);
    return out;
  }
  out.client = std::string(key_url.substr(0, q));
  std::string_view query = key_url.substr(q + 1);
  bool first = true;
  while (true) {
    const size_t amp = query.find('&');
    const std::string_view param = query.substr(0, amp);
    const std::string_view name = param.substr(0, param.find('='));
    if (name == kRewrittenKeyParam && param.size() > name.size()) {
      out.target = param.substr(name.size() + 1);
    } else if (name == kRewrittenKeyParam) {
      out.target = std::string_view();
    } else {
      out.client.push_back(first ? '?' : '&');
      out.client.append(param);
      first = false;
    }
    if (amp == std::string_view::npos) break;
    query = query.substr(amp + 1);
  }
  return out;
}

}  // namespace

std::string RewrittenRequestKeyUrl(std::string_view client_key,
                                   std::string_view rewritten_path,
                                   std::string_view rewritten_args) {
  std::string key(client_key);
  key.push_back(client_key.find('?') == std::string_view::npos ? '?' : '&');
  key.append(kRewrittenKeyParam);
  key.push_back('=');
  AppendKeyParamEscaped(rewritten_path, &key);
  if (!rewritten_args.empty()) {
    AppendKeyParamEscaped("?", &key);
    AppendKeyParamEscaped(rewritten_args, &key);
  }
  return key;
}

std::string StripRewrittenKeyParam(std::string_view key_url) {
  return SplitRewrittenKeyParam(key_url).client;
}

std::optional<std::string> RewrittenKeyTarget(std::string_view key_url) {
  const SplitRewrittenKey split = SplitRewrittenKeyParam(key_url);
  if (!split.target.has_value()) return std::nullopt;
  std::string decoded;
  const std::string_view v = *split.target;
  for (size_t i = 0; i < v.size(); ++i) {
    if (v[i] == '%' && i + 2 < v.size() && HexValue(v[i + 1]) >= 0 &&
        HexValue(v[i + 2]) >= 0) {
      decoded.push_back(
          static_cast<char>((HexValue(v[i + 1]) << 4) | HexValue(v[i + 2])));
      i += 2;
    } else {
      decoded.push_back(v[i]);
    }
  }
  return decoded;
}

std::string RequestTargetOfKeyUrl(std::string_view key_url_in) {
  // The rewritten-target parameter is part of the cache key only; a request
  // names the URL the client asked for.
  const std::string client_url = StripRewrittenKeyParam(key_url_in);
  const std::string_view key_url = client_url;
  // Only a "scheme://authority" prefix is kept as it is; a key without one
  // is all path and query, even when it starts with "//" (a decoded
  // "/%2Fa/x.css" is the key "//a/x.css", a path on the page's host).
  std::string out;
  std::string_view rest = key_url;
  const size_t first_slash = key_url.find('/');
  const size_t scheme_end = key_url.find("://");
  if (scheme_end != std::string_view::npos &&
      (first_slash == std::string_view::npos || scheme_end < first_slash)) {
    const size_t path = key_url.find('/', scheme_end + 3);
    const size_t prefix_end =
        path == std::string_view::npos ? key_url.size() : path;
    out.append(key_url.substr(0, prefix_end));
    rest = key_url.substr(prefix_end);
  }
  out.reserve(out.size() + rest.size());
  // The first '?' starts the query, as it does in the cache key.
  const size_t q = rest.find('?');
  const std::string_view path = rest.substr(0, q);
  for (size_t i = 0; i < path.size(); ++i) {
    const char c = path[i];
    const auto byte = static_cast<unsigned char>(c);
    // A '%' before two hex digits was a decoded "%25": encoded again, so
    // the request names the same path. Any other '%' is sent as it is, as a
    // browser sends it.
    const bool percent_escape = c == '%' && i + 2 < path.size() &&
                                HexValue(path[i + 1]) >= 0 &&
                                HexValue(path[i + 2]) >= 0;
    if (byte <= 0x20 || byte >= 0x7F || c == '"' || c == '#' || c == '<' ||
        c == '>' || c == '`' || c == '{' || c == '}' || percent_escape) {
      AppendPercentEncoded(byte, &out);
    } else {
      out.push_back(c);
    }
  }
  if (q != std::string_view::npos) {
    out.push_back('?');
    out.append(EncodedQuery(rest.substr(q + 1)));
  }
  return out;
}

std::string NormalizeCacheHostname(std::string_view hostname,
                                   const UrlNormalizationConfig& config) {
  std::string normalized = NormalizeHostname(hostname);
  if (!config.host_aliases.empty()) {
    auto it = config.host_aliases.find(normalized);
    if (it != config.host_aliases.end()) {
      return it->second;
    }
  }
  return normalized;
}

}  // namespace pagespeed
