// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

// The length bound on URL authorities (lib/base/url_util.cc) against a
// reference: the bound as it was first written, a plain one-character-at-a-
// time scan, kept here unchanged. For every input below the current bound
// must measure the same span, and refuse exactly the inputs the reference
// refuses (a span over 1,024 bytes). The inputs are every base, input and
// href of the shared URL corpus (test/data/url/url-corpus-v1.tsv), each also
// padded to either side of the limit at several places, plus generated
// inputs built to sit on the scan's edges: tabs, LF and CR inside the scheme
// and the authority, schemes in mixed case and of every length around the
// special ones, '@' anywhere, backslashes, empty authorities, surrounding
// C0 controls and spaces, and authorities of 1,023 to 1,025 bytes.

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "gtest/gtest.h"
#include "lib/base/url_util.h"

namespace pagespeed {
namespace {

constexpr size_t kLimit = 1024;

// ---------------------------------------------------------------------------
// The reference: the bound as first written.

bool ReferenceIsSpecialScheme(std::string_view scheme) {
  static constexpr std::string_view kSpecial[] = {"http", "https", "ws",
                                                  "wss",  "ftp",   "file"};
  for (std::string_view special : kSpecial) {
    if (scheme.size() != special.size()) continue;
    bool equal = true;
    for (size_t i = 0; i < scheme.size() && equal; ++i) {
      char c = scheme[i];
      if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
      equal = c == special[i];
    }
    if (equal) return true;
  }
  return false;
}

size_t ReferenceHostSpanBound(std::string_view input) {
  while (!input.empty() && static_cast<unsigned char>(input.front()) <= 0x20) {
    input.remove_prefix(1);
  }
  while (!input.empty() && static_cast<unsigned char>(input.back()) <= 0x20) {
    input.remove_suffix(1);
  }
  const auto skipped = [](char c) {
    return c == '\t' || c == '\n' || c == '\r';
  };
  size_t i = 0;
  std::string scheme;
  size_t j = 0;
  bool has_scheme = false;
  while (j < input.size()) {
    const char c = input[j];
    if (skipped(c)) {
      ++j;
      continue;
    }
    const bool alpha = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    const bool digit = c >= '0' && c <= '9';
    if (c == ':' && !scheme.empty()) {
      has_scheme = true;
      ++j;
      break;
    }
    if (!(alpha ||
          (!scheme.empty() && (digit || c == '+' || c == '-' || c == '.')))) {
      break;
    }
    if (scheme.size() > 16) break;
    scheme.push_back(c);
    ++j;
  }
  if (has_scheme) {
    if (!ReferenceIsSpecialScheme(scheme)) return 0;
    i = j;
  }
  size_t slashes = 0;
  while (i < input.size() &&
         (input[i] == '/' || input[i] == '\\' || skipped(input[i]))) {
    if (!skipped(input[i])) ++slashes;
    ++i;
  }
  if (!has_scheme && slashes < 2) return 0;
  size_t length = 0;
  for (; i < input.size(); ++i) {
    const char c = input[i];
    if (c == '/' || c == '\\' || c == '?' || c == '#') break;
    if (!skipped(c)) ++length;
  }
  return length;
}

// ---------------------------------------------------------------------------
// Comparison.

struct Tally {
  size_t inputs = 0;
  size_t refused = 0;      // by the reference
  size_t near_limit = 0;   // reference span within 4 bytes of the limit
  size_t differences = 0;  // span or decision differs
};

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
  if (value.size() > 80) out += "...(" + std::to_string(value.size()) + ")";
  return out;
}

void Compare(std::string_view input, Tally& tally) {
  ++tally.inputs;
  const size_t want = ReferenceHostSpanBound(input);
  const bool want_refused = want > kLimit;
  if (want_refused) ++tally.refused;
  if (want + 4 >= kLimit && want <= kLimit + 4) ++tally.near_limit;
  const size_t got = UrlHostSpanBoundForTest(input);
  const bool got_refused = UrlHostSpanExceedsBoundForTest(input);
  // The span counts at most one per byte of the input: what lets the bound
  // accept an input no longer than the limit without scanning it.
  EXPECT_LE(got, input.size()) << "[" << Printable(input) << "]";
  if (got == want && got_refused == want_refused) return;
  if (++tally.differences <= 20) {
    ADD_FAILURE() << "[" << Printable(input) << "] reference span " << want
                  << " refused " << want_refused << ", bound span " << got
                  << " refused " << got_refused;
  }
}

// `value` and copies of it padded with `count` bytes of `pad` at the start,
// after the first ':', after the first run of slashes, before the first '@',
// before the first '/' after the authority start, and at the end.
std::vector<std::string> Padded(const std::string& value, size_t count,
                                char pad) {
  std::vector<size_t> at = {0, value.size()};
  if (size_t c = value.find(':'); c != std::string::npos) at.push_back(c + 1);
  if (size_t s = value.find_first_of("/\\"); s != std::string::npos) {
    size_t e = value.find_first_not_of("/\\\t", s);
    if (e == std::string::npos) e = value.size();
    at.push_back(e);
    if (size_t t = value.find_first_of("/\\?#", e); t != std::string::npos) {
      at.push_back(t);
    }
  }
  if (size_t a = value.find('@'); a != std::string::npos) at.push_back(a);
  std::vector<std::string> out;
  for (const size_t pos : at) {
    std::string padded = value;
    padded.insert(pos, count, pad);
    out.push_back(std::move(padded));
  }
  return out;
}

// ---------------------------------------------------------------------------
// The corpus, read as url_corpus_test reads it.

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

TEST(UrlHostBoundTest, CorpusMatchesReference) {
  const std::string corpus = ReadFile("test/data/url/url-corpus-v1.tsv");
  ASSERT_FALSE(corpus.empty());
  Tally tally;
  size_t rows = 0;
  for (const std::string_view line : Split(corpus, '\n')) {
    if (line.empty() || line[0] == '#' || line.starts_with("id\t")) continue;
    const std::vector<std::string_view> fields = Split(line, '\t');
    ASSERT_EQ(fields.size(), 7u) << line;
    ++rows;
    for (const size_t f : {size_t{1}, size_t{2}, size_t{4}}) {
      const std::optional<std::string> value = Unescape(fields[f]);
      ASSERT_TRUE(value.has_value()) << line;
      Compare(*value, tally);
      for (const size_t count : {kLimit - 1, kLimit, kLimit + 1}) {
        for (const char pad : {'a', '@', '\t'}) {
          for (const std::string& padded : Padded(*value, count, pad)) {
            Compare(padded, tally);
          }
        }
      }
    }
  }
  std::printf(
      "corpus: %zu rows, %zu inputs, %zu refused by the reference, %zu with "
      "a span within 4 bytes of the limit, %zu differences\n",
      rows, tally.inputs, tally.refused, tally.near_limit, tally.differences);
  EXPECT_GT(rows, 5000u);
  EXPECT_GT(tally.refused, 0u);
  EXPECT_GT(tally.near_limit, 0u);
  EXPECT_EQ(0u, tally.differences);
}

// An authority of `length` bytes that are not '/', '\\', '?' or '#', with
// `marks` (an '@', a tab, ...) at a few places in it. Tabs, LF and CR are
// not counted by the parser, so they are added on top of `length`.
std::vector<std::string> Authorities(size_t length) {
  std::vector<std::string> out;
  out.emplace_back(length, 'a');
  if (length == 0) return out;
  for (const char mark : {'@', ':', '%', '.', '\x01', ' ', '\x7f', '\xC2'}) {
    for (const size_t at : {size_t{0}, length / 2, length - 1}) {
      std::string authority(length, 'a');
      authority[at] = mark;
      out.push_back(std::move(authority));
    }
  }
  std::string two_ats(length, 'b');
  two_ats[0] = '@';
  two_ats[length - 1] = '@';
  out.push_back(std::move(two_ats));
  for (const std::string_view skipped : {"\t", "\n", "\r", "\t\n\r"}) {
    for (const size_t at : {size_t{0}, length / 2, length}) {
      std::string authority(length, 'a');
      authority.insert(at, skipped);
      out.push_back(std::move(authority));
    }
  }
  return out;
}

TEST(UrlHostBoundTest, GeneratedInputsMatchReference) {
  // Every length a scheme may have around the special ones, in mixed case,
  // with tabs, LF and CR inside, and with the characters a scheme may hold.
  const std::vector<std::string> schemes = {
      "",
      "http",
      "HTTP",
      "hTtPs",
      "HTTPS",
      "ws",
      "WSS",
      "wS",
      "ftp",
      "FtP",
      "file",
      "FILE",
      "h\tttp",
      "ht\ntp",
      "http\r",
      "\thttp",
      "fi\tle",
      "w\ts",
      "f\nt\rp",
      "https\t",
      // A skipped byte between the fifth and the sixth letter.
      "https\tx",
      "HTTPS\nX",
      "https\r\tx",
      "Files\t1",
      "httpx",
      "httpss",
      "htt",
      "h",
      "x",
      "fil",
      "files",
      "wss2",
      "http+",
      "ht-tp",
      "h.ttp",
      "a1+-.",
      "data",
      "about",
      "javascript",
      "mailto",
      "blob",
      "abcdefghijklmnopq",
      "abcdefghijklmnopqr",
      "abcdefghijklmnopqrs",
      "httpabcdefghijklm",
      "1http",
      "+http",
      "-",
      "\xC3\xA4http",
  };
  const std::vector<std::string> separators = {":", "", "\t:", ";"};
  const std::vector<std::string> slashes = {
      "", "/", "//", "\\\\", "/\\", "///", "\t/\t/", "\n\\\r\\", "/ /"};
  const std::vector<std::string> tails = {"", "/p", "?q", "#f", "\\x", "\t/"};
  const std::vector<std::string> leads = {"", " ", "\x01\t ", "\n"};
  const std::vector<std::string> trails = {"", " ", " \n\x1f"};

  Tally tally;
  for (const size_t length :
       {size_t{0}, size_t{1}, kLimit - 1, kLimit, kLimit + 1}) {
    const std::vector<std::string> authorities = Authorities(length);
    for (const std::string& scheme : schemes) {
      for (const std::string& separator : separators) {
        for (const std::string& slash : slashes) {
          for (const std::string& authority : authorities) {
            for (const std::string& tail : tails) {
              std::string core = scheme;
              core += separator;
              core += slash;
              core += authority;
              core += tail;
              Compare(core, tally);
              // Surrounding C0 controls and spaces: a subset, to keep the
              // count reasonable.
              if (authority.size() == length && tail.size() <= 1) {
                for (const std::string& lead : leads) {
                  for (const std::string& trail : trails) {
                    std::string wrapped = lead;
                    wrapped += core;
                    wrapped += trail;
                    Compare(wrapped, tally);
                  }
                }
              }
            }
          }
        }
      }
    }
  }
  // Inputs that are only controls, spaces and separators.
  for (const std::string_view small :
       {"", " ", "\t", ":", "//", "\\\\", "http:", "http://",
        "file:", "file:///", "https:\\\\", " \t\n\r\x01 "}) {
    Compare(small, tally);
  }

  // Random inputs over the characters the scan looks at, most of them long
  // enough to cross the limit (a fixed-seed generator, so a failure repeats).
  uint64_t state = 0x9E3779B97F4A7C15u;
  const auto next = [&state] {
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return state;
  };
  static constexpr std::string_view kAlphabet =
      "aAhHtTpPsSfFiIlLeEwW:/\\@?#\t\n\r .1+-\x01\x7f";
  for (int n = 0; n < 200000; ++n) {
    const size_t length = 1015 + next() % 20;
    std::string input;
    input.reserve(length);
    // Mostly 'a', with a structured prefix half the time.
    if (next() % 2 == 0) {
      static constexpr std::string_view kPrefixes[] = {
          "http://", "HTTPS:\\\\", "file:", "ws:/", "//", "\\\\", "ftp:"};
      input += kPrefixes[next() % std::size(kPrefixes)];
    }
    const uint64_t density = 1 + next() % 64;
    while (input.size() < length) {
      if (next() % density == 0) {
        input.push_back(kAlphabet[next() % kAlphabet.size()]);
      } else {
        input.push_back('a');
      }
    }
    Compare(input, tally);
  }
  std::printf(
      "generated: %zu inputs, %zu refused by the reference, %zu with a span "
      "within 4 bytes of the limit, %zu differences\n",
      tally.inputs, tally.refused, tally.near_limit, tally.differences);
  EXPECT_GT(tally.refused, 0u);
  EXPECT_GT(tally.near_limit, 0u);
  EXPECT_EQ(0u, tally.differences);
}

}  // namespace
}  // namespace pagespeed
