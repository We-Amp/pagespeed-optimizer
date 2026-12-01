// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.
//
// Fuzz harness for the URL parsing and resolution in lib/base/url_util.h,
// which runs on untrusted references from pages and stylesheets. Build
// optimized with a sanitizer so release behaviour is what gets exercised and
// AddressSanitizer is the memory-safety oracle:
//
//     bazel build -c opt --config=asan //lib/base:url_util_fuzz
//
// One source, three build modes (mirrors lib/cache/html_cache_policy_fuzz.cc):
//   * default               -> deterministic main() that replays the embedded
//                              seeds and then every file named on the command
//                              line. `--dump_corpus=DIR` instead writes the
//                              seeds as seed-NN files into DIR and exits.
//   * -DURL_UTIL_LIBFUZZER  -> exposes LLVMFuzzerTestOneInput for
//                              coverage-guided discovery when linked with
//                              -fsanitize=fuzzer.
//   * -DURL_UTIL_FUZZ_NO_MAIN -> neither entry point: how the seed-replay
//                              test links the same oracles.
//
// INPUT FORMAT. "<base>\n<reference>": the base and the reference ResolveUrl
// reads. Without a '\n' the whole blob is the reference, read under each of a
// fixed set of bases (a path, a protocol-relative URL, an absolute one).
//
// ORACLES. Crash-free, and these invariants, each of which aborts:
//   (1) A resolved URL resolves to itself against the same base.
//   (2) A path base resolves as the same path on a host the parser is told
//       (https://example.com + the path as ResolveUrl reads it,
//       EscapeDecodedPath): the two-base reading that keeps a
//       result on the base's own host hostless agrees with the plain one.
//   (3) The placeholder host a path base is read under never leaks into a
//       result unless the reference names that host itself.
//   (4) A result under a path base is a path from '/', a protocol-relative
//       URL (only when the scheme is not known) or an absolute URL.
//   (5) UrlReferenceIsEmpty implies UrlReferenceIsDocumentOnly.
//   (6) A UrlOrigin ends with the UrlHostname of the same URL.
//   (7) PercentEncodeNonAscii and PercentEncodeQuery leave no byte they
//       encode, and decode back to their input.

#include "lib/base/url_util_fuzz.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "lib/base/url_util.h"

