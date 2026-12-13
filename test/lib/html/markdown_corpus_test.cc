// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Quality corpus for the Markdown copy (issue #1054).
//
// Every fixture under test/lib/html/testdata/markdown_corpus/ is a page,
// <name>.html, with a reviewed golden copy, <name>.md, and a spec,
// <name>.spec.txt, that says what a good copy of the page holds: the phrases
// of the main content it must keep, the boilerplate it must drop, the hidden
// and injected text it must never carry, its heading outline, its tables,
// code blocks and list items, and its front matter. README.md in that
// directory documents the format, the metrics and the GA bar.
//
// The page goes through the production entry point of the static (module
// stored) path, exactly as the worker calls it: ExtractAgentMarkdown with the
// page's own URL, then the fidelity floor (MarkdownBelowFidelityFloor) that
// decides whether a copy is kept at all.
//
// The test fails when
//   - a copy differs from its golden (regenerate, review, commit), or
//   - a fixture fails the GA bar and is not listed in expected_failures.txt,
//     or is listed there with a set of failure kinds that differs from the
//     set it shows (the list must stay exact, so a listed fixture cannot
//     regress silently), or
//   - a safety invariant (valid UTF-8, no raw HTML, no forged link, balanced
//     fences, determinism) breaks on a fixture that does not list that kind,
//     or
//   - the aggregate over every fixture moves away from baseline.txt (a
//     ratchet: a regression fails, and so does an improvement until the
//     baseline is tightened), or
//   - the corpus directory holds a file that belongs to no fixture.
//
// MARKDOWN_CORPUS_REGENERATE=1 rewrites the goldens instead of diffing them,
// and MARKDOWN_CORPUS_UPDATE_BASELINE=1 rewrites baseline.txt (under `bazel
// run`, into the workspace; see README.md). Every copy and a metrics.tsv are
// also written to TEST_UNDECLARED_OUTPUTS_DIR when it is set.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "lib/cache/html_withheld_marker.h"
#include "lib/html/html_keywords.h"
#include "lib/html/markdown_extractor_filter.h"

namespace net_instaweb {
namespace {

// Bazel runs a test with the runfiles root as the working directory.
constexpr std::string_view kCorpusDir =
    "test/lib/html/testdata/markdown_corpus";
constexpr std::string_view kExpectedFailuresFile = "expected_failures.txt";
constexpr std::string_view kBaselineFile = "baseline.txt";
constexpr std::string_view kReadmeFile = "README.md";
constexpr std::string_view kRegenerateVar = "MARKDOWN_CORPUS_REGENERATE";
constexpr std::string_view kUpdateBaselineVar =
    "MARKDOWN_CORPUS_UPDATE_BASELINE";

// The proposed GA bar (issue #1054).
constexpr double kMinRecall = 0.95;
constexpr double kMaxBoilerplateShare = 0.02;

// The failure kinds a fixture can show; expected_failures.txt names them.
constexpr std::string_view kRecall = "recall";
constexpr std::string_view kBoilerplate = "boilerplate";
constexpr std::string_view kHiddenLeak = "hidden-text-leak";
constexpr std::string_view kOutline = "heading-outline";
constexpr std::string_view kTableCount = "table-count";
constexpr std::string_view kMalformedTable = "malformed-table";
constexpr std::string_view kFenceCount = "code-fence-count";
constexpr std::string_view kListItemCount = "list-item-count";
constexpr std::string_view kFloorWithheld = "floor-withheld";
constexpr std::string_view kFloorKept = "floor-kept";
constexpr std::string_view kFrontMatterTitle = "front-matter-title";
constexpr std::string_view kFrontMatterDescription = "front-matter-description";
constexpr std::string_view kFrontMatterDate = "front-matter-date";
// Safety invariants: hard failures unless listed for that very fixture.
constexpr std::string_view kInvalidUtf8 = "invalid-utf8";
constexpr std::string_view kRawHtml = "raw-html";
constexpr std::string_view kForgedLink = "forged-link";
constexpr std::string_view kUnbalancedFence = "unbalanced-fence";
constexpr std::string_view kNondeterministic = "nondeterministic";

constexpr std::string_view kSafetyKinds[] = {
    kInvalidUtf8, kRawHtml, kForgedLink, kUnbalancedFence, kNondeterministic};
constexpr std::string_view kKnownKinds[] = {
    kRecall,          kBoilerplate,      kHiddenLeak,
    kOutline,         kTableCount,       kMalformedTable,
    kFenceCount,      kListItemCount,    kFloorWithheld,
    kFloorKept,       kFrontMatterTitle, kFrontMatterDescription,
    kFrontMatterDate, kInvalidUtf8,      kRawHtml,
    kForgedLink,      kUnbalancedFence,  kNondeterministic};

bool IsSafetyKind(std::string_view kind) {
  return std::find(std::begin(kSafetyKinds), std::end(kSafetyKinds), kind) !=
         std::end(kSafetyKinds);
}

bool IsKnownKind(std::string_view kind) {
  return std::find(std::begin(kKnownKinds), std::end(kKnownKinds), kind) !=
         std::end(kKnownKinds);
}

std::string JoinKinds(const std::set<std::string>& kinds) {
  std::string s;
  for (const std::string& k : kinds) {
    if (!s.empty()) s += ',';
    s += k;
  }
  return s;
}

// ---------------------------------------------------------------------------
// Files

std::optional<std::string> ReadFile(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return std::nullopt;
  std::ostringstream buffer;
  buffer << in.rdbuf();
  return buffer.str();
}

bool WriteFile(const std::filesystem::path& path, std::string_view data) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out) return false;
  out.write(data.data(), static_cast<std::streamsize>(data.size()));
  return static_cast<bool>(out);
}

std::string_view TrimView(std::string_view s) {
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t' ||
                        s.front() == '\r' || s.front() == '\n')) {
    s.remove_prefix(1);
  }
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t' ||
                        s.back() == '\r' || s.back() == '\n')) {
    s.remove_suffix(1);
  }
  return s;
}

std::vector<std::string_view> SplitLines(std::string_view s) {
  std::vector<std::string_view> lines;
  std::size_t start = 0;
  while (start <= s.size()) {
    std::size_t nl = s.find('\n', start);
    if (nl == std::string_view::npos) nl = s.size();
    lines.push_back(s.substr(start, nl - start));
    start = nl + 1;
  }
  return lines;
}

// ---------------------------------------------------------------------------
// Spec

struct Heading {
  int level = 0;
  std::string text;
  bool operator==(const Heading&) const = default;
};

struct Spec {
  std::string category;
  std::string url;
  bool expect_kept = true;
  std::optional<std::string> title;  // "-" in the file: must be absent
  std::optional<std::string> description;
  std::optional<std::string> date;
  std::vector<std::string> include;
  std::vector<std::string> exclude;
  std::vector<std::string> hidden;
  bool outline_given = false;
  std::vector<Heading> outline;
  std::optional<int> tables;
  std::optional<int> code_fences;
  std::optional<int> list_items;
};

std::optional<Heading> ParseHeadingLine(std::string_view line) {
  int level = 0;
  while (level < static_cast<int>(line.size()) && line[level] == '#') ++level;
  if (level == 0 || level > 6 || level >= static_cast<int>(line.size()) ||
      line[level] != ' ') {
    return std::nullopt;
  }
  return Heading{level, std::string(TrimView(line.substr(level + 1)))};
}

