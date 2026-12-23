// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#include "src/worker/setting_value.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <ostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace pagespeed {
namespace {

constexpr std::string_view kSpace = " \t\r\n\f\v";

std::string_view TrimEnd(std::string_view text) {
  const size_t last = text.find_last_not_of(kSpace);
  return last == std::string_view::npos ? std::string_view()
                                        : text.substr(0, last + 1);
}

char Lower(char c) {
  return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

// The number of bytes `suffix` multiplies by, or 0 when it is not a unit.
uint64_t UnitFactor(std::string_view suffix) {
  if (suffix.empty()) return 1;
  uint64_t factor = 0;
  switch (Lower(suffix[0])) {
    case 'b':
      return suffix.size() == 1 ? 1 : 0;
    case 'k':
      factor = uint64_t{1} << 10;
      break;
    case 'm':
      factor = uint64_t{1} << 20;
      break;
    case 'g':
      factor = uint64_t{1} << 30;
      break;
    default:
      return 0;
  }
  suffix.remove_prefix(1);
  if (!suffix.empty() && Lower(suffix[0]) == 'i') {
    suffix.remove_prefix(1);
  }
  if (!suffix.empty() && Lower(suffix[0]) == 'b') suffix.remove_prefix(1);
  return suffix.empty() ? factor : 0;
}

struct ScannedSize {
  bool has_number = false;
  bool negative = false;
  bool overflow = false;
  bool unit_known = false;  // false: `number` counts bytes
  std::string_view digits;
  uint64_t bytes = 0;
};

ScannedSize ScanSize(std::string_view text) {
  ScannedSize out;
  text = TrimEnd(text);
  text.remove_prefix(std::min(text.find_first_not_of(kSpace), text.size()));
  if (!text.empty() && (text[0] == '-' || text[0] == '+')) {
    out.negative = text[0] == '-';
    text.remove_prefix(1);
  }
  size_t end = 0;
  while (end < text.size() && text[end] >= '0' && text[end] <= '9') {
    const uint64_t digit = static_cast<uint64_t>(text[end] - '0');
    if (out.bytes > (kNoSizeLimit - digit) / 10) out.overflow = true;
    out.bytes = out.bytes * 10 + digit;
    ++end;
  }
  out.has_number = end > 0;
  out.digits = text.substr(0, end);
  const uint64_t factor = UnitFactor(text.substr(end));
  out.unit_known = factor != 0;
  if (factor > 1) {
    if (out.bytes > kNoSizeLimit / factor) out.overflow = true;
    out.bytes *= factor;
  }
  return out;
}

std::string Quoted(const char* name, const std::string& text) {
  return std::string(name) + " \"" + text + "\"";
}

void WarnTextIgnored(const char* name, const std::string& text, size_t used,
                     const std::string& value, std::ostream& log) {
  if (TrimEnd(std::string_view(text).substr(used)).empty()) return;
  log << "Warning: " << Quoted(name, text)
      << ": the text after the number is ignored; using " << value << "\n";
}

}  // namespace

std::optional<uint64_t> ParseSize(std::string_view text) {
  if (text.empty() || text[0] < '0' || text[0] > '9' ||
      kSpace.find(text.back()) != std::string_view::npos) {
    return std::nullopt;
  }
  const ScannedSize size = ScanSize(text);
  if (size.overflow || !size.unit_known) return std::nullopt;
  return size.bytes;
}

uint64_t ReadSize(const SizeSetting& setting, const std::string& text,
                  std::ostream& log) {
  const ScannedSize size = ScanSize(text);
  if (!size.has_number) {
    throw SettingError(Quoted(setting.name, text) + " is not a size; write " +
                       std::string(kSizeSyntax));
  }
  uint64_t value = size.bytes;
  std::string problem;
  if (!size.unit_known) {
    problem = "the text after " + std::string(size.digits) + " is not a unit";
  }
  if (size.negative || size.overflow) {
    if (problem.empty()) problem = "the value is out of range";
    value = setting.fallback;
  } else if (value != 0 && value < setting.unusable_below) {
    if (problem.empty()) problem = "the value is too small to work";
    value = value < setting.raise_from ? setting.fallback : setting.raise_to;
  } else if (value != 0 && value < setting.warn_below && problem.empty()) {
    problem = "the value is very small";
  }
  if (!problem.empty()) {
    log << "Warning: " << Quoted(setting.name, text) << ": " << problem
        << "; using ";
    if (value == kNoSizeLimit) {
      log << "no limit";
    } else {
      log << value << " bytes";
    }
    log << ". Write " << kSizeSyntax << ".\n";
  }
  return value;
}

int64_t ReadInteger(const char* name, const std::string& text, int64_t min,
                    int64_t max, std::ostream& log) {
  size_t used = 0;
  long long value = 0;  // NOLINT(google-runtime-int) -- std::stoll's type
  bool in_range = true;
  try {
    value = std::stoll(text, &used);
  } catch (const std::out_of_range&) {
    in_range = false;
  } catch (const std::invalid_argument&) {
    throw SettingError(Quoted(name, text) + " is not a number");
  }
  if (!in_range || value < min || value > max) {
    throw SettingError(Quoted(name, text) + " is out of range");
  }
  WarnTextIgnored(name, text, used, std::to_string(value), log);
  return value;
}

int ReadInt(const char* name, const std::string& text, std::ostream& log) {
  return static_cast<int>(ReadInteger(name, text,
                                      std::numeric_limits<int>::min(),
                                      std::numeric_limits<int>::max(), log));
}

int ReadClampedInt(const char* name, const std::string& text, int min, int max,
                   std::ostream& log) {
  const int value = ReadInt(name, text, log);
  const int used = std::clamp(value, min, max);
  if (used != value) {
    log << "Warning: " << Quoted(name, text) << ": the value is not in " << min
        << "-" << max << "; using " << used << "\n";
  }
  return used;
}

float ReadFloat(const char* name, const std::string& text, std::ostream& log) {
  size_t used = 0;
  float value = 0;
  try {
    value = std::stof(text, &used);
  } catch (const std::out_of_range&) {
    throw SettingError(Quoted(name, text) + " is out of range");
  } catch (const std::invalid_argument&) {
    throw SettingError(Quoted(name, text) + " is not a number");
  }
  WarnTextIgnored(name, text, used, text.substr(0, used), log);
  return value;
}

}  // namespace pagespeed