namespace pagespeed::fuzz {

namespace {

[[noreturn]] void Fail(const char* what, std::string_view base,
                       std::string_view reference, std::string_view detail) {
  std::fprintf(stderr,
               "url_util fuzz: %s\n  base: [%.*s]\n  ref:  [%.*s]\n  %.*s\n",
               what, static_cast<int>(base.size()), base.data(),
               static_cast<int>(reference.size()), reference.data(),
               static_cast<int>(detail.size()), detail.data());
  std::abort();
}

// The placeholder hosts ResolveUrl reads a path base under (url_util.cc).
constexpr std::string_view kPlaceholderHost = "b.base.invalid";

// `resolved` (ResolveUrl under the path base) as a URL on https://example.com.
std::string OnExampleHost(const std::string& resolved) {
  if (resolved.starts_with("/./")) {
    return "https://example.com" + resolved.substr(2);
  }
  if (resolved.starts_with("//")) return "https:" + resolved;
  if (resolved.starts_with('/')) return "https://example.com" + resolved;
  return resolved;
}

std::string PercentDecode(std::string_view in) {
  std::string out;
  for (size_t i = 0; i < in.size(); ++i) {
    if (in[i] == '%' && i + 2 < in.size()) {
      auto hex = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        return -1;
      };
      const int hi = hex(in[i + 1]);
      const int lo = hex(in[i + 2]);
      if (hi >= 0 && lo >= 0) {
        out.push_back(static_cast<char>(hi * 16 + lo));
        i += 2;
        continue;
      }
    }
    out.push_back(in[i]);
  }
  return out;
}

void CheckResolution(std::string_view base, std::string_view reference,
                     std::string_view scheme) {
  const std::optional<std::string> resolved =
      ResolveUrl(base, reference, scheme);
  if (!resolved.has_value()) return;
  // (1)
  const std::optional<std::string> again = ResolveUrl(base, *resolved, scheme);
  if (again != resolved) {
    Fail("resolving a resolved URL changed it", base, reference,
         *resolved + " -> " + again.value_or("<none>"));
  }
  const bool path_base = base.starts_with('/') && !base.starts_with("//");
  if (!path_base) return;
  // (4)
  const bool absolute = !UrlScheme(*resolved).empty();
  const bool protocol_relative = resolved->starts_with("//");
  if (!absolute &&
      !(resolved->starts_with('/') && (!protocol_relative || scheme.empty()))) {
    Fail("unexpected result form", base, reference, *resolved);
  }
  // (3)
  if (UrlHostname(*resolved) == kPlaceholderHost) {
    // Under the same scheme: "https:b.base.invalid" names that host under an
    // http base and is a path under an https one.
    const std::optional<std::string> named =
        ResolveUrl(std::string(scheme.empty() ? "https" : scheme) +
                       "://other.example" + EscapeDecodedPath(base),
                   reference);
    if (!named.has_value() || UrlHostname(*named) != kPlaceholderHost) {
      Fail("placeholder host leaked", base, reference, *resolved);
    }
  }
  // (2): under the https reading, which ResolveUrl takes when the scheme is
  // not known and the readings disagree.
  if (scheme.empty() || scheme == "https") {
    const std::optional<std::string> direct =
        ResolveUrl("https://example.com" + EscapeDecodedPath(base), reference);
    if (!direct.has_value() || OnExampleHost(*resolved) != *direct) {
      Fail("path base and absolute base disagree", base, reference,
           *resolved + " vs " + direct.value_or("<none>"));
    }
  }
}

void CheckOne(std::string_view base, std::string_view reference) {
  CheckResolution(base, reference, {});
  CheckResolution(base, reference, "https");
  CheckResolution(base, reference, "http");
}

}  // namespace

void UrlUtilFuzzOne(std::string_view blob) {
  const size_t newline = blob.find('\n');
  const std::string_view reference =
      newline == std::string_view::npos ? blob : blob.substr(newline + 1);
  if (newline != std::string_view::npos) {
    CheckOne(blob.substr(0, newline), reference);
  } else {
    for (std::string_view base :
         {"/", "/a/b/c.html?q#f", "/.//x/", "//cdn.example.com/a/",
          "https://example.com/a/b.css", "data:text/css,x"}) {
      CheckOne(base, reference);
    }
  }
  // (5)
  if (UrlReferenceIsEmpty(reference) &&
      !UrlReferenceIsDocumentOnly(reference)) {
    Fail("empty but not document-only", {}, reference, {});
  }
  // (6)
  const std::string host = UrlHostname(reference);
  const std::string origin = UrlOrigin(reference);
  if (!origin.empty() && (host.empty() || !origin.ends_with("//" + host))) {
    Fail("origin and host disagree", {}, reference, origin + " / " + host);
  }
  // (7)
  const std::string non_ascii = PercentEncodeNonAscii(reference);
  for (char c : non_ascii) {
    if (static_cast<unsigned char>(c) > 0x7F) {
      Fail("non-ASCII byte left", {}, reference, non_ascii);
    }
  }
  const std::string query = PercentEncodeQuery(reference);
  for (char c : query) {
    const auto byte = static_cast<unsigned char>(c);
    if (byte <= 0x20 || byte > 0x7E || c == '"' || c == '#' || c == '<' ||
        c == '>' || c == '\'') {
      Fail("query byte left unencoded", {}, reference, query);
    }
  }
  if (reference.find('%') == std::string_view::npos &&
      (PercentDecode(non_ascii) != reference ||
       PercentDecode(query) != reference)) {
    Fail("encoding does not decode back", {}, reference, query);
  }
}