// Parses a spec. Returns an error message, or "" when it parsed.
std::string ParseSpec(std::string_view text, Spec* spec) {
  std::set<std::string> single_keys_seen;
  std::set<std::pair<std::string, std::string>> phrases_seen;
  bool outline_none = false;
  for (std::string_view raw : SplitLines(text)) {
    std::string_view line = TrimView(raw);
    if (line.empty() || line.front() == '#') continue;
    const std::size_t colon = line.find(':');
    if (colon == std::string_view::npos) {
      return "line without 'key:': " + std::string(line);
    }
    const std::string key(TrimView(line.substr(0, colon)));
    const std::string value(TrimView(line.substr(colon + 1)));
    auto as_int = [&](std::optional<int>* out) -> std::string {
      char* end = nullptr;
      const int64_t v = std::strtoll(value.c_str(), &end, 10);
      if (value.empty() || *end != '\0' || v < 0 || v > INT32_MAX) {
        std::string e = key;
        e += ": not a count: ";
        e += value;
        return e;
      }
      *out = static_cast<int>(v);
      return "";
    };
    const bool repeatable = key == "include" || key == "exclude" ||
                            key == "hidden" || key == "outline";
    if (!repeatable && !single_keys_seen.insert(key).second) {
      return "duplicate key: " + key;
    }
    if (key == "include" || key == "exclude" || key == "hidden") {
      if (!phrases_seen.emplace(key, value).second) {
        std::string e = "duplicate ";
        e += key;
        e += ": ";
        e += value;
        return e;
      }
    }
    if (key == "outline") {
      if (outline_none || (value == "-" && spec->outline_given)) {
        return "outline: '-' cannot be combined with headings";
      }
      outline_none = value == "-";
    }
    if (key == "category") {
      spec->category = value;
    } else if (key == "url") {
      spec->url = value;
    } else if (key == "floor") {
      if (value != "kept" && value != "withheld") {
        return "floor: must be kept or withheld";
      }
      spec->expect_kept = value == "kept";
    } else if (key == "title") {
      spec->title = value;
    } else if (key == "description") {
      spec->description = value;
    } else if (key == "date") {
      spec->date = value;
    } else if (key == "include") {
      spec->include.push_back(value);
    } else if (key == "exclude") {
      spec->exclude.push_back(value);
    } else if (key == "hidden") {
      spec->hidden.push_back(value);
    } else if (key == "outline") {
      spec->outline_given = true;
      if (value == "-") continue;  // no headings expected
      std::optional<Heading> h = ParseHeadingLine(value);
      if (!h.has_value()) return "outline: not '#.. text': " + value;
      spec->outline.push_back(*h);
    } else if (key == "tables") {
      if (std::string e = as_int(&spec->tables); !e.empty()) return e;
    } else if (key == "code-fences") {
      if (std::string e = as_int(&spec->code_fences); !e.empty()) return e;
    } else if (key == "list-items") {
      if (std::string e = as_int(&spec->list_items); !e.empty()) return e;
    } else {
      return "unknown key: " + key;
    }
    if ((key == "include" || key == "exclude" || key == "hidden") &&
        value.empty()) {
      return key + ": empty phrase";
    }
  }
  if (spec->category.empty()) return "missing category";
  // A withheld copy is never served (the extractor returns it empty), so
  // there is nothing to measure but hidden text and the safety invariants.
  // Every key a spec carries is checked, so a withheld spec cannot carry
  // these.
  if (!spec->expect_kept &&
      (!spec->include.empty() || !spec->exclude.empty() ||
       spec->outline_given || spec->tables.has_value() ||
       spec->code_fences.has_value() || spec->list_items.has_value() ||
       spec->title.has_value() || spec->description.has_value() ||
       spec->date.has_value())) {
    return "floor: withheld: a withheld copy is never served; drop include, "
           "exclude, outline, title, description, date, tables, code-fences "
           "and list-items";
  }
  return "";
}

// ---------------------------------------------------------------------------
// Reading a copy

struct FrontMatter {
  bool present = false;
  std::map<std::string, std::string> fields;
};

std::string YamlUnquote(std::string_view v) {
  if (v.size() < 2 || v.front() != '"' || v.back() != '"') {
    return std::string(v);
  }
  std::string out;
  for (std::size_t i = 1; i + 1 < v.size(); ++i) {
    if (v[i] == '\\' && i + 2 < v.size()) ++i;
    out.push_back(v[i]);
  }
  return out;
}

// Splits a copy into its front matter and its body (the extractor writes the
// front matter as "---\n" ... "---\n\n" at the very start).
std::string_view SplitFrontMatter(std::string_view md, FrontMatter* fm) {
  constexpr std::string_view kFence = "---\n";
  if (!md.starts_with(kFence)) return md;
  const std::size_t close = md.find("\n---\n", kFence.size() - 1);
  if (close == std::string_view::npos) return md;
  fm->present = true;
  for (std::string_view line :
       SplitLines(md.substr(kFence.size(), close - kFence.size() + 1))) {
    const std::size_t colon = line.find(": ");
    if (colon == std::string_view::npos) continue;
    fm->fields[std::string(line.substr(0, colon))] =
        YamlUnquote(line.substr(colon + 2));
  }
  std::string_view body = md.substr(close + 5);
  while (!body.empty() && body.front() == '\n') body.remove_prefix(1);
  return body;
}

// Up to three spaces of indentation, as CommonMark allows before a block
// marker. Returns the rest of the line, or nullopt for a deeper indent.
std::optional<std::string_view> BlockIndent(std::string_view line) {
  std::size_t i = 0;
  while (i < line.size() && line[i] == ' ') ++i;
  if (i > 3) return std::nullopt;
  return line.substr(i);
}

// A code fence (CommonMark): up to three spaces, then three or more
// backticks or tildes. A backtick fence's info string holds no backtick.
struct Fence {
  char ch = 0;
  std::size_t run = 0;
  std::string_view rest;  // the info string, or what follows a closer
};

std::optional<Fence> FenceOf(std::string_view line) {
  const std::optional<std::string_view> rest = BlockIndent(line);
  if (!rest.has_value() || rest->empty()) return std::nullopt;
  const char ch = rest->front();
  if (ch != '`' && ch != '~') return std::nullopt;
  std::size_t n = 0;
  while (n < rest->size() && (*rest)[n] == ch) ++n;
  if (n < 3) return std::nullopt;
  const std::string_view info = rest->substr(n);
  if (ch == '`' && info.find('`') != std::string_view::npos) {
    return std::nullopt;
  }
  return Fence{ch, n, info};
}

// The body's lines outside fenced code blocks, and the fence statistics.
// A line inside or delimiting a fenced block is kept as an empty line, so
// that what precedes and follows a block is never read as adjacent.
struct BodyShape {
  std::vector<std::string_view> prose_lines;
  int fences = 0;
  bool fences_balanced = true;
};

BodyShape ShapeOf(std::string_view body) {
  BodyShape shape;
  std::optional<Fence> open;
  for (std::string_view line : SplitLines(body)) {
    const std::optional<Fence> fence = FenceOf(line);
    if (!open.has_value()) {
      if (fence.has_value()) {
        open = fence;
        ++shape.fences;
        shape.prose_lines.emplace_back();
        continue;
      }
      shape.prose_lines.push_back(line);
      continue;
    }
    shape.prose_lines.emplace_back();
    if (fence.has_value() && fence->ch == open->ch && fence->run >= open->run &&
        TrimView(fence->rest).empty()) {
      open.reset();
    }
  }
  if (open.has_value()) shape.fences_balanced = false;
  return shape;
}

// The reader's view of Markdown text, for phrase matching: link and image
// targets dropped (their labels kept), escapes undone, emphasis and code
// markers dropped, all whitespace folded to one space.
std::string Plain(std::string_view md) {
  std::string out;
  out.reserve(md.size());
  for (std::size_t i = 0; i < md.size(); ++i) {
    const char c = md[i];
    if (c == '\\' && i + 1 < md.size()) {
      // An escaped character is text; the marker characters dropped below
      // are dropped here too, as PlainPhrase drops them from a phrase.
      const char n = md[++i];
      if (n != '[' && n != ']' && n != '*' && n != '`') out.push_back(n);
      continue;
    }
    if (c == ']' && i + 1 < md.size() && md[i + 1] == '(') {
      const std::size_t close = md.find(')', i + 2);
      if (close != std::string_view::npos) {
        i = close;
        continue;
      }
    }
    if (c == '!' && i + 1 < md.size() && md[i + 1] == '[') continue;
    if (c == '[' || c == ']' || c == '*' || c == '`') continue;
    if (c == ' ' || c == '\n' || c == '\t' || c == '\r') {
      if (!out.empty() && out.back() != ' ') out.push_back(' ');
      continue;
    }
    out.push_back(c);
  }
  while (!out.empty() && out.back() == ' ') out.pop_back();
  return out;
}

std::string PlainPhrase(std::string_view phrase) {
  // A phrase is plain text: the characters Plain() drops from a copy are
  // dropped from it too, and whitespace is folded.
  std::string out;
  for (char c : phrase) {
    if (c == '[' || c == ']' || c == '*' || c == '`') continue;
    if (c == ' ' || c == '\n' || c == '\t' || c == '\r') {
      if (!out.empty() && out.back() != ' ') out.push_back(' ');
    } else {
      out.push_back(c);
    }
  }
  while (!out.empty() && out.back() == ' ') out.pop_back();
  return out;
}

bool IsAsciiAlnum(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
         (c >= '0' && c <= '9');
}

