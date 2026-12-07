// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Tests for the authority allowlist shared by the nginx host vouch and the
// worker's notification intake (lib/base/authority_host.h).

#include "lib/base/authority_host.h"

#include <cstddef>
#include <fstream>
#include <initializer_list>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "gtest/gtest.h"

namespace pagespeed {
namespace {

TEST(HostnameIsAuthority, AcceptsNamesAndLiteralsWithAnOptionalPort) {
  for (std::string_view host :
       {"example.com", "a.example.com", "EXAMPLE.com", "my_host.example",
        "xn--bcher-kva.example", "localhost", "10.0.0.9", "example.com.",
        "example.com:8080", "10.0.0.9:80", "[::1]", "[::1]:8080",
        "[2001:db8::1]:443", "[::ffff:10.0.0.1]"}) {
    EXPECT_TRUE(HostnameIsAuthority(host)) << host;
  }
}

// Hostnames that are not exactly an authority are rejected.
TEST(HostnameIsAuthority, RejectsNonAuthorityHost) {
  for (std::string_view host :
       {"a.invalid?.example", "a.invalid#.example", "a.invalid\\.example",
        "a.invalid/.example", "b.invalid@a.example", "b.invalid?.example",
        "[2001:db8::1]?.example", "example.com:80?.x", "example.com:80/x"}) {
    EXPECT_FALSE(HostnameIsAuthority(host)) << host;
  }
}

// An allowlist: bytes no URL parser treats specially today are refused too.
TEST(HostnameIsAuthority, RefusesAnyOtherByte) {
  for (std::string_view host : std::initializer_list<std::string_view>{
           "",       "a b",
           "a\tb",   "a\rb",
           "a\nb",   std::string_view("a\0b", 3),
           "a\177b", "a%2fb",
           "a!b",    "a;b",
           "a,b",    "a'b",
           "a\"b",   "a<b",
           "a~b",    "a+b",
           "a=b",    "a$b",
           "a*b",    "a(b)",
           "a[b]",   "b\xc3\xa4.example",
           "\xff"}) {
    EXPECT_FALSE(HostnameIsAuthority(host))
        << std::string(host.data(), host.size());
  }
}

TEST(HostnameIsAuthority, RefusesMalformedPortsAndLiterals) {
  for (std::string_view host :
       {":80", "example.com:", "example.com:8o", "example.com:123456",
        "example.com:80:81", "[]", "[::1", "[::1]x", "[::1]:", "[::g]",
        "[::1%25eth0]", "[::1]]"}) {
    EXPECT_FALSE(HostnameIsAuthority(host)) << host;
  }
}

// The vectors shared with the ASP.NET package's mirror of the allowlist
// (test/data/authority_host/authority-host-vectors.txt; the format is
// described at its top).  Bazel runs a test with the runfiles root as the
// working directory, so the workspace-relative path resolves directly.
struct Vector {
  bool accept = false;
  std::string host;
  size_t line = 0;
};

int HexValue(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

// Parses one quoted, escaped hostname; false on a malformed line.
bool Unquote(std::string_view quoted, std::string* out) {
  if (quoted.size() < 2 || quoted.front() != '"' || quoted.back() != '"') {
    return false;
  }
  quoted = quoted.substr(1, quoted.size() - 2);
  out->clear();
  for (size_t i = 0; i < quoted.size(); ++i) {
    const char c = quoted[i];
    if (c == '"') return false;
    if (c != '\\') {
      out->push_back(c);
      continue;
    }
    if (++i >= quoted.size()) return false;
    switch (quoted[i]) {
      case '\\':
        out->push_back('\\');
        break;
      case '"':
        out->push_back('"');
        break;
      case 't':
        out->push_back('\t');
        break;
      case 'r':
        out->push_back('\r');
        break;
      case 'n':
        out->push_back('\n');
        break;
      case '0':
        out->push_back('\0');
        break;
      case 'x': {
        if (i + 2 >= quoted.size()) return false;
        const int hi = HexValue(quoted[i + 1]);
        const int lo = HexValue(quoted[i + 2]);
        if (hi < 0 || lo < 0) return false;
        out->push_back(static_cast<char>((hi << 4) | lo));
        i += 2;
        break;
      }
      default:
        return false;
    }
  }
  return true;
}

std::vector<Vector> ReadSharedVectors() {
  std::ifstream in("test/data/authority_host/authority-host-vectors.txt",
                   std::ios::binary);
  std::ostringstream buffer;
  buffer << in.rdbuf();
  const std::string text = buffer.str();
  std::vector<Vector> vectors;
  size_t start = 0;
  size_t line_no = 0;
  while (start < text.size()) {
    size_t end = text.find('\n', start);
    if (end == std::string::npos) end = text.size();
    const std::string_view line(text.data() + start, end - start);
    start = end + 1;
    ++line_no;
    if (line.empty() || line.front() == '#') continue;
    Vector v;
    v.line = line_no;
    std::string_view rest;
    if (line.starts_with("accept ")) {
      v.accept = true;
      rest = line.substr(7);
    } else if (line.starts_with("refuse ")) {
      rest = line.substr(7);
    } else {
      ADD_FAILURE() << "malformed vector line " << line_no;
      continue;
    }
    if (!Unquote(rest, &v.host)) {
      ADD_FAILURE() << "malformed vector line " << line_no;
      continue;
    }
    vectors.push_back(std::move(v));
  }
  return vectors;
}

TEST(HostnameIsAuthority, SharedVectors) {
  const std::vector<Vector> vectors = ReadSharedVectors();
  ASSERT_GE(vectors.size(), 60u) << "the shared vector file was not found";
  size_t accepted = 0;
  for (const Vector& v : vectors) {
    EXPECT_EQ(HostnameIsAuthority(v.host), v.accept) << "line " << v.line;
    if (v.accept) ++accepted;
  }
  EXPECT_GT(accepted, 0u);
  EXPECT_LT(accepted, vectors.size());
}

TEST(ComposeOrigin, ComposesOnlyOnAnAuthority) {
  EXPECT_EQ(ComposeOrigin("https", "example.com"),
            std::optional<std::string>("https://example.com"));
  EXPECT_EQ(ComposeOrigin("http", "[::1]:8080"),
            std::optional<std::string>("http://[::1]:8080"));
  EXPECT_EQ(ComposeOrigin("https", "a.invalid?.example"), std::nullopt);
  EXPECT_EQ(ComposeOrigin("https", "b.invalid@a.example"), std::nullopt);
  EXPECT_EQ(ComposeOrigin("https", ""), std::nullopt);
}

TEST(ComposeOrigin, RefusesASchemeThatIsNotOne) {
  EXPECT_EQ(ComposeOrigin("", "example.com"), std::nullopt);
  EXPECT_EQ(ComposeOrigin("1http", "example.com"), std::nullopt);
  EXPECT_EQ(ComposeOrigin("http://other.example/", "example.com"),
            std::nullopt);
  EXPECT_EQ(ComposeOrigin("ht tp", "example.com"), std::nullopt);
  EXPECT_EQ(ComposeOrigin("web+x", "example.com"),
            std::optional<std::string>("web+x://example.com"));
}

}  // namespace
}  // namespace pagespeed
