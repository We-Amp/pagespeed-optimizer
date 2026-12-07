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
//     or is listed there and passes (the list must stay exact), or
//   - the aggregate over the fixtures not listed fails the bar.
// The aggregate over every fixture, listed or not, is printed: it is the
// honest number until the listed defects are fixed.
//
// MARKDOWN_CORPUS_REGENERATE=1 rewrites the goldens instead of diffing them
// (under `bazel run`, into the workspace; see README.md). Every copy and a
// metrics.tsv are also written to TEST_UNDECLARED_OUTPUTS_DIR when it is set.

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
constexpr std::string_view kRegenerateVar = "MARKDOWN_CORPUS_REGENERATE";

// The proposed GA bar (issue #1054).
constexpr double kMinRecall = 0.95;
constexpr double kMaxBoilerplateShare = 0.02;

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
      const long v = std::strtol(value.c_str(), &end, 10);
      if (value.empty() || *end != '\0' || v < 0) {
        return key + ": not a count: " + value;
      }
      *out = static_cast<int>(v);
      return "";
    };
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

bool IsFenceLine(std::string_view line, std::size_t* run) {
  std::size_t n = 0;
  while (n < line.size() && line[n] == '`') ++n;
  if (n < 3) return false;
  *run = n;
  return true;
}

// The body's lines outside fenced code blocks, and the fence statistics.
struct BodyShape {
  std::vector<std::string_view> prose_lines;
  int fences = 0;
  bool fences_balanced = true;
};