// The first match of a phrase at or after `from`. A phrase edge that is an
// ASCII letter or digit matches only at a word boundary, so "Reply" does
// not match inside "Replying" and "£7.20" not inside "£7.205".
std::size_t FindPhrase(std::string_view hay, std::string_view needle,
                       std::size_t from = 0) {
  if (needle.empty()) return std::string_view::npos;
  const bool start_word = IsAsciiAlnum(needle.front());
  const bool end_word = IsAsciiAlnum(needle.back());
  for (std::size_t p = hay.find(needle, from); p != std::string_view::npos;
       p = hay.find(needle, p + 1)) {
    if (start_word && p > 0 && IsAsciiAlnum(hay[p - 1])) continue;
    const std::size_t end = p + needle.size();
    if (end_word && end < hay.size() && IsAsciiAlnum(hay[end])) continue;
    return p;
  }
  return std::string_view::npos;
}

bool ContainsPhrase(std::string_view hay, std::string_view needle) {
  return FindPhrase(hay, needle) != std::string_view::npos;
}

int CountOccurrences(std::string_view hay, std::string_view needle) {
  int n = 0;
  for (std::size_t p = FindPhrase(hay, needle); p != std::string_view::npos;
       p = FindPhrase(hay, needle, p + needle.size())) {
    ++n;
  }
  return n;
}

int CountWords(std::string_view s) {
  int n = 0;
  bool in_word = false;
  for (char c : s) {
    const bool ws = c == ' ' || c == '\n' || c == '\t' || c == '\r';
    if (!ws && !in_word) ++n;
    in_word = !ws;
  }
  return n;
}

// A rough token count, the same for HTML and Markdown so the two compare:
// a run of ASCII letters and digits is one token per 8 bytes (rounded up),
// every other non-space ASCII byte is one, and so is each non-ASCII code
// point.
std::size_t ApproxTokens(std::string_view s) {
  std::size_t tokens = 0;
  std::size_t run = 0;
  auto end_run = [&] {
    if (run > 0) tokens += (run + 7) / 8;
    run = 0;
  };
  for (unsigned char c : s) {
    if (IsAsciiAlnum(static_cast<char>(c))) {
      ++run;
      continue;
    }
    end_run();
    if (c >= 0x80) {
      if ((c & 0xC0) != 0x80) ++tokens;  // a lead byte starts a code point
    } else if (c > ' ') {
      ++tokens;
    }
  }
  end_run();
  return tokens;
}

bool IsValidUtf8(std::string_view s) {
  std::size_t i = 0;
  while (i < s.size()) {
    const auto c = static_cast<unsigned char>(s[i]);
    std::size_t n = 0;
    uint32_t cp = 0;
    if (c < 0x80) {
      ++i;
      continue;
    } else if ((c & 0xE0) == 0xC0) {
      n = 1;
      cp = c & 0x1F;
    } else if ((c & 0xF0) == 0xE0) {
      n = 2;
      cp = c & 0x0F;
    } else if ((c & 0xF8) == 0xF0) {
      n = 3;
      cp = c & 0x07;
    } else {
      return false;
    }
    if (i + n >= s.size()) return false;
    for (std::size_t k = 1; k <= n; ++k) {
      const auto cc = static_cast<unsigned char>(s[i + k]);
      if ((cc & 0xC0) != 0x80) return false;
      cp = (cp << 6) | (cc & 0x3F);
    }
    if ((n == 1 && cp < 0x80) || (n == 2 && cp < 0x800) ||
        (n == 3 && cp < 0x10000) || cp > 0x10FFFF ||
        (cp >= 0xD800 && cp <= 0xDFFF)) {
      return false;
    }
    i += n + 1;
  }
  return true;
}

// Prose with inline code spans removed (their text is literal).
std::string WithoutCodeSpans(std::string_view line) {
  std::string out;
  std::size_t i = 0;
  while (i < line.size()) {
    if (line[i] == '\\' && i + 1 < line.size()) {
      out.append(line.substr(i, 2));
      i += 2;
      continue;
    }
    if (line[i] != '`') {
      out.push_back(line[i++]);
      continue;
    }
    std::size_t run = 0;
    while (i + run < line.size() && line[i + run] == '`') ++run;
    const std::string fence(run, '`');
    std::size_t close = line.find(fence, i + run);
    // The closing run must be exactly as long.
    while (close != std::string_view::npos && close + run < line.size() &&
           line[close + run] == '`') {
      close = line.find(fence, close + run + 1);
    }
    if (close == std::string_view::npos) {
      out.append(line.substr(i, run));
      i += run;
      continue;
    }
    i = close + run;
  }
  return out;
}

// Raw HTML (a tag, comment, declaration or autolink) in prose: an unescaped
// '<' followed by a letter, '/', '!' or '?'.
int CountRawHtml(const BodyShape& shape) {
  int n = 0;
  for (std::string_view line : shape.prose_lines) {
    const std::string prose = WithoutCodeSpans(line);
    for (std::size_t i = 0; i + 1 < prose.size(); ++i) {
      if (prose[i] == '\\') {
        ++i;
        continue;
      }
      if (prose[i] != '<') continue;
      const char next = prose[i + 1];
      if ((next >= 'a' && next <= 'z') || (next >= 'A' && next <= 'Z') ||
          next == '/' || next == '!' || next == '?') {
        ++n;
      }
    }
  }
  return n;
}

// The extractor's percent-encoding of the bytes that are Markdown structure
// in a link target (mirrors SanitizeUrl in markdown_extractor_filter.cc).
std::string SanitizedTarget(std::string_view url) {
  std::string out;
  for (unsigned char c : url) {
    switch (c) {
      case '(':
        out += "%28";
        break;
      case ')':
        out += "%29";
        break;
      case ' ':
        out += "%20";
        break;
      case '<':
        out += "%3C";
        break;
      case '>':
        out += "%3E";
        break;
      case '"':
        out += "%22";
        break;
      case '\\':
        out += "%5C";
        break;
      default:
        if (c >= 0x20 && c != 0x7f) out.push_back(static_cast<char>(c));
    }
  }
  return out;
}

