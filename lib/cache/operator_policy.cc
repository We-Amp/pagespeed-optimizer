// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

#include "lib/cache/operator_policy.h"

#include <array>
#include <optional>
#include <vector>

#include "absl/strings/ascii.h"
#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/str_join.h"
#include "absl/strings/str_split.h"

namespace pagespeed {

namespace {

constexpr std::string_view kNone = "none";
constexpr std::string_view kAll = "all";

constexpr std::array<std::string_view, 4> kPurgeWords = {"method", "console",
                                                         "api", "whole"};
constexpr std::array<std::string_view, 3> kDirectiveWords = {
    "reload-html", "reload-files", "no-transform"};

uint32_t AllBits(KeywordList list) { return (1U << list.size()) - 1; }

std::optional<uint32_t> BitOf(std::string_view word, KeywordList list) {
  for (size_t i = 0; i < list.size(); ++i) {
    if (absl::EqualsIgnoreCase(word, list[i])) return 1U << i;
  }
  return std::nullopt;
}

// Splits on the commas outside a quoted string (RFC 9110 5.6.4).  An
// unterminated quote swallows the rest of the field into one member.
std::vector<std::string_view> SplitOutsideQuotes(std::string_view field) {
  std::vector<std::string_view> members;
  size_t start = 0;
  bool in_quotes = false;
  for (size_t i = 0; i < field.size(); ++i) {
    if (field[i] == '"') {
      in_quotes = !in_quotes;
    } else if (field[i] == ',' && !in_quotes) {
      members.push_back(field.substr(start, i - start));
      start = i + 1;
    }
  }
  members.push_back(field.substr(start));
  return members;
}

// A directive's argument with one pair of surrounding quotes removed (RFC
// 9111 5.2 asks recipients to accept the token and the quoted-string form).
std::string_view DirectiveArgument(std::string_view argument) {
  argument = absl::StripAsciiWhitespace(argument);
  if (argument.size() >= 2 && argument.front() == '"' &&
      argument.back() == '"') {
    argument = argument.substr(1, argument.size() - 2);
  }
  return argument;
}

struct Parsed {
  bool reload = false;
  bool age_limit = false;
  bool no_transform = false;
  bool no_store = false;
};

Parsed Parse(std::string_view cache_control, std::string_view pragma) {
  Parsed parsed;
  if (absl::StripAsciiWhitespace(cache_control).empty()) {
    for (std::string_view member : SplitOutsideQuotes(pragma)) {
      if (absl::EqualsIgnoreCase(absl::StripAsciiWhitespace(member),
                                 "no-cache")) {
        parsed.reload = true;
      }
    }
    return parsed;
  }
  // A Cache-Control field is present, so Pragma is ignored (RFC 9111 5.4).
  for (std::string_view member : SplitOutsideQuotes(cache_control)) {
    const size_t equals = member.find('=');
    const std::string_view name =
        absl::StripAsciiWhitespace(member.substr(0, equals));
    if (absl::EqualsIgnoreCase(name, "no-cache")) {
      parsed.reload = true;
    } else if (absl::EqualsIgnoreCase(name, "no-transform")) {
      parsed.no_transform = true;
    } else if (absl::EqualsIgnoreCase(name, "no-store")) {
      parsed.no_store = true;
    } else if (absl::EqualsIgnoreCase(name, "min-fresh")) {
      parsed.age_limit = true;
    } else if (absl::EqualsIgnoreCase(name, "max-age")) {
      parsed.age_limit = true;
      if (equals != std::string_view::npos) {
        const std::string_view argument =
            DirectiveArgument(member.substr(equals + 1));
        if (!argument.empty() &&
            argument.find_first_not_of('0') == std::string_view::npos) {
          parsed.reload = true;
        }
      }
    }
  }
  return parsed;
}

}  // namespace

bool ParseKeywordMask(std::string_view value, KeywordList list, uint32_t* mask,
                      std::string* error) {
  const std::vector<std::string_view> words = absl::StrSplit(value, ',');
  uint32_t parsed = 0;
  for (std::string_view word : words) {
    word = absl::StripAsciiWhitespace(word);
    const bool none = absl::EqualsIgnoreCase(word, kNone);
    if (none || absl::EqualsIgnoreCase(word, kAll)) {
      if (words.size() != 1) {
        *error =
            absl::StrCat("'", word, "' cannot be combined with other words");
        return false;
      }
      *mask = none ? 0 : AllBits(list);
      return true;
    }
    const std::optional<uint32_t> bit = BitOf(word, list);
    if (!bit.has_value()) {
      *error = absl::StrCat("unknown word '", word,
                            "'; use none, all, or a list of ",
                            absl::StrJoin(list, ","));
      return false;
    }
    parsed |= *bit;
  }
  *mask = parsed;
  return true;
}

std::string KeywordMaskToString(uint32_t mask, KeywordList list) {
  if (mask == 0) return std::string(kNone);
  if (mask == AllBits(list)) return std::string(kAll);
  std::string out;
  for (size_t i = 0; i < list.size(); ++i) {
    if ((mask & (1U << i)) != 0) {
      absl::StrAppend(&out, out.empty() ? "" : ",", list[i]);
    }
  }
  return out;
}

KeywordList BlockPurgesKeywords() { return kPurgeWords; }

ApiPurgeVerdict DecideApiPurge(uint32_t blocked, bool whole) {
  if (whole && (blocked & kBlockPurgeWhole) != 0) {
    return ApiPurgeVerdict::kBlockedWhole;
  }
  return (blocked & kBlockPurgeApi) != 0 ? ApiPurgeVerdict::kBlockedApi
                                         : ApiPurgeVerdict::kAllowed;
}

std::string_view ApiPurgeVerdictName(ApiPurgeVerdict verdict) {
  switch (verdict) {
    case ApiPurgeVerdict::kAllowed:
      return "allowed";
    case ApiPurgeVerdict::kBlockedApi:
      return "api";
    case ApiPurgeVerdict::kBlockedWhole:
      break;
  }
  return "whole";
}

KeywordList ClientDirectiveKeywords() { return kDirectiveWords; }

ClientDirectiveVerdict DecideClientDirectives(const ClientDirectiveFacts& facts,
                                              uint32_t ignored) {
  const Parsed parsed = Parse(facts.cache_control, facts.pragma);
  const bool ignore_reload =
      (ignored & (facts.is_html ? kIgnoreReloadHtml : kIgnoreReloadFiles)) != 0;
  const bool ignore_no_transform = (ignored & kIgnoreNoTransform) != 0;
  // An age limit counts for pages only, so only there can it be ignored.
  const bool asks = parsed.reload || (facts.is_html && parsed.age_limit);
  ClientDirectiveVerdict verdict;
  verdict.reload = parsed.reload && !ignore_reload;
  verdict.reload_ignored = asks && ignore_reload;
  verdict.no_transform = parsed.no_transform && !ignore_no_transform;
  verdict.no_transform_ignored = parsed.no_transform && ignore_no_transform;
  verdict.no_store = parsed.no_store;
  return verdict;
}

uint32_t ResolveIgnoredClientDirectives(const ClientDirectiveLevel& level,
                                        uint32_t inherited) {
  if (level.list != ClientDirectiveLevel::kUnset) {
    return static_cast<uint32_t>(level.list);
  }
  const auto apply = [&inherited](int64_t honour, uint32_t bit) {
    if (honour == ClientDirectiveLevel::kUnset) return;
    inherited = honour != 0 ? inherited & ~bit : inherited | bit;
  };
  apply(level.honour_reload_html, kIgnoreReloadHtml);
  apply(level.honour_reload_files, kIgnoreReloadFiles);
  return inherited;
}

}  // namespace pagespeed