const std::vector<std::string>& UrlUtilFuzzSeeds() {
  static const std::vector<std::string>* const kSeeds =
      new std::vector<std::string>{
          "a.css",
          "../../../x.js",
          "/a/b/\n..//x/y.js",
          "/a/\n/.//x/y.js",
          "/a/\n\\\\other.example\\a.js",
          "/a/\nhttp:\\\\other.example\\a.js",
          "/a/\n \t\n/x/./y/%2e%2E/z.js \x01",
          "/a/p.html?q#f\n?v=2",
          "/a/p.html?q#f\n#g",
          "/a/\na b.css?q=a b'\"<>",
          "/a/\nhttps:foo",
          "/\n//" + std::string(400, '\0') + "@h.example/x",
          "file:///\n//" + std::string(1100, 'a') + "@a/",
          "/a/p.html\nhttps:x",
          "/a\\b c/p.html\ns.css",
          "/a/\nhttp:foo",
          "/a/\n//a.base.invalid/x",
          "/a/\n//b.base.invalid/x",
          "/a/\n//B.BASE.INVALID:443/x",
          "/a/\nhttp://exa mple.com/",
          "/a/\nhttps://[::1",
          "/a/\nHTTPS://CDN.Example.COM:443/X.css",
          std::string("/a/\nhttps://b\xC3\xBC") + "cher.de/x",
          "/a/\nm\xC3\xBC.js",
          "/a/\ndata:text/css,/a/../b",
          "/a/\nx-custom:\\a",
          "//cdn.example.com/a/\n../x",
          "//cdn.example.com/a/\nhttps:x",
          "https://example.com/a/\n//cdn.example.com",
          "https://example.com/a/\na.js?cb=http://x",
          "data:text/css,x\na.css",
          "a/\n../b",
          "",
          " ",
          "?",
          "#",
      };
  return *kSeeds;
}

int DumpUrlUtilFuzzCorpus(const std::string& dir) {
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  if (ec) {
    std::fprintf(stderr, "dump_corpus: cannot create %s: %s\n", dir.c_str(),
                 ec.message().c_str());
    return 1;
  }
  size_t written = 0;
  for (const std::string& seed : UrlUtilFuzzSeeds()) {
    char path[4096];
    std::snprintf(path, sizeof(path), "%s/seed-%02zu", dir.c_str(), written);
    FILE* f = std::fopen(path, "wb");
    if (f == nullptr) {
      std::fprintf(stderr, "dump_corpus: cannot write %s\n", path);
      return 1;
    }
    const bool ok = std::fwrite(seed.data(), 1, seed.size(), f) == seed.size();
    if (std::fclose(f) != 0 || !ok) {
      std::fprintf(stderr, "dump_corpus: write failed on %s\n", path);
      return 1;
    }
    ++written;
  }
  std::fprintf(stderr, "dump_corpus: %zu seeds written to %s\n", written,
               dir.c_str());
  return 0;
}

}  // namespace pagespeed::fuzz

#if defined(URL_UTIL_LIBFUZZER)
// Coverage-guided entry point. Link with -fsanitize=fuzzer,address.
extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  pagespeed::fuzz::UrlUtilFuzzOne(
      std::string_view(reinterpret_cast<const char*>(data), size));
  return 0;
}
#elif !defined(URL_UTIL_FUZZ_NO_MAIN)
int main(int argc, char** argv) {
  if (argc > 1) {
    const std::string_view arg1(argv[1]);
    constexpr std::string_view kDumpPrefix = "--dump_corpus=";
    if (arg1.starts_with(kDumpPrefix)) {
      return pagespeed::fuzz::DumpUrlUtilFuzzCorpus(
          std::string(arg1.substr(kDumpPrefix.size())));
    }
  }
  size_t n = 0;
  for (const std::string& seed : pagespeed::fuzz::UrlUtilFuzzSeeds()) {
    pagespeed::fuzz::UrlUtilFuzzOne(seed);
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
    pagespeed::fuzz::UrlUtilFuzzOne(buf);
    ++n;
  }
  std::fprintf(stderr, "url_util fuzz harness: %zu inputs processed clean\n",
               n);
  return 0;
}
#endif