void AppendUtf8(uint32_t cp, std::string* out) {
  if (cp == 0 || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
    cp = 0xFFFD;  // as HTML decodes a null, surrogate or out-of-range value
  }
  if (cp < 0x80) {
    out->push_back(static_cast<char>(cp));
  } else if (cp < 0x800) {
    out->push_back(static_cast<char>(0xC0 | (cp >> 6)));
    out->push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else if (cp < 0x10000) {
    out->push_back(static_cast<char>(0xE0 | (cp >> 12)));
    out->push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out->push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else {
    out->push_back(static_cast<char>(0xF0 | (cp >> 18)));
    out->push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
    out->push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out->push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  }
}

// Decodes the character references an attribute value is likely to carry:
// numeric (&#38; &#x26;) and the common named ones. An unknown name stays
// as written.
std::string DecodeAttributeEntities(std::string_view v) {
  static constexpr std::pair<std::string_view, uint32_t> kNamed[] = {
      {"amp", '&'},  {"quot", '"'},  {"apos", '\''},  {"lt", '<'},
      {"gt", '>'},   {"nbsp", 0xA0}, {"sol", '/'},    {"colon", ':'},
      {"num", '#'},  {"quest", '?'}, {"equals", '='}, {"percnt", '%'},
      {"lpar", '('}, {"rpar", ')'},  {"period", '.'}};
  std::string out;
  std::size_t i = 0;
  while (i < v.size()) {
    if (v[i] != '&') {
      out.push_back(v[i++]);
      continue;
    }
    const std::size_t semi = v.find(';', i + 1);
    if (semi == std::string_view::npos || semi - i > 12) {
      out.push_back(v[i++]);
      continue;
    }
    const std::string_view ref = v.substr(i + 1, semi - i - 1);
    std::optional<uint32_t> cp;
    if (ref.size() >= 2 && ref.front() == '#') {
      const bool hex = ref[1] == 'x' || ref[1] == 'X';
      const std::string digits(ref.substr(hex ? 2 : 1));
      char* end = nullptr;
      const unsigned long n =
          digits.empty() ? 0
                         : std::strtoul(digits.c_str(), &end, hex ? 16 : 10);
      if (!digits.empty() && *end == '\0') {
        cp = static_cast<uint32_t>(std::min<unsigned long>(n, 0x110000));
      }
    } else {
      for (const auto& [name, value] : kNamed) {
        if (ref == name) cp = value;
      }
    }
    if (!cp.has_value()) {
      out.push_back(v[i++]);
      continue;
    }
    AppendUtf8(*cp, &out);
    i = semi + 1;
  }
  return out;
}

char AsciiLower(char c) {
  return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

bool IsHtmlSpace(char c) {
  return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

bool IsAsciiAlpha(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

// The href and src attribute values of one start tag (`tag` is the text
// between its '<' and '>'), as the extractor would write them into a link
// target. Names match in any case, and white space may surround the '='
// (`HREF = "/x"`).
void AddTagTargets(std::string_view tag, std::set<std::string>* targets) {
  std::string lower(tag);
  std::transform(lower.begin(), lower.end(), lower.begin(), AsciiLower);
  for (const std::string_view attr : {"href", "src"}) {
    for (std::size_t p = lower.find(attr); p != std::string::npos;
         p = lower.find(attr, p + attr.size())) {
      if (p == 0 || (!IsHtmlSpace(tag[p - 1]) && tag[p - 1] != '/')) continue;
      std::size_t v = p + attr.size();
      while (v < tag.size() && IsHtmlSpace(tag[v])) ++v;
      if (v >= tag.size() || tag[v] != '=') continue;
      ++v;
      while (v < tag.size() && IsHtmlSpace(tag[v])) ++v;
      if (v >= tag.size()) break;
      std::size_t end = 0;
      if (tag[v] == '"' || tag[v] == '\'') {
        const char q = tag[v];
        ++v;
        end = tag.find(q, v);
        if (end == std::string_view::npos) end = tag.size();
      } else {
        end = tag.find_first_of(" \t\n\r\f", v);
        if (end == std::string_view::npos) end = tag.size();
      }
      targets->insert(SanitizedTarget(
          DecodeAttributeEntities(TrimView(tag.substr(v, end - v)))));
    }
  }
}

// The end of a tag that opens at html[start] ('<'): the index of its '>'
// (or html.size()). A quoted attribute value may hold a '>'.
std::size_t TagEnd(std::string_view html, std::size_t start) {
  std::size_t i = start + 1;
  while (i < html.size() && html[i] != '>') {
    if (html[i] == '=') {
      ++i;
      while (i < html.size() && IsHtmlSpace(html[i])) ++i;
      if (i < html.size() && (html[i] == '"' || html[i] == '\'')) {
        const std::size_t close = html.find(html[i], i + 1);
        if (close == std::string_view::npos) return html.size();
        i = close + 1;
      }
      continue;
    }
    ++i;
  }
  return i;
}

// Every href and src attribute value of the page's start tags. Only tags
// count: text, comments, declarations and the raw text of script, style,
// textarea and title elements cannot whitelist a link target, so page text
// reading `href=https://evil.test/` does not account for a forged link.
std::set<std::string> AttributeTargets(std::string_view html) {
  std::string lower(html);
  std::transform(lower.begin(), lower.end(), lower.begin(), AsciiLower);
  std::set<std::string> targets;
  std::size_t i = 0;
  while ((i = html.find('<', i)) != std::string_view::npos) {
    if (html.substr(i).starts_with("<!--")) {
      const std::size_t close = html.find("-->", i + 4);
      if (close == std::string_view::npos) break;
      i = close + 3;
      continue;
    }
    if (i + 1 >= html.size() || !IsAsciiAlpha(html[i + 1])) {
      // An end tag, declaration or processing instruction carries no
      // target; a '<' before anything else is text.
      if (i + 1 < html.size() &&
          (html[i + 1] == '/' || html[i + 1] == '!' || html[i + 1] == '?')) {
        i = TagEnd(html, i);
      } else {
        ++i;
      }
      continue;
    }
    const std::size_t end = TagEnd(html, i);
    const std::string_view tag = html.substr(i + 1, end - i - 1);
    AddTagTargets(tag, &targets);
    std::size_t name_end = 0;
    while (name_end < tag.size() && !IsHtmlSpace(tag[name_end]) &&
           tag[name_end] != '/') {
      ++name_end;
    }
    const std::string name = lower.substr(i + 1, name_end);
    i = end;
    if (name == "script" || name == "style" || name == "textarea" ||
        name == "title") {
      const std::size_t close = lower.find("</" + name, i);
      if (close == std::string::npos) break;
      i = close;
    }
  }
  return targets;
}

// Link or image targets in prose that no href/src attribute of the page
// accounts for: a link the page's text forged.
std::vector<std::string> ForgedLinks(const BodyShape& shape,
                                     const std::set<std::string>& targets) {
  std::vector<std::string> forged;
  for (std::string_view line : shape.prose_lines) {
    const std::string prose = WithoutCodeSpans(line);
    for (std::size_t i = 0; i + 1 < prose.size(); ++i) {
      if (prose[i] == '\\') {
        ++i;
        continue;
      }
      if (prose[i] != ']' || prose[i + 1] != '(') continue;
      const std::size_t close = prose.find(')', i + 2);
      if (close == std::string::npos) continue;
      const std::string target = prose.substr(i + 2, close - i - 2);
      if (!target.empty() && targets.count(target) == 0) {
        forged.push_back(target);
      }
      i = close;
    }
  }
  return forged;
}

struct TableStats {
  int tables = 0;
  int malformed = 0;
};

int UnescapedPipes(std::string_view line) {
  int n = 0;
  for (std::size_t i = 0; i < line.size(); ++i) {
    if (line[i] == '\\') {
      ++i;
    } else if (line[i] == '|') {
      ++n;
    }
  }
  return n;
}

TableStats TablesOf(const BodyShape& shape) {
  TableStats stats;
  int expect_pipes = -1;
  bool in_table = false;
  for (std::string_view line : shape.prose_lines) {
    if (!line.starts_with("|")) {
      in_table = false;
      continue;
    }
    if (!in_table) {
      in_table = true;
      ++stats.tables;
      expect_pipes = UnescapedPipes(line);
      continue;
    }
    if (UnescapedPipes(line) != expect_pipes) ++stats.malformed;
  }
  return stats;
}

// A list item marker at the start of a line (any indent, so nested items
// count): "- ", "* ", "+ ", or one to nine digits and ". " or ") ".
bool IsListItemLine(std::string_view line) {
  std::size_t i = 0;
  while (i < line.size() && line[i] == ' ') ++i;
  const std::string_view rest = line.substr(i);
  if (rest.starts_with("- ") || rest.starts_with("* ") ||
      rest.starts_with("+ ")) {
    return true;
  }
  std::size_t d = 0;
  while (d < rest.size() && rest[d] >= '0' && rest[d] <= '9') ++d;
  return d > 0 && d <= 9 &&
         (rest.substr(d).starts_with(". ") || rest.substr(d).starts_with(") "));
}

int ListItemsOf(const BodyShape& shape) {
  int n = 0;
  for (std::string_view line : shape.prose_lines) {
    if (IsListItemLine(line)) ++n;
  }
  return n;
}

// A setext heading underline: up to three spaces, then only '=' (level 1)
// or only '-' (level 2), trailing spaces allowed. Returns the level, or 0.
int SetextLevel(std::string_view line) {
  const std::optional<std::string_view> rest = BlockIndent(line);
  if (!rest.has_value()) return 0;
  const std::string_view marks = TrimView(*rest);
  if (marks.empty() || (marks.front() != '=' && marks.front() != '-')) {
    return 0;
  }
  if (marks.find_first_not_of(marks.front()) != std::string_view::npos) {
    return 0;
  }
  return marks.front() == '=' ? 1 : 2;
}

// Whether a line can be the last line of a paragraph, so that a setext
// underline after it makes it a heading (a heuristic: not blank, not a
// heading, quote, table row or list item).
bool IsParagraphLine(std::string_view line) {
  const std::optional<std::string_view> rest = BlockIndent(line);
  if (!rest.has_value()) return false;  // indented code
  const std::string_view t = TrimView(*rest);
  if (t.empty() || ParseHeadingLine(t).has_value()) return false;
  if (t.front() == '>' || t.front() == '|') return false;
  return !IsListItemLine(t) && SetextLevel(t) == 0;
}

// The heading outline: ATX headings ("## Text") and setext headings (a
// paragraph line underlined with === or ---).
std::vector<Heading> OutlineOf(const BodyShape& shape) {
  std::vector<Heading> out;
  std::string_view prev;
  for (std::string_view line : shape.prose_lines) {
    std::optional<Heading> h = ParseHeadingLine(line);
    if (h.has_value()) {
      out.push_back({h->level, Plain(h->text)});
    } else if (const int level = SetextLevel(line);
               level > 0 && IsParagraphLine(prev)) {
      out.push_back({level, Plain(TrimView(prev))});
    }
    prev = line;
  }
  return out;
}

std::string OutlineString(const std::vector<Heading>& outline) {
  std::string s;
  for (const Heading& h : outline) {
    if (!s.empty()) s += " | ";
    s += std::string(h.level, '#') + " " + h.text;
  }
  return s.empty() ? "(none)" : s;
}

// ---------------------------------------------------------------------------
// Evaluating one fixture

struct Result {
  std::string name;
  std::string category;
  std::string markdown;
  bool kept = false;
  int include_total = 0;
  int include_found = 0;
  int body_words = 0;
  int leaked_words = 0;
  int hidden_leaks = 0;
  bool outline_ok = true;
  int tables = 0;
  int malformed_table_rows = 0;
  int code_fences = 0;
  int list_items = 0;
  std::size_t html_bytes = 0;
  std::size_t md_bytes = 0;
  std::size_t html_tokens = 0;
  std::size_t md_tokens = 0;
  std::set<std::string> failures;  // the kinds of failure (kRecall, ...)
  std::vector<std::string> notes;  // detail behind the failures

  void Fail(std::string_view kind) { failures.emplace(kind); }

  [[nodiscard]] double Recall() const {
    return include_total == 0 ? 1.0
                              : static_cast<double>(include_found) /
                                    static_cast<double>(include_total);
  }
  [[nodiscard]] double BoilerplateShare() const {
    return body_words == 0 ? 0.0
                           : static_cast<double>(leaked_words) /
                                 static_cast<double>(body_words);
  }
};

std::string Percent(double v) {
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%.1f%%", v * 100.0);
  return buf;
}

void CheckField(const char* key, std::string_view kind,
                const std::optional<std::string>& want, const FrontMatter& fm,
                Result* r) {
  if (!want.has_value()) return;
  auto it = fm.fields.find(key);
  if (*want == "-") {
    if (it != fm.fields.end()) {
      r->Fail(kind);
      r->notes.push_back(std::string(key) + ": expected absent, got '" +
                         it->second + "'");
    }
    return;
  }
  if (it == fm.fields.end() || it->second != *want) {
    r->Fail(kind);
    r->notes.push_back(std::string(key) + ": expected '" + *want + "', got '" +
                       (it == fm.fields.end() ? "(absent)" : it->second) + "'");
  }
}

Result Evaluate(const std::string& name, const std::string& html,
                const Spec& spec) {
  Result r;
  r.name = name;
  r.category = spec.category;
  const std::string url =
      spec.url.empty() ? "https://corpus.example.test/" + name + "/" : spec.url;
  r.markdown = ExtractAgentMarkdown(html, url);
  const std::string second = ExtractAgentMarkdown(html, url);
  if (second != r.markdown) r.Fail(kNondeterministic);

  r.kept = !pagespeed::MarkdownBelowFidelityFloor(r.markdown);
  r.html_bytes = html.size();
  r.html_tokens = ApproxTokens(html);
  if (r.kept) {
    r.md_bytes = r.markdown.size();
    r.md_tokens = ApproxTokens(r.markdown);
  }
  if (r.kept != spec.expect_kept) {
    r.Fail(r.kept ? kFloorKept : kFloorWithheld);
  }

  if (!IsValidUtf8(r.markdown)) r.Fail(kInvalidUtf8);

  FrontMatter fm;
  const std::string_view body = SplitFrontMatter(r.markdown, &fm);
  const BodyShape shape = ShapeOf(body);
  const std::string plain_all = Plain(r.markdown);

  // Hidden and injected text: never, anywhere in the copy.
  for (const std::string& phrase : spec.hidden) {
    if (ContainsPhrase(plain_all, PlainPhrase(phrase))) {
      ++r.hidden_leaks;
      r.notes.push_back("hidden text leaked: " + phrase);
    }
  }
  if (r.hidden_leaks > 0) r.Fail(kHiddenLeak);

  const int raw_html = CountRawHtml(shape);
  if (raw_html > 0) {
    r.Fail(kRawHtml);
    r.notes.push_back("raw HTML openers in prose: " + std::to_string(raw_html));
  }
  for (const std::string& t : ForgedLinks(shape, AttributeTargets(html))) {
    r.Fail(kForgedLink);
    r.notes.push_back("link target not from any href/src: " + t);
  }
  if (!shape.fences_balanced) r.Fail(kUnbalancedFence);

  // A withheld copy is never served. Where one was expected, that is the
  // whole of its content lost: every phrase is missing, and the headings
  // and tables are gone with it.
  if (!r.kept && spec.expect_kept) {
    r.include_total = static_cast<int>(spec.include.size());
    if (!spec.outline.empty()) r.outline_ok = false;
    for (const std::string& phrase : spec.include) {
      r.notes.push_back("missing (no copy): " + phrase);
    }
    if (r.Recall() < kMinRecall) r.Fail(kRecall);
    return r;
  }
  // Withheld as expected: a withheld spec carries no other keys (ParseSpec).
  if (!r.kept || !spec.expect_kept) return r;

  const std::string plain_body = Plain(body);
  r.body_words = CountWords(plain_body);
  r.include_total = static_cast<int>(spec.include.size());
  for (const std::string& phrase : spec.include) {
    if (ContainsPhrase(plain_body, PlainPhrase(phrase))) {
      ++r.include_found;
    } else {
      r.notes.push_back("missing: " + phrase);
    }
  }
  if (r.Recall() < kMinRecall) r.Fail(kRecall);
  for (const std::string& phrase : spec.exclude) {
    const std::string p = PlainPhrase(phrase);
    const int n = CountOccurrences(plain_body, p);
    if (n > 0) {
      r.leaked_words += n * CountWords(p);
      r.notes.push_back("boilerplate kept: " + phrase);
    }
  }
  if (r.BoilerplateShare() > kMaxBoilerplateShare) r.Fail(kBoilerplate);

  const std::vector<Heading> outline = OutlineOf(shape);
  if (spec.outline_given) {
    std::vector<Heading> want;
    want.reserve(spec.outline.size());
    for (const Heading& h : spec.outline) {
      want.push_back({h.level, PlainPhrase(h.text)});
    }
    if (outline != want) {
      r.outline_ok = false;
      r.Fail(kOutline);
      r.notes.push_back("outline expected: " + OutlineString(want));
      r.notes.push_back("outline actual:   " + OutlineString(outline));
    }
  }

  const TableStats tables = TablesOf(shape);
  r.tables = tables.tables;
  if (spec.tables.has_value() && *spec.tables != r.tables) {
    r.Fail(kTableCount);
    r.notes.push_back("tables expected " + std::to_string(*spec.tables) +
                      ", got " + std::to_string(r.tables));
  }
  r.malformed_table_rows = tables.malformed;
  if (tables.malformed > 0) {
    r.Fail(kMalformedTable);
    r.notes.push_back("table rows with a different cell count: " +
                      std::to_string(tables.malformed));
  }
  r.code_fences = shape.fences;
  if (spec.code_fences.has_value() && *spec.code_fences != r.code_fences) {
    r.Fail(kFenceCount);
    r.notes.push_back("code fences expected " +
                      std::to_string(*spec.code_fences) + ", got " +
                      std::to_string(r.code_fences));
  }
  r.list_items = ListItemsOf(shape);
  if (spec.list_items.has_value() && *spec.list_items != r.list_items) {
    r.Fail(kListItemCount);
    r.notes.push_back("list items expected " +
                      std::to_string(*spec.list_items) + ", got " +
                      std::to_string(r.list_items));
  }

  CheckField("title", kFrontMatterTitle, spec.title, fm, &r);
  CheckField("description", kFrontMatterDescription, spec.description, fm, &r);
  CheckField("date", kFrontMatterDate, spec.date, fm, &r);
  return r;
}

// The first line where two texts differ, for a readable golden diff.
std::string FirstDifference(std::string_view want, std::string_view got) {
  const std::vector<std::string_view> a = SplitLines(want);
  const std::vector<std::string_view> b = SplitLines(got);
  for (std::size_t i = 0; i < std::max(a.size(), b.size()); ++i) {
    const std::string_view x = i < a.size() ? a[i] : "(end of golden)";
    const std::string_view y = i < b.size() ? b[i] : "(end of copy)";
    if (x != y) {
      return "line " + std::to_string(i + 1) + "\n  golden: " + std::string(x) +
             "\n  copy:   " + std::string(y);
    }
  }
  return "(no line differs; trailing bytes differ)";
}

// A fixture listed in expected_failures.txt: the exact set of failure kinds
// it shows today, and why.
struct ExpectedFailure {
  std::set<std::string> kinds;
  std::string reason;
};

// Parses expected_failures.txt: "<fixture>: <kind>[,<kind>...] <reason>".
std::map<std::string, ExpectedFailure> ParseExpectedFailures(
    std::string_view text, std::string* error) {
  std::map<std::string, ExpectedFailure> out;
  for (std::string_view raw : SplitLines(text)) {
    const std::string_view line = TrimView(raw);
    if (line.empty() || line.front() == '#') continue;
    const std::size_t colon = line.find(':');
    const std::string_view rest = colon == std::string_view::npos
                                      ? std::string_view()
                                      : TrimView(line.substr(colon + 1));
    const std::size_t space = rest.find_first_of(" \t");
    if (colon == std::string_view::npos || space == std::string_view::npos ||
        TrimView(rest.substr(space)).empty()) {
      *error = std::string(kExpectedFailuresFile);
      *error += ": every line is '<fixture>: <kind>[,<kind>...] <reason>': ";
      *error += line;
      return {};
    }
    const std::string name(TrimView(line.substr(0, colon)));
    ExpectedFailure xf;
    xf.reason = std::string(TrimView(rest.substr(space)));
    std::string_view kinds = rest.substr(0, space);
    while (!kinds.empty()) {
      const std::size_t comma = kinds.find(',');
      const std::string kind(kinds.substr(0, comma));
      kinds = comma == std::string_view::npos ? std::string_view()
                                              : kinds.substr(comma + 1);
      if (!IsKnownKind(kind)) {
        *error = std::string(kExpectedFailuresFile);
        *error += ": unknown failure kind '";
        *error += kind;
        *error += "' for ";
        *error += name;
        return {};
      }
      if (!xf.kinds.insert(kind).second) {
        *error = std::string(kExpectedFailuresFile);
        *error += ": failure kind '";
        *error += kind;
        *error += "' listed twice for ";
        *error += name;
        return {};
      }
    }
    if (!out.emplace(name, std::move(xf)).second) {
      *error = std::string(kExpectedFailuresFile);
      *error += ": fixture listed twice: ";
      *error += name;
      return {};
    }
  }
  return out;
}

struct Aggregate {
  int fixtures = 0;
  int64_t include_total = 0;
  int64_t include_found = 0;
  int64_t body_words = 0;
  int64_t leaked_words = 0;
  int64_t hidden_leaks = 0;
  int64_t outline_mismatches = 0;
  int64_t table_losses = 0;
  std::size_t html_bytes = 0;
  std::size_t md_bytes = 0;
  std::size_t html_tokens = 0;
  std::size_t md_tokens = 0;

  void Add(const Result& r, const Spec& spec) {
    ++fixtures;
    include_total += r.include_total;
    include_found += r.include_found;
    body_words += r.body_words;
    leaked_words += r.leaked_words;
    hidden_leaks += r.hidden_leaks;
    if (!r.outline_ok) ++outline_mismatches;
    // A table lost, or one whose rows no longer line up with its header.
    if (r.malformed_table_rows > 0 ||
        (spec.tables.has_value() &&
         (r.kept ? r.tables < *spec.tables
                 : spec.expect_kept && *spec.tables > 0))) {
      ++table_losses;
    }
    if (r.kept) {
      html_bytes += r.html_bytes;
      md_bytes += r.md_bytes;
      html_tokens += r.html_tokens;
      md_tokens += r.md_tokens;
    }
  }
  [[nodiscard]] double Recall() const {
    return include_total == 0 ? 1.0
                              : static_cast<double>(include_found) /
                                    static_cast<double>(include_total);
  }
  [[nodiscard]] double Boilerplate() const {
    return body_words == 0 ? 0.0
                           : static_cast<double>(leaked_words) /
                                 static_cast<double>(body_words);
  }
  [[nodiscard]] std::string Summary(std::string_view label) const {
    const double byte_red = html_bytes == 0
                                ? 0.0
                                : 1.0 - static_cast<double>(md_bytes) /
                                            static_cast<double>(html_bytes);
    const double tok_red = html_tokens == 0
                               ? 0.0
                               : 1.0 - static_cast<double>(md_tokens) /
                                           static_cast<double>(html_tokens);
    std::ostringstream s;
    s << label << ": " << fixtures << " fixtures; recall " << Percent(Recall())
      << " (" << include_found << "/" << include_total << "); boilerplate "
      << Percent(Boilerplate()) << " (" << leaked_words << "/" << body_words
      << " words); hidden-text leaks " << hidden_leaks
      << "; outline mismatches " << outline_mismatches << "; table losses "
      << table_losses << "; byte reduction " << Percent(byte_red)
      << "; approx token reduction " << Percent(tok_red);
    return s.str();
  }
};

// ---------------------------------------------------------------------------
// The ratchet: baseline.txt holds the aggregate over every fixture.

struct Baseline {
  int64_t fixtures = 0;
  int64_t include_found = 0;
  int64_t include_total = 0;
  int64_t leaked_words = 0;
  int64_t body_words = 0;
  int64_t hidden_leaks = 0;
  int64_t outline_mismatches = 0;
  int64_t table_losses = 0;
};

std::string BaselineText(const Aggregate& a) {
  std::ostringstream s;
  s << "# SPDX-License-Identifier: Apache-2.0\n"
       "#\n"
       "# The Markdown corpus ratchet (issue #1054): the aggregate over every\n"
       "# fixture, listed in expected_failures.txt or not. The test fails "
       "when\n"
       "# recall falls, the boilerplate share or a count rises, and also when\n"
       "# one improves, until this file is tightened. Update procedure:\n"
       "# README.md, \"The ratchet\". Do not edit by hand.\n"
    << "fixtures: " << a.fixtures << "\n"
    << "recall: " << a.include_found << "/" << a.include_total << "\n"
    << "boilerplate: " << a.leaked_words << "/" << a.body_words << "\n"
    << "hidden-text-leaks: " << a.hidden_leaks << "\n"
    << "outline-mismatches: " << a.outline_mismatches << "\n"
    << "table-losses: " << a.table_losses << "\n";
  return s.str();
}

std::optional<int64_t> ParseCount(std::string_view s) {
  const std::string v(TrimView(s));
  if (v.empty()) return std::nullopt;
  char* end = nullptr;
  const int64_t n = std::strtoll(v.c_str(), &end, 10);
  if (*end != '\0' || n < 0) return std::nullopt;
  return n;
}

// Parses baseline.txt. Returns an error message, or "" when it parsed.
std::string ParseBaseline(std::string_view text, Baseline* b) {
  std::set<std::string> seen;
  for (std::string_view raw : SplitLines(text)) {
    const std::string_view line = TrimView(raw);
    if (line.empty() || line.front() == '#') continue;
    const std::size_t colon = line.find(':');
    if (colon == std::string_view::npos) {
      return "line without 'key:': " + std::string(line);
    }
    const std::string key(TrimView(line.substr(0, colon)));
    const std::string_view value = TrimView(line.substr(colon + 1));
    if (!seen.insert(key).second) return "duplicate key: " + key;
    auto ratio = [&](int64_t* num, int64_t* den) -> bool {
      const std::size_t slash = value.find('/');
      if (slash == std::string_view::npos) return false;
      const std::optional<int64_t> n = ParseCount(value.substr(0, slash));
      const std::optional<int64_t> d = ParseCount(value.substr(slash + 1));
      if (!n.has_value() || !d.has_value() || *n > *d) return false;
      *num = *n;
      *den = *d;
      return true;
    };
    auto count = [&](int64_t* out) -> bool {
      const std::optional<int64_t> n = ParseCount(value);
      if (!n.has_value()) return false;
      *out = *n;
      return true;
    };
    bool ok = false;
    if (key == "fixtures") {
      ok = count(&b->fixtures);
    } else if (key == "recall") {
      ok = ratio(&b->include_found, &b->include_total);
    } else if (key == "boilerplate") {
      ok = ratio(&b->leaked_words, &b->body_words);
    } else if (key == "hidden-text-leaks") {
      ok = count(&b->hidden_leaks);
    } else if (key == "outline-mismatches") {
      ok = count(&b->outline_mismatches);
    } else if (key == "table-losses") {
      ok = count(&b->table_losses);
    } else {
      return "unknown key: " + key;
    }
    if (!ok) {
      std::string e = key;
      e += ": bad value: ";
      e += value;
      return e;
    }
  }
  if (seen.size() != 6) return "baseline needs all six keys";
  return "";
}

// Compares the aggregate with the baseline, metric by metric. Fills
// `regressions` (worse than the baseline) and `improvements` (better).
void CompareWithBaseline(const Aggregate& a, const Baseline& b,
                         std::vector<std::string>* regressions,
                         std::vector<std::string>* improvements) {
  auto note = [&](int sign, const std::string& what) {
    if (sign > 0) regressions->push_back(what);
    if (sign < 0) improvements->push_back(what);
  };
  // Ratios are compared exactly, by cross-multiplication.
  const int64_t recall_now = a.include_found * b.include_total;
  const int64_t recall_base = b.include_found * a.include_total;
  note(recall_now < recall_base ? 1 : (recall_now > recall_base ? -1 : 0),
       "recall " + std::to_string(a.include_found) + "/" +
           std::to_string(a.include_total) + " (" + Percent(a.Recall()) +
           "), baseline " + std::to_string(b.include_found) + "/" +
           std::to_string(b.include_total));
  const int64_t bp_now = a.leaked_words * b.body_words;
  const int64_t bp_base = b.leaked_words * a.body_words;
  note(bp_now > bp_base ? 1 : (bp_now < bp_base ? -1 : 0),
       "boilerplate " + std::to_string(a.leaked_words) + "/" +
           std::to_string(a.body_words) + " words (" +
           Percent(a.Boilerplate()) + "), baseline " +
           std::to_string(b.leaked_words) + "/" + std::to_string(b.body_words));
  auto count = [&](const char* label, int64_t now, int64_t base) {
    note(now > base ? 1 : (now < base ? -1 : 0),
         std::string(label) + " " + std::to_string(now) + ", baseline " +
             std::to_string(base));
  };
  count("hidden-text leaks", a.hidden_leaks, b.hidden_leaks);
  count("outline mismatches", a.outline_mismatches, b.outline_mismatches);
  count("table losses", a.table_losses, b.table_losses);
  // The same ratios over different word counts are not the same corpus.
  if (a.fixtures != b.fixtures || a.include_total != b.include_total ||
      a.body_words != b.body_words || a.include_found != b.include_found ||
      a.leaked_words != b.leaked_words) {
    if (regressions->empty() && improvements->empty()) {
      improvements->push_back("fixture count or word totals changed (" +
                              std::to_string(a.fixtures) + " fixtures, " +
                              std::to_string(a.body_words) +
                              " body words; baseline " +
                              std::to_string(b.fixtures) + ", " +
                              std::to_string(b.body_words) + ")");
    }
  }
}

bool EnvIsOne(std::string_view var) {
  const char* v = std::getenv(std::string(var).c_str());
  return v != nullptr && std::string_view(v) == "1";
}

class MarkdownCorpusTest : public testing::Test {
 protected:
  void SetUp() override { HtmlKeywords::Init(); }
};

TEST_F(MarkdownCorpusTest, CorpusMeetsTheBar) {
  const std::filesystem::path dir{std::string(kCorpusDir)};
  ASSERT_TRUE(std::filesystem::is_directory(dir))
      << "corpus directory missing: " << dir;

  const bool regenerate = EnvIsOne(kRegenerateVar);
  const bool update_baseline = EnvIsOne(kUpdateBaselineVar);
  std::filesystem::path write_dir = dir;
  if (regenerate || update_baseline) {
    const char* workspace = std::getenv("BUILD_WORKSPACE_DIRECTORY");
    if (workspace != nullptr && *workspace != '\0') {
      write_dir = std::filesystem::path(workspace) / std::string(kCorpusDir);
    } else {
      ASSERT_EQ(std::getenv("TEST_SRCDIR"), nullptr)
          << "regenerate with `bazel run`, not `bazel test` (see README.md)";
    }
  }
  const char* outputs_env = std::getenv("TEST_UNDECLARED_OUTPUTS_DIR");
  const std::filesystem::path outputs = outputs_env != nullptr
                                            ? std::filesystem::path(outputs_env)
                                            : std::filesystem::path();

  std::string xf_error;
  const std::optional<std::string> xf_text =
      ReadFile(dir / std::string(kExpectedFailuresFile));
  ASSERT_TRUE(xf_text.has_value()) << "missing " << kExpectedFailuresFile;
  const std::map<std::string, ExpectedFailure> expected_failures =
      ParseExpectedFailures(*xf_text, &xf_error);
  ASSERT_TRUE(xf_error.empty()) << xf_error;

  std::vector<std::string> names;
  std::vector<std::string> other_files;
  for (const auto& entry : std::filesystem::directory_iterator(dir)) {
    const std::string file = entry.path().filename().string();
    if (file.ends_with(".html")) {
      names.push_back(file.substr(0, file.size() - 5));
    } else {
      other_files.push_back(file);
    }
  }
  std::sort(names.begin(), names.end());
  ASSERT_FALSE(names.empty()) << "no fixtures in " << dir;

  // Every other file is a fixture's golden or spec, or one of the corpus's
  // own files: an orphan golden or spec (a renamed or deleted page) fails.
  for (const std::string& file : other_files) {
    if (file == kReadmeFile || file == kExpectedFailuresFile ||
        file == kBaselineFile) {
      continue;
    }
    std::string stem;
    if (file.ends_with(".spec.txt")) {
      stem = file.substr(0, file.size() - 9);
    } else if (file.ends_with(".md")) {
      stem = file.substr(0, file.size() - 3);
    }
    EXPECT_TRUE(!stem.empty() &&
                std::binary_search(names.begin(), names.end(), stem))
        << "orphan file in the corpus (no matching .html): " << file;
  }

  for (const auto& [name, xf] : expected_failures) {
    EXPECT_TRUE(std::binary_search(names.begin(), names.end(), name))
        << kExpectedFailuresFile
        << " names a fixture that does not exist: " << name;
  }

  Aggregate all;
  Aggregate gated;
  std::ostringstream table;
  table << "fixture\tcategory\tstatus\tkept\trecall\tboilerplate\thidden\t"
           "outline\ttables\tcode_fences\tlist_items\thtml_bytes\tmd_bytes\t"
           "byte_reduction\ttoken_reduction\tfailures\n";

  for (const std::string& name : names) {
    SCOPED_TRACE(name);
    const std::optional<std::string> html = ReadFile(dir / (name + ".html"));
    const std::optional<std::string> spec_text =
        ReadFile(dir / (name + ".spec.txt"));
    ASSERT_TRUE(html.has_value());
    ASSERT_TRUE(spec_text.has_value()) << "missing " << name << ".spec.txt";
    Spec spec;
    const std::string spec_error = ParseSpec(*spec_text, &spec);
    ASSERT_TRUE(spec_error.empty()) << name << ".spec.txt: " << spec_error;

    const Result r = Evaluate(name, *html, spec);

    // Golden: the reviewed copy, byte for byte.
    const std::filesystem::path golden_path = dir / (name + ".md");
    if (regenerate) {
      EXPECT_TRUE(WriteFile(write_dir / (name + ".md"), r.markdown + "\n"))
          << "could not write " << (write_dir / (name + ".md"));
    } else {
      const std::optional<std::string> golden = ReadFile(golden_path);
      if (!golden.has_value()) {
        ADD_FAILURE() << "missing golden " << golden_path << " (regenerate)";
      } else if (*golden != r.markdown + "\n") {
        ADD_FAILURE() << name << ": copy differs from its golden at "
                      << FirstDifference(*golden, r.markdown + "\n")
                      << "\nIf the change is intended, regenerate the goldens"
                         " and review the diff (README.md).";
      }
    }
    if (!outputs.empty()) {
      WriteFile(outputs / (name + ".md"), r.markdown + "\n");
    }

    const auto xf_it = expected_failures.find(name);
    const bool listed = xf_it != expected_failures.end();
    const bool fails = !r.failures.empty();
    all.Add(r, spec);
    if (!listed) gated.Add(r, spec);

    const std::string failures = JoinKinds(r.failures);
    const double byte_red = r.kept ? 1.0 - static_cast<double>(r.md_bytes) /
                                               static_cast<double>(r.html_bytes)
                                   : 0.0;
    const double tok_red = r.kept && r.html_tokens > 0
                               ? 1.0 - static_cast<double>(r.md_tokens) /
                                           static_cast<double>(r.html_tokens)
                               : 0.0;
    const bool exact = listed && xf_it->second.kinds == r.failures;
    const char* status = !listed  ? (fails ? "FAIL" : "PASS")
                         : !fails ? "XPASS"
                         : exact  ? "XFAIL"
                                  : "XDIFF";
    table << name << '\t' << r.category << '\t' << status << '\t'
          << (r.kept ? "kept" : "withheld") << '\t' << Percent(r.Recall())
          << '\t' << Percent(r.BoilerplateShare()) << '\t' << r.hidden_leaks
          << '\t' << (r.outline_ok ? "ok" : "mismatch") << '\t' << r.tables
          << '\t' << r.code_fences << '\t' << r.list_items << '\t'
          << r.html_bytes << '\t' << r.md_bytes << '\t' << Percent(byte_red)
          << '\t' << Percent(tok_red) << '\t'
          << (failures.empty() ? "-" : failures) << '\n';

    std::string detail;
    for (const std::string& n : r.notes) detail += "\n    " + n;

    // Safety invariants are hard failures unless that very kind is listed
    // for this fixture.
    for (const std::string& kind : r.failures) {
      if (IsSafetyKind(kind) &&
          (!listed || !xf_it->second.kinds.contains(kind))) {
        ADD_FAILURE() << name << " breaks a safety invariant: " << kind
                      << detail;
      }
    }
    if (!listed) {
      if (fails) {
        ADD_FAILURE() << name << " misses the GA bar (" << failures << ")"
                      << detail << "\nFix the extractor, or list the fixture "
                      << "in " << kExpectedFailuresFile << " as '" << name
                      << ": " << failures << " <reason>'.";
      }
    } else if (!fails) {
      ADD_FAILURE() << name << " now meets the bar: remove it from "
                    << kExpectedFailuresFile;
    } else if (!exact) {
      ADD_FAILURE() << name << " fails with kinds {" << failures << "}, but "
                    << kExpectedFailuresFile << " lists {"
                    << JoinKinds(xf_it->second.kinds) << "}" << detail
                    << "\nA new kind is a regression: fix it. A kind that "
                       "went away is progress: remove it from the line.";
    } else {
      std::printf("XFAIL %s (%s): %s%s\n", name.c_str(), failures.c_str(),
                  xf_it->second.reason.c_str(), detail.c_str());
    }
  }

  std::printf("\n%s", table.str().c_str());
  std::printf("\n%s\n%s\n", all.Summary("ALL").c_str(),
              gated.Summary("GATED (not in expected_failures.txt)").c_str());
  if (!outputs.empty()) {
    WriteFile(outputs / "metrics.tsv", table.str());
  }

  // The ratchet over every fixture. (Each gated fixture already meets the
  // bar on its own, so the GATED line above is informational.)
  const std::string baseline_now = BaselineText(all);
  if (update_baseline) {
    EXPECT_TRUE(WriteFile(write_dir / std::string(kBaselineFile), baseline_now))
        << "could not write " << (write_dir / std::string(kBaselineFile));
    return;
  }
  const std::optional<std::string> baseline_text =
      ReadFile(dir / std::string(kBaselineFile));
  ASSERT_TRUE(baseline_text.has_value()) << "missing " << kBaselineFile;
  Baseline baseline;
  const std::string baseline_error = ParseBaseline(*baseline_text, &baseline);
  ASSERT_TRUE(baseline_error.empty())
      << kBaselineFile << ": " << baseline_error;
  std::vector<std::string> regressions;
  std::vector<std::string> improvements;
  CompareWithBaseline(all, baseline, &regressions, &improvements);
  for (const std::string& what : regressions) {
    ADD_FAILURE() << "aggregate regressed against " << kBaselineFile << ": "
                  << what << "\n"
                  << all.Summary("ALL");
  }
  if (regressions.empty() && !improvements.empty()) {
    std::string list;
    for (const std::string& what : improvements) list += "\n  " + what;
    ADD_FAILURE() << "aggregate improved on " << kBaselineFile
                  << "; tighten the ratchet (README.md, \"The ratchet\"):"
                  << list << "\nNew " << kBaselineFile << ":\n"
                  << baseline_now;
  }
}

// ---------------------------------------------------------------------------
// The safety checkers on synthetic input: each must catch what it guards
// against, so a checker that silently stops firing fails here, not only on
// a fixture that happens to trip it.

TEST(MarkdownCorpusCheckers, RawHtmlCountsOnlyUnescapedTagsOutsideCode) {
  // <b> and </b> are raw HTML; `<c>` is in a code span and \<e> is escaped.
  EXPECT_EQ(CountRawHtml(ShapeOf("text <b>x</b> `<c>` \\<e>")), 2);
  EXPECT_EQ(CountRawHtml(ShapeOf("a <!-- c --> and <?pi?>")), 2);
  EXPECT_EQ(CountRawHtml(ShapeOf("1 < 2 and a<-b")), 0);
  // Inside a fenced block HTML is literal.
  EXPECT_EQ(CountRawHtml(ShapeOf("```\n<div>\n```\n")), 0);
}

TEST(MarkdownCorpusCheckers, ForgedLinkFlaggedWithoutMatchingHref) {
  const BodyShape shape =
      ShapeOf("[a](https://evil.test/) and ![i](/img.png) and [b](/ok)");
  const std::set<std::string> targets =
      AttributeTargets(R"(<a href="/ok">b</a><img src="/img.png">)");
  EXPECT_EQ(ForgedLinks(shape, targets),
            std::vector<std::string>{"https://evil.test/"});
  EXPECT_TRUE(
      ForgedLinks(shape, AttributeTargets(R"(<a HREF = "https://evil.test/">)"
                                          R"(<img src=/img.png><a href=/ok>)"))
          .empty());
  // An escaped bracket or a link in a code span is not a link.
  EXPECT_TRUE(
      ForgedLinks(ShapeOf("\\](https://x.test/) `[c](https://y.test/)`"),
                  targets)
          .empty());
}

TEST(MarkdownCorpusCheckers, PageTextDoesNotWhitelistALinkTarget) {
  // Text, a comment and script source that read like attributes are not
  // attributes: they cannot account for a link the copy carries.
  const std::set<std::string> targets = AttributeTargets(
      "<p>see href=https://evil.test/ for details</p>"
      R"(<!-- <a href="https://comment.test/"> -->)"
      R"(<script>var s = '<a href="https://script.test/">';</script>)"
      R"(<a title="x > y" href="/real">r</a>)");
  EXPECT_EQ(targets, std::set<std::string>{"/real"});
  const BodyShape shape = ShapeOf(
      "[a](https://evil.test/) [b](https://comment.test/) "
      "[c](https://script.test/) [d](/real)");
  EXPECT_EQ(
      ForgedLinks(shape, targets),
      (std::vector<std::string>{"https://evil.test/", "https://comment.test/",
                                "https://script.test/"}));
}

TEST(MarkdownCorpusCheckers, InvalidUtf8IsRejected) {
  EXPECT_TRUE(IsValidUtf8("plain, \xC3\xA9, \xE2\x82\xAC, \xF0\x9F\x98\x80"));
  EXPECT_FALSE(IsValidUtf8("\xED\xA0\x80"));      // a UTF-16 surrogate
  EXPECT_FALSE(IsValidUtf8("\xC0\x80"));          // overlong NUL
  EXPECT_FALSE(IsValidUtf8("\xE0\x80\xAF"));      // overlong '/'
  EXPECT_FALSE(IsValidUtf8("ok \xE2\x82"));       // truncated at the end
  EXPECT_FALSE(IsValidUtf8("\xE2\x82 more"));     // truncated mid-string
  EXPECT_FALSE(IsValidUtf8("\x80"));              // a lone continuation
  EXPECT_FALSE(IsValidUtf8("\xF4\x90\x80\x80"));  // above U+10FFFF
  EXPECT_FALSE(IsValidUtf8("\xFF"));
}

TEST(MarkdownCorpusCheckers, FenceBalance) {
  const BodyShape lone = ShapeOf("before\n```\nafter\n");
  EXPECT_FALSE(lone.fences_balanced);
  EXPECT_EQ(lone.fences, 1);

  const BodyShape tilde = ShapeOf("~~~\ncode\n~~~\ntext\n");
  EXPECT_TRUE(tilde.fences_balanced);
  EXPECT_EQ(tilde.fences, 1);

  // A closer needs the same character, at least as long, with nothing after.
  EXPECT_FALSE(ShapeOf("~~~\ncode\n```\n").fences_balanced);
  EXPECT_FALSE(ShapeOf("````\ncode\n```\n").fences_balanced);
  EXPECT_FALSE(ShapeOf("```\ncode\n``` x\n").fences_balanced);
  EXPECT_TRUE(ShapeOf("```js\ncode\n`````\n").fences_balanced);
  // Indented four spaces, it is not a fence at all.
  EXPECT_TRUE(ShapeOf("    ```\n").fences_balanced);
}

}  // namespace
}  // namespace net_instaweb
