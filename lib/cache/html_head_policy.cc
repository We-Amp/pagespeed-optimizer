// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

#include "lib/cache/html_head_policy.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include "lib/cache/headers_sidecar.h"

namespace pagespeed {

namespace {

constexpr size_t kNpos = std::string_view::npos;

char Lower(char c) {
  return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

bool IsAlpha(char c) {
  const char l = Lower(c);
  return l >= 'a' && l <= 'z';
}

// The HTML standard's ASCII whitespace.
bool IsSpace(char c) {
  return c == ' ' || c == '\t' || c == '\n' || c == '\f' || c == '\r';
}

bool EndsTagName(char c) { return IsSpace(c) || c == '/' || c == '>'; }

bool EqualsIgnoreCase(std::string_view a, std::string_view b) {
  return a.size() == b.size() &&
         std::equal(a.begin(), a.end(), b.begin(),
                    [](char x, char y) { return Lower(x) == Lower(y); });
}

template <size_t N>
bool IsOneOf(std::string_view name,
             const std::array<std::string_view, N>& names) {
  return std::any_of(names.begin(), names.end(), [name](std::string_view n) {
    return EqualsIgnoreCase(name, n);
  });
}

// Start tags that leave the parser in the head.
constexpr std::array<std::string_view, 7> kHeadTags = {
    "html", "head", "base", "basefont", "bgsound", "link", "meta"};
// Elements whose content is text up to their end tag.  The first three can
// stand in a head, the others only in a <template>.
constexpr std::array<std::string_view, 3> kHeadTextTags = {"title", "style",
                                                           "noframes"};
constexpr std::array<std::string_view, 4> kTemplateTextTags = {
    "textarea", "iframe", "noembed", "xmp"};

struct Reference {
  size_t length = 0;  // 0: not a numeric character reference
  uint32_t code = 0;
};

// The numeric character reference at the start of `s`.  The final semicolon is
// optional, as for a browser.  No named reference stands for a letter or for
// "-", so a policy cannot be written with those.
Reference NumericReference(std::string_view s) {
  if (s.size() < 3 || s[0] != '&' || s[1] != '#') return {};
  const bool hex = Lower(s[2]) == 'x';
  size_t i = hex ? 3 : 2;
  const size_t digits = i;
  uint32_t code = 0;
  for (; i < s.size(); ++i) {
    const char c = Lower(s[i]);
    uint32_t digit = 0;
    if (c >= '0' && c <= '9') {
      digit = static_cast<uint32_t>(c - '0');
    } else if (hex && c >= 'a' && c <= 'f') {
      digit = static_cast<uint32_t>(c - 'a') + 10;
    } else {
      break;
    }
    code = std::min<uint32_t>(code * (hex ? 16 : 10) + digit, 0x110000);
  }
  if (i == digits) return {};
  if (i < s.size() && s[i] == ';') ++i;
  return {i, code};
}

// `value` with its numeric references replaced; a character outside ASCII
// becomes "?", which matches nothing looked for here.
std::string DecodeNumericReferences(std::string_view value) {
  std::string out;
  out.reserve(value.size());
  for (size_t i = 0; i < value.size();) {
    const Reference ref = NumericReference(value.substr(i));
    if (ref.length == 0) {
      out.push_back(value[i++]);
    } else {
      out.push_back(ref.code < 0x80 ? static_cast<char>(ref.code) : '?');
      i += ref.length;
    }
  }
  return out;
}

struct Tag {
  std::string_view name;
  std::optional<std::string_view> http_equiv;
  std::optional<std::string_view> content;
  size_t end = kNpos;  // just after the ">"; kNpos when the tag is not closed
};

// The tag whose name starts at `i`, read as the HTML tokenizer reads it: a
// quote opens a value only straight after "=".  Of a repeated attribute the
// first one counts.
Tag ReadTag(std::string_view s, size_t i) {
  Tag tag;
  const size_t n = s.size();
  const size_t name = i;
  while (i < n && !EndsTagName(s[i])) ++i;
  tag.name = s.substr(name, i - name);
  while (true) {
    while (i < n && (IsSpace(s[i]) || s[i] == '/')) ++i;
    if (i >= n) return tag;
    if (s[i] == '>') {
      tag.end = i + 1;
      return tag;
    }
    const size_t attr_start = i++;  // a leading "=" belongs to the name
    while (i < n && !EndsTagName(s[i]) && s[i] != '=') ++i;
    const std::string_view attr = s.substr(attr_start, i - attr_start);
    while (i < n && IsSpace(s[i])) ++i;
    std::string_view value;
    if (i < n && s[i] == '=') {
      ++i;
      while (i < n && IsSpace(s[i])) ++i;
      if (i < n && (s[i] == '"' || s[i] == '\'')) {
        const size_t close = s.find(s[i], i + 1);
        if (close == kNpos) return tag;
        value = s.substr(i + 1, close - i - 1);
        i = close + 1;
      } else {
        const size_t value_start = i;
        while (i < n && !IsSpace(s[i]) && s[i] != '>') ++i;
        value = s.substr(value_start, i - value_start);
      }
    }
    if (EqualsIgnoreCase(attr, "http-equiv")) {
      if (!tag.http_equiv.has_value()) tag.http_equiv = value;
    } else if (EqualsIgnoreCase(attr, "content")) {
      if (!tag.content.has_value()) tag.content = value;
    }
  }
}

bool IsNoncePolicy(const Tag& tag) {
  if (!EqualsIgnoreCase(tag.name, "meta") || !tag.http_equiv.has_value() ||
      !tag.content.has_value()) {
    return false;
  }
  return EqualsIgnoreCase(DecodeNumericReferences(*tag.http_equiv),
                          "content-security-policy") &&
         CspCarriesNonce(DecodeNumericReferences(*tag.content));
}

// True when `s` has `prefix` ("<script", "</style") at `i`, with a character
// after it that ends a tag name.
bool HasTagAt(std::string_view s, size_t i, std::string_view open,
              std::string_view name) {
  const size_t after = i + open.size() + name.size();
  return after < s.size() && s.substr(i, open.size()) == open &&
         EqualsIgnoreCase(s.substr(i + open.size(), name.size()), name) &&
         EndsTagName(s[after]);
}

// Where the end tag of the text element `name` starts, from `i` on.
size_t FindTextEnd(std::string_view s, size_t i, std::string_view name) {
  while ((i = s.find("</", i)) != kNpos && !HasTagAt(s, i, "</", name)) ++i;
  return i;
}

// The same for a script.  In a script, "<!--" starts a part in which a
// "<script" is matched with its own "</script" up to the closing "-->".
size_t FindScriptEnd(std::string_view s, size_t i) {
  enum class State : std::uint8_t {
    kText,
    kEscaped,
    kNested
  } state = State::kText;
  while ((i = s.find_first_of("<-", i)) != kNpos) {
    if (state != State::kText && s.substr(i, 3) == "-->") {
      state = State::kText;
      i += 3;
    } else if (state == State::kText && s.substr(i, 4) == "<!--") {
      state = State::kEscaped;
      i += 2;  // the dashes may also be those of the "-->"
    } else if (HasTagAt(s, i, "</", "script")) {
      if (state != State::kNested) return i;
      state = State::kEscaped;
      i += 8;
    } else if (state == State::kEscaped && HasTagAt(s, i, "<", "script")) {
      state = State::kNested;
      i += 7;
    } else {
      ++i;
    }
  }
  return kNpos;
}

// The end of the comment whose "<!--" is at `i`.
size_t FindCommentEnd(std::string_view s, size_t i) {
  i += 4;
  if (s.substr(i, 1) == ">") return i + 1;
  if (s.substr(i, 2) == "->") return i + 2;
  while ((i = s.find("--", i)) != kNpos) {
    if (s.substr(i + 2, 1) == ">") return i + 3;
    if (s.substr(i + 2, 2) == "!>") return i + 4;
    ++i;
  }
  return kNpos;
}

// A <noscript> in a head is plain text to a browser that runs scripts and
// markup to one that does not, so every <meta in it counts.
bool NoscriptHasNoncePolicy(std::string_view text) {
  size_t i = 0;
  while ((i = text.find('<', i)) != kNpos) {
    if (!HasTagAt(text, i, "<", "meta")) {
      ++i;
      continue;
    }
    const Tag tag = ReadTag(text, i + 1);
    if (tag.end == kNpos) return false;
    if (IsNoncePolicy(tag)) return true;
    i = tag.end;
  }
  return false;
}

// Length of a character reference for whitespace at the start of `s`, or 0.
size_t WhitespaceReference(std::string_view s) {
  for (std::string_view name : {"&Tab;", "&NewLine;"}) {
    if (s.substr(0, name.size()) == name) return name.size();
  }
  const Reference ref = NumericReference(s);
  return ref.code < 0x80 && IsSpace(static_cast<char>(ref.code)) ? ref.length
                                                                 : 0;
}

HeadPolicyVerdict Scan(std::string_view s, bool complete) {
  // At the end of the page everything still open is text without effect.  At
  // the end of what was handed in, nothing is known.
  const HeadPolicyVerdict at_end =
      complete ? HeadPolicyVerdict::kNone : HeadPolicyVerdict::kHeadUnread;
  const size_t n = s.size();
  if (!complete && n < 3) return at_end;  // may be a cut byte order mark
  size_t templates = 0;  // open <template> elements: nothing in one ends a head
  size_t i = s.substr(0, 3) == "\xEF\xBB\xBF" ? 3 : 0;
  while (i < n) {
    if (s[i] != '<') {
      if (templates > 0) {
        i = std::min(s.find('<', i), n);
      } else if (IsSpace(s[i])) {
        ++i;
      } else if (const size_t length = WhitespaceReference(s.substr(i));
                 length > 0) {
        i += length;
      } else {
        // Text ends the head, unless a reference was cut off.
        const bool cut =
            s[i] == '&' && s.find_first_of("<; \t\n\f\r", i) == kNpos;
        return cut ? at_end : HeadPolicyVerdict::kNone;
      }
      continue;
    }
    if (i + 1 >= n) return at_end;
    const char next = s[i + 1];
    if (next == '!' || next == '?' ||
        (next == '/' && i + 2 < n && !IsAlpha(s[i + 2]))) {
      if (!complete && n - i < 4) return at_end;  // may be a cut "<!--"
      if (s.substr(i, 4) == "<!--") {
        i = FindCommentEnd(s, i);
      } else {
        i = s.find('>', i + 2);
        if (i != kNpos) ++i;
      }
      if (i == kNpos) return at_end;
      continue;
    }
    if (next == '/') {
      if (i + 2 >= n) return at_end;
      const Tag tag = ReadTag(s, i + 2);
      if (tag.end == kNpos) return at_end;
      if (templates > 0) {
        if (EqualsIgnoreCase(tag.name, "template")) --templates;
      } else if (EqualsIgnoreCase(tag.name, "body") ||
                 EqualsIgnoreCase(tag.name, "html") ||
                 EqualsIgnoreCase(tag.name, "br")) {
        return HeadPolicyVerdict::kNone;
      }
      i = tag.end;
      continue;
    }
    if (!IsAlpha(next)) {
      if (templates == 0) return HeadPolicyVerdict::kNone;
      ++i;
      continue;
    }

    const Tag tag = ReadTag(s, i + 1);
    if (tag.end == kNpos) return at_end;
    if (IsNoncePolicy(tag)) return HeadPolicyVerdict::kNonceInMeta;
    i = tag.end;
    if (IsOneOf(tag.name, kHeadTags)) continue;
    if (EqualsIgnoreCase(tag.name, "template")) {
      ++templates;
    } else if (EqualsIgnoreCase(tag.name, "script")) {
      i = FindScriptEnd(s, i);
    } else if (EqualsIgnoreCase(tag.name, "noscript")) {
      const size_t end = FindTextEnd(s, i, tag.name);
      if (NoscriptHasNoncePolicy(s.substr(i, std::min(end, n) - i))) {
        return HeadPolicyVerdict::kNonceInMeta;
      }
      i = end;
    } else if (IsOneOf(tag.name, kHeadTextTags) ||
               (templates > 0 && IsOneOf(tag.name, kTemplateTextTags))) {
      i = FindTextEnd(s, i, tag.name);
    } else if (templates == 0) {
      return HeadPolicyVerdict::kNone;
    }
  }
  return at_end;
}

}  // namespace

std::string_view HeadPolicyVerdictName(HeadPolicyVerdict verdict) {
  switch (verdict) {
    case HeadPolicyVerdict::kNone:
      return "none";
    case HeadPolicyVerdict::kNonceInMeta:
      return "nonce_csp";
    case HeadPolicyVerdict::kHeadUnread:
      return "head_unread";
  }
  return "unknown";
}

HeadPolicyVerdict ClassifyHeadPolicy(std::string_view body_prefix,
                                     uint64_t body_bytes) {
  body_prefix = body_prefix.substr(0, kHeadPolicyScanBytes);
  const bool complete = body_prefix.size() >= body_bytes;
  // UTF-16, with or without a byte order mark: a page starts with ASCII, so
  // one byte of the first pair is zero.  Read the other half of each pair.
  if (body_prefix.size() >= 2) {
    size_t skip = 0;
    if (body_prefix.substr(0, 2) == "\xFE\xFF" ||
        body_prefix.substr(0, 2) == "\xFF\xFE") {
      skip = 2;
    }
    const std::string_view text = body_prefix.substr(skip);
    if (text.size() >= 2 && (text[0] == '\0') != (text[1] == '\0')) {
      std::string narrow;
      narrow.reserve(text.size() / 2);
      const size_t low = text[0] == '\0' ? 1 : 0;
      for (size_t i = 0; i + 1 < text.size(); i += 2) {
        narrow.push_back(text[i + 1 - low] == '\0' ? text[i + low] : '?');
      }
      return Scan(narrow, complete);
    }
  }
  return Scan(body_prefix, complete);
}

}  // namespace pagespeed