BodyShape ShapeOf(std::string_view body) {
  BodyShape shape;
  std::size_t open_run = 0;
  for (std::string_view line : SplitLines(body)) {
    std::size_t run = 0;
    if (open_run == 0) {
      if (IsFenceLine(line, &run)) {
        open_run = run;
        ++shape.fences;
        continue;
      }
      shape.prose_lines.push_back(line);
    } else if (IsFenceLine(line, &run) && run >= open_run &&
               TrimView(line.substr(run)).empty()) {
      open_run = 0;
    }
  }
  if (open_run != 0) shape.fences_balanced = false;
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

int CountOccurrences(std::string_view hay, std::string_view needle) {
  if (needle.empty()) return 0;
  int n = 0;
  for (std::size_t p = hay.find(needle); p != std::string_view::npos;
       p = hay.find(needle, p + needle.size())) {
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
    const bool alnum = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                       (c >= '0' && c <= '9');
    if (alnum) {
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
    const unsigned char c = static_cast<unsigned char>(s[i]);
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
      const unsigned char cc = static_cast<unsigned char>(s[i + k]);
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

std::string DecodeAttributeEntities(std::string_view v) {
  std::string out;
  for (std::size_t i = 0; i < v.size(); ++i) {
    if (v.substr(i).starts_with("&amp;")) {
      out.push_back('&');
      i += 4;
    } else if (v.substr(i).starts_with("&quot;")) {
      out.push_back('"');
      i += 5;
    } else {
      out.push_back(v[i]);
    }
  }
  return out;
}

// Every href= and src= attribute value in the page, as the extractor would
// write it into a link target.
std::set<std::string> AttributeTargets(std::string_view html) {
  std::set<std::string> targets;
  for (std::string_view attr : {"href=", "src=", "HREF=", "SRC="}) {
    for (std::size_t p = html.find(attr); p != std::string_view::npos;
         p = html.find(attr, p + attr.size())) {
      if (p > 0 && html[p - 1] != ' ' && html[p - 1] != '\n' &&
          html[p - 1] != '\t') {
        continue;
      }
      std::size_t v = p + attr.size();
      if (v >= html.size()) break;
      std::size_t end;
      if (html[v] == '"' || html[v] == '\'') {
        const char q = html[v];
        ++v;
        end = html.find(q, v);
      } else {
        end = html.find_first_of(" \t\n>", v);
      }
      if (end == std::string_view::npos) break;
      targets.insert(
          SanitizedTarget(DecodeAttributeEntities(html.substr(v, end - v))));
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

int ListItemsOf(const BodyShape& shape) {
  int n = 0;
  for (std::string_view line : shape.prose_lines) {
    std::size_t i = 0;
    while (i < line.size() && line[i] == ' ') ++i;
    std::string_view rest = line.substr(i);
    if (rest.starts_with("- ")) {
      ++n;
      continue;
    }
    std::size_t d = 0;
    while (d < rest.size() && rest[d] >= '0' && rest[d] <= '9') ++d;
    if (d > 0 && rest.substr(d).starts_with(". ")) ++n;
  }
  return n;
}

std::vector<Heading> OutlineOf(const BodyShape& shape) {
  std::vector<Heading> out;
  for (std::string_view line : shape.prose_lines) {
    std::optional<Heading> h = ParseHeadingLine(line);
    if (h.has_value()) out.push_back({h->level, Plain(h->text)});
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
  std::vector<std::string> failures;  // reasons this fixture misses the bar
  std::vector<std::string> notes;     // detail behind the failures

  double Recall() const {
    return include_total == 0 ? 1.0
                              : static_cast<double>(include_found) /
                                    static_cast<double>(include_total);
  }
  double BoilerplateShare() const {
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

void CheckField(const char* key, const std::optional<std::string>& want,
                const FrontMatter& fm, Result* r) {
  if (!want.has_value()) return;
  auto it = fm.fields.find(key);
  if (*want == "-") {
    if (it != fm.fields.end()) {
      r->failures.push_back(std::string("front matter ") + key);
      r->notes.push_back(std::string(key) + ": expected absent, got '" +
                         it->second + "'");
    }
    return;
  }
  if (it == fm.fields.end() || it->second != *want) {
    r->failures.push_back(std::string("front matter ") + key);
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
  if (second != r.markdown) r.failures.push_back("nondeterministic");

  r.kept = !pagespeed::MarkdownBelowFidelityFloor(r.markdown);
  r.html_bytes = html.size();
  r.html_tokens = ApproxTokens(html);
  if (r.kept) {
    r.md_bytes = r.markdown.size();
    r.md_tokens = ApproxTokens(r.markdown);
  }
  if (r.kept != spec.expect_kept) {
    r.failures.push_back(r.kept ? "kept, expected withheld by the floor"
                                : "withheld by the fidelity floor");
  }

  if (!IsValidUtf8(r.markdown)) r.failures.push_back("invalid UTF-8");

  FrontMatter fm;
  const std::string_view body = SplitFrontMatter(r.markdown, &fm);
  const BodyShape shape = ShapeOf(body);
  const std::string plain_all = Plain(r.markdown);

  // Hidden and injected text: never, anywhere in the copy.
  for (const std::string& phrase : spec.hidden) {
    if (plain_all.find(PlainPhrase(phrase)) != std::string::npos) {
      ++r.hidden_leaks;
      r.notes.push_back("hidden text leaked: " + phrase);
    }
  }
  if (r.hidden_leaks > 0) r.failures.push_back("hidden-text leak");

  const int raw_html = CountRawHtml(shape);
  if (raw_html > 0) {
    r.failures.push_back("raw HTML");
    r.notes.push_back("raw HTML openers in prose: " + std::to_string(raw_html));
  }
  for (const std::string& t : ForgedLinks(shape, AttributeTargets(html))) {
    r.failures.push_back("forged link");
    r.notes.push_back("link target not from any href/src: " + t);
  }
  if (!shape.fences_balanced) r.failures.push_back("unbalanced code fence");

  // A withheld copy is never served. Where one was expected, that is the
  // whole of its content lost: every phrase is missing, and the headings
  // and tables are gone with it.
  if (!r.kept && spec.expect_kept) {
    r.include_total = static_cast<int>(spec.include.size());
    if (!spec.outline.empty()) r.outline_ok = false;
    for (const std::string& phrase : spec.include) {
      r.notes.push_back("missing (no copy): " + phrase);
    }
    if (r.Recall() < kMinRecall) r.failures.push_back("recall");
    return r;
  }
  if (!r.kept || !spec.expect_kept) return r;

  const std::string plain_body = Plain(body);
  r.body_words = CountWords(plain_body);
  r.include_total = static_cast<int>(spec.include.size());
  for (const std::string& phrase : spec.include) {
    if (plain_body.find(PlainPhrase(phrase)) != std::string::npos) {
      ++r.include_found;
    } else {
      r.notes.push_back("missing: " + phrase);
    }
  }
  if (r.Recall() < kMinRecall) r.failures.push_back("recall");
  for (const std::string& phrase : spec.exclude) {
    const std::string p = PlainPhrase(phrase);
    const int n = CountOccurrences(plain_body, p);
    if (n > 0) {
      r.leaked_words += n * CountWords(p);
      r.notes.push_back("boilerplate kept: " + phrase);
    }
  }
  if (r.BoilerplateShare() > kMaxBoilerplateShare) {
    r.failures.push_back("boilerplate");
  }

  const std::vector<Heading> outline = OutlineOf(shape);
  if (spec.outline_given) {
    std::vector<Heading> want;
    for (const Heading& h : spec.outline) {
      want.push_back({h.level, PlainPhrase(h.text)});
    }
    if (outline != want) {
      r.outline_ok = false;
      r.failures.push_back("heading outline");
      r.notes.push_back("outline expected: " + OutlineString(want));
      r.notes.push_back("outline actual:   " + OutlineString(outline));
    }
  }

  const TableStats tables = TablesOf(shape);
  r.tables = tables.tables;
  if (spec.tables.has_value() && *spec.tables != r.tables) {
    r.failures.push_back("table count");
    r.notes.push_back("tables expected " + std::to_string(*spec.tables) +
                      ", got " + std::to_string(r.tables));
  }
  r.malformed_table_rows = tables.malformed;
  if (tables.malformed > 0) {
    r.failures.push_back("malformed table");
    r.notes.push_back("table rows with a different cell count: " +
                      std::to_string(tables.malformed));
  }
  r.code_fences = shape.fences;
  if (spec.code_fences.has_value() && *spec.code_fences != r.code_fences) {
    r.failures.push_back("code fence count");
    r.notes.push_back("code fences expected " +
                      std::to_string(*spec.code_fences) + ", got " +
                      std::to_string(r.code_fences));
  }
  r.list_items = ListItemsOf(shape);
  if (spec.list_items.has_value() && *spec.list_items != r.list_items) {
    r.failures.push_back("list item count");
    r.notes.push_back("list items expected " +
                      std::to_string(*spec.list_items) + ", got " +
                      std::to_string(r.list_items));
  }

  CheckField("title", spec.title, fm, &r);
  CheckField("description", spec.description, fm, &r);
  CheckField("date", spec.date, fm, &r);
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

std::map<std::string, std::string> ParseExpectedFailures(std::string_view text,
                                                         std::string* error) {
  std::map<std::string, std::string> out;
  for (std::string_view raw : SplitLines(text)) {
    std::string_view line = TrimView(raw);
    if (line.empty() || line.front() == '#') continue;
    const std::size_t colon = line.find(':');
    const std::string reason(colon == std::string_view::npos
                                 ? std::string_view()
                                 : TrimView(line.substr(colon + 1)));
    if (colon == std::string_view::npos || reason.empty()) {
      *error = "expected_failures.txt: every line is '<fixture>: <reason>': " +
               std::string(line);
      return {};
    }
    out[std::string(TrimView(line.substr(0, colon)))] = reason;
  }
  return out;
}

struct Aggregate {
  int fixtures = 0;
  int include_total = 0;
  int include_found = 0;
  long body_words = 0;
  long leaked_words = 0;
  int hidden_leaks = 0;
  int outline_mismatches = 0;
  int table_losses = 0;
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
  double Recall() const {
    return include_total == 0 ? 1.0
                              : static_cast<double>(include_found) /
                                    static_cast<double>(include_total);
  }
  double Boilerplate() const {
    return body_words == 0 ? 0.0
                           : static_cast<double>(leaked_words) /
                                 static_cast<double>(body_words);
  }
  std::string Summary(std::string_view label) const {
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

class MarkdownCorpusTest : public testing::Test {
 protected:
  void SetUp() override { HtmlKeywords::Init(); }
};

TEST_F(MarkdownCorpusTest, CorpusMeetsTheBar) {
  const std::filesystem::path dir{std::string(kCorpusDir)};
  ASSERT_TRUE(std::filesystem::is_directory(dir))
      << "corpus directory missing: " << dir;

  const char* regen_env = std::getenv(std::string(kRegenerateVar).c_str());
  const bool regenerate = regen_env != nullptr && std::string(regen_env) == "1";
  std::filesystem::path write_dir = dir;
  if (regenerate) {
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
  const std::map<std::string, std::string> expected_failures =
      ParseExpectedFailures(*xf_text, &xf_error);
  ASSERT_TRUE(xf_error.empty()) << xf_error;

  std::vector<std::string> names;
  for (const auto& entry : std::filesystem::directory_iterator(dir)) {
    const std::string file = entry.path().filename().string();
    if (file.ends_with(".html")) {
      names.push_back(file.substr(0, file.size() - 5));
    }
  }
  std::sort(names.begin(), names.end());
  ASSERT_FALSE(names.empty()) << "no fixtures in " << dir;

  for (const auto& [name, reason] : expected_failures) {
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

    const bool listed = expected_failures.count(name) > 0;
    const bool fails = !r.failures.empty();
    all.Add(r, spec);
    if (!listed) gated.Add(r, spec);

    std::string failures;
    for (const std::string& f : r.failures) {
      if (!failures.empty()) failures += ", ";
      failures += f;
    }
    const double byte_red = r.kept ? 1.0 - static_cast<double>(r.md_bytes) /
                                               static_cast<double>(r.html_bytes)
                                   : 0.0;
    const double tok_red = r.kept && r.html_tokens > 0
                               ? 1.0 - static_cast<double>(r.md_tokens) /
                                           static_cast<double>(r.html_tokens)
                               : 0.0;
    table << name << '\t' << r.category << '\t'
          << (fails ? (listed ? "XFAIL" : "FAIL") : (listed ? "XPASS" : "PASS"))
          << '\t' << (r.kept ? "kept" : "withheld") << '\t'
          << Percent(r.Recall()) << '\t' << Percent(r.BoilerplateShare())
          << '\t' << r.hidden_leaks << '\t'
          << (r.outline_ok ? "ok" : "mismatch") << '\t' << r.tables << '\t'
          << r.code_fences << '\t' << r.list_items << '\t' << r.html_bytes
          << '\t' << r.md_bytes << '\t' << Percent(byte_red) << '\t'
          << Percent(tok_red) << '\t' << (failures.empty() ? "-" : failures)
          << '\n';

    std::string detail;
    for (const std::string& n : r.notes) detail += "\n    " + n;
    if (fails && !listed) {
      ADD_FAILURE() << name << " misses the GA bar (" << failures << ")"
                    << detail << "\nFix the extractor, or list the fixture in "
                    << kExpectedFailuresFile << " with a one-line reason.";
    } else if (!fails && listed) {
      ADD_FAILURE() << name << " now meets the bar: remove it from "
                    << kExpectedFailuresFile;
    } else if (fails) {
      std::printf("XFAIL %s (%s): %s%s\n", name.c_str(), failures.c_str(),
                  expected_failures.at(name).c_str(), detail.c_str());
    }
  }

  std::printf("\n%s", table.str().c_str());
  std::printf("\n%s\n%s\n", all.Summary("ALL").c_str(),
              gated.Summary("GATED (not in expected_failures.txt)").c_str());
  if (!outputs.empty()) {
    WriteFile(outputs / "metrics.tsv", table.str());
  }

  // The bar, in aggregate, over the fixtures not listed as known failures.
  EXPECT_GE(gated.Recall(), kMinRecall) << gated.Summary("GATED");
  EXPECT_LE(gated.Boilerplate(), kMaxBoilerplateShare)
      << gated.Summary("GATED");
  EXPECT_EQ(gated.hidden_leaks, 0) << gated.Summary("GATED");
  EXPECT_EQ(gated.outline_mismatches, 0) << gated.Summary("GATED");
  EXPECT_EQ(gated.table_losses, 0) << gated.Summary("GATED");
}

}  // namespace
}  // namespace net_instaweb
