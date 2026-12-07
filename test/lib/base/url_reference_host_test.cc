// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

// UrlReferenceNamesNoHost against the parser: every reference it accepts
// resolves on its base's host. The scanner relies on it to skip resolving
// such a reference for a preconnect hint (src/worker/html_scanner.cc,
// FetchOrigin), so this checks the property the way the scanner uses it:
// under every page URL, the origin FetchOrigin would compute for the
// reference is empty or the page's own, both of which the scanner does not
// hint. That includes a page URL that starts with "//": a decoded request
// path stays on the page's host (PageUrlBase). The references are every
// input of the shared URL corpus (test/data/url/url-corpus-v2.tsv) and
// inputs built on the predicate's edges; the page URLs are fixed ones of
// every kind plus every corpus base.

#include <cstddef>
#include <cstdio>
#include <fstream>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "gtest/gtest.h"
#include "lib/base/url_util.h"

namespace pagespeed {
namespace {

// The scanner's reading of a page (html_scanner.cc: BaseOrRoot,
// ElementCollectorFilter::set_page_url, FetchOrigin), through the same
// url_util calls. These are copies, since the scanner keeps them internal:
// a change to those functions has to be made here too.
struct Page {
  std::string url;
  std::string scheme;
  std::string host;
  UrlResolver resolver;
  std::string origin;
};

// The base is BaseOrRoot in src/worker/html_scanner.cc, written out again
// here: it mirrors that function and must change with it.
Page PageOf(std::string_view url, std::string_view scheme,
            std::string_view host) {
  Page page;
  page.url = std::string(url);
  page.scheme = std::string(scheme);
  page.host = std::string(host);
  const std::string base = url.starts_with('/') || !UrlScheme(url).empty()
                               ? PageUrlBase(url)
                               : std::string("/");
  page.resolver = UrlResolver(base, scheme);
  page.origin = UrlOrigin(url);
  if (page.origin.empty() && !scheme.empty() && !host.empty()) {
    page.origin =
        UrlOrigin(std::string(scheme) + "://" + std::string(host) + "/");
  }
  return page;
}

std::string FetchOrigin(const UrlResolver& page, std::string_view src) {
  const std::optional<std::string> resolved = page.Resolve(src);
  if (!resolved.has_value()) return {};
  if (resolved->starts_with("//")) {
    const std::string origin = UrlOrigin("https:" + *resolved);
    return origin.empty() ? origin : origin.substr(sizeof("https:") - 1);
  }
  return UrlOrigin(*resolved);
}

std::string Printable(std::string_view value) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string out;
  for (const char c : value.substr(0, 80)) {
    const auto u = static_cast<unsigned char>(c);
    if (u >= 0x20 && u <= 0x7e && c != '\\') {
      out.push_back(c);
    } else {
      out += "\\x";
      out.push_back(kHex[u >> 4]);
      out.push_back(kHex[u & 0x0F]);
    }
  }
  return out;
}

std::string ReadFile(std::string_view path) {
  std::ifstream in{std::string(path), std::ios::binary};
  std::ostringstream out;
  out << in.rdbuf();
  return out.str();
}

std::vector<std::string_view> Split(std::string_view text, char separator) {
  std::vector<std::string_view> out;
  size_t start = 0;
  while (true) {
    const size_t pos = text.find(separator, start);
    if (pos == std::string_view::npos) {
      out.push_back(text.substr(start));
      return out;
    }
    out.push_back(text.substr(start, pos - start));
    start = pos + 1;
  }
}

int HexValue(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

std::optional<std::string> Unescape(std::string_view field) {
  std::string out;
  for (size_t i = 0; i < field.size(); ++i) {
    if (field[i] != '\\') {
      out.push_back(field[i]);
      continue;
    }
    if (++i == field.size()) return std::nullopt;
    switch (field[i]) {
      case '\\':
        out.push_back('\\');
        break;
      case 't':
        out.push_back('\t');
        break;
      case 'n':
        out.push_back('\n');
        break;
      case 'r':
        out.push_back('\r');
        break;
      case 'x': {
        if (i + 2 >= field.size()) return std::nullopt;
        const int high = HexValue(field[i + 1]);
        const int low = HexValue(field[i + 2]);
        if (high < 0 || low < 0) return std::nullopt;
        out.push_back(static_cast<char>(high * 16 + low));
        i += 2;
        break;
      }
      default:
        return std::nullopt;
    }
  }
  return out;
}

TEST(UrlReferenceHostTest, AcceptedReferencesAreOnThePagesHost) {
  const std::string corpus = ReadFile("test/data/url/url-corpus-v2.tsv");
  ASSERT_FALSE(corpus.empty());
  std::vector<std::string> references;
  std::set<std::string> bases;  // 69 distinct ones
  for (const std::string_view line : Split(corpus, '\n')) {
    if (line.empty() || line[0] == '#' || line.starts_with("id\t")) continue;
    const std::vector<std::string_view> fields = Split(line, '\t');
    ASSERT_EQ(fields.size(), 7u) << line;
    const std::optional<std::string> base = Unescape(fields[1]);
    const std::optional<std::string> input = Unescape(fields[2]);
    ASSERT_TRUE(base.has_value() && input.has_value()) << line;
    references.push_back(*input);
    if (!base->empty()) bases.insert(*base);
  }
  ASSERT_GT(references.size(), 5000u);
  // Each corpus input also behind a path and a dot-segment prefix, which
  // the predicate accepts whatever follows: "./https://h/x" is a path.
  const size_t corpus_references = references.size();
  for (size_t i = 0; i < corpus_references; ++i) {
    references.push_back("./" + references[i]);
    references.push_back("a/../" + references[i]);
  }
  // On the predicate's edges: slashes, backslashes and skipped bytes at the
  // start, a ':' before and after the first delimiter, surrounding controls.
  for (const char* reference : {"",
                                " ",
                                "\x01",
                                "/",
                                "\\",
                                "//",
                                "\\\\",
                                "/\\",
                                "\\/",
                                "/\t/h/x",
                                "\\\n\\h/x",
                                " //h/x",
                                "\x01\x1f//h/x",
                                "\t//h/x",
                                "/\r\n/h/x",
                                "/ /h/x",
                                "/\x01/h/x",
                                "a:b",
                                "a\t:b",
                                "\ta:b",
                                "./a:b",
                                "/a:b",
                                "?a:b",
                                "#a:b",
                                "\\a:b",
                                "a/b:c",
                                "a?b:c",
                                "a#b:c",
                                "%2F%2Fh/x",
                                "h:",
                                ":",
                                ":/x",
                                "1:x",
                                "+a:x",
                                "https:x.css",
                                "http:/x",
                                "file:x",
                                "javascript:x",
                                "data:,x",
                                "../a",
                                "..//h/x",
                                "./..//h/x",
                                "x",
                                "x.css?v=1",
                                "?q",
                                "#f",
                                "a b/c",
                                "\xC3\xBC/x",
                                "/x\t/y",
                                "//////h/x"}) {
    references.emplace_back(reference);
  }

  std::vector<Page> pages;
  for (const char* scheme : {"https", "http", ""}) {
    pages.push_back(PageOf("/a/b/p.html", scheme, "example.com"));
    pages.push_back(PageOf("/", scheme, "example.com"));
    pages.push_back(PageOf("example.com/p", scheme, "example.com"));
    pages.push_back(PageOf("//cdn.example.org/a/", scheme, "example.com"));
    pages.push_back(PageOf("//cdn.example.org/a/?q", scheme, "example.com"));
  }
  pages.push_back(PageOf("/a/b/p.html", "https", ""));
  // A page URL that starts with "//" and no page host (a request without a
  // Host header): the page has no origin, so only an empty origin passes;
  // cdn.example.org is never taken for the page's host.
  pages.push_back(PageOf("//cdn.example.org/a/", "https", ""));
  for (const char* url :
       {"https://example.com/a/b/p.html", "http://example.com:8080/a/",
        "https://user:pw@example.com/a?q#f", "https://EXAMPLE.com:443/",
        "http://[::1]/a", "http://192.168.0.1/a/", "file:///a/b",
        "file://host/a/b", "ftp://h.example/x", "ws://h.example/x",
        "foo://h.example/x", "foo:/x", "foo:x", "about:blank",
        "data:text/html,x", "javascript:x", "https://xn--tda.example/a/"}) {
    pages.push_back(PageOf(url, "https", "example.com"));
  }
  for (const std::string& base : bases) {
    pages.push_back(PageOf(base, "https", "example.com"));
  }

  size_t accepted = 0;
  size_t checks = 0;
  size_t hinted = 0;            // would have been hinted: a difference
  size_t two_slash_checks = 0;  // under a page URL that starts with "//"
  for (const std::string& reference : references) {
    if (!UrlReferenceNamesNoHost(reference)) continue;
    ++accepted;
    for (const Page& page : pages) {
      const std::string origin = FetchOrigin(page.resolver, reference);
      const bool not_hinted = origin.empty() || origin == page.origin;
      ++checks;
      if (page.url.starts_with("//")) ++two_slash_checks;
      if (not_hinted) continue;
      if (++hinted <= 20) {
        ADD_FAILURE() << "[" << Printable(reference) << "] under page ["
                      << Printable(page.url) << "] scheme " << page.scheme
                      << ": origin " << origin << ", page origin "
                      << page.origin;
      }
    }
  }
  std::printf(
      "%zu references, %zu accepted, %zu pages, %zu checks, %zu that would "
      "have been hinted; %zu checks under a page URL that starts with //\n",
      references.size(), accepted, pages.size(), checks, hinted,
      two_slash_checks);
  EXPECT_GT(accepted, 10000u);
  EXPECT_GT(checks, 500000u);
  EXPECT_EQ(0u, hinted);
  // The property holds under page URLs that start with "//" too.
  EXPECT_GT(two_slash_checks, 0u);
}

// The predicate's own cases, written out.
TEST(UrlReferenceHostTest, Cases) {
  for (const char* yes :
       {"", " ", "a.css", "/a.css", "../a", "?q", "#f", "/a:b", "./a:b", "\\a",
        " \t/a", "/\x01/h", "%2F%2Fh/x", "a/b:c", "a?b:c"}) {
    EXPECT_TRUE(UrlReferenceNamesNoHost(yes)) << Printable(yes);
  }
  for (const char* no :
       {"//h/x", "\\\\h", "/\\h", "\\/h", "/\t/h", " //h", "\x01//h", "a:b",
        "a\t:b", "https://h/", "https:a.css", "data:,x", "h:", ":", ":/x"}) {
    EXPECT_FALSE(UrlReferenceNamesNoHost(no)) << Printable(no);
  }
}

}  // namespace
}  // namespace pagespeed
