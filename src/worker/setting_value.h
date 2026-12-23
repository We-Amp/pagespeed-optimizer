// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Reads the numbers and sizes on the worker's command line.
//
// A size is a whole number of bytes, or a whole number with K, M or G (1024
// based, upper or lower case, optionally followed by i, B or iB, no spaces).
// The form with i alone is how Kubernetes writes a size.
//
// Two rules: every message names the setting, and a value that a release
// before the units accepted never stops the worker.  So text after the number
// is ignored, as it always was, but with a warning that says which value is
// used; only a value without a number in it is an error.

#ifndef SRC_WORKER_SETTING_VALUE_H_
#define SRC_WORKER_SETTING_VALUE_H_

#include <cstdint>
#include <limits>
#include <optional>
#include <ostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace pagespeed {

// A value that cannot be used.  what() names the setting and the value.
class SettingError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// The part of every message that says how to write a size.
inline constexpr std::string_view kSizeSyntax =
    "a whole number of bytes, or a whole number with K, M or G, such as 512M";

inline constexpr uint64_t kNoSizeLimit = std::numeric_limits<uint64_t>::max();

// The smallest cache volume that opens.  Below it the volume has no room for
// its own directory.
inline constexpr uint64_t kSmallestCacheSize = 729152;

// A size meant as a small cache but below kSmallestCacheSize becomes the
// second value, which has room for entries too.  Below the first one the
// number is not taken for a size at all ("2T" is read as 2).
inline constexpr uint64_t kRaiseCacheSizeFrom = uint64_t{512} * 1024;
inline constexpr uint64_t kRaisedCacheSize = uint64_t{1024} * 1024;

// The size `text` states, or nothing when it is not exactly a size.
std::optional<uint64_t> ParseSize(std::string_view text);

struct SizeSetting {
  const char* name;
  // Used instead of a value that is negative, too large for 64 bits, or below
  // `unusable_below`.
  uint64_t fallback = kNoSizeLimit;
  uint64_t unusable_below = 0;
  // A value below `unusable_below` but not below `raise_from` becomes
  // `raise_to` instead.
  uint64_t raise_from = kNoSizeLimit;
  uint64_t raise_to = 0;
  // A value below this is used, with a warning.  0 itself is never "small":
  // it has a meaning of its own for each setting.
  uint64_t warn_below = 0;
};

// Reads a size.  Writes at most one warning line to `log`; throws SettingError
// when `text` does not start with a number.
uint64_t ReadSize(const SizeSetting& setting, const std::string& text,
                  std::ostream& log);

// Reads an integer.  Text after it is ignored with a warning.  Throws
// SettingError when `text` does not start with a number, or when the number is
// not in [min, max].
int64_t ReadInteger(const char* name, const std::string& text, int64_t min,
                    int64_t max, std::ostream& log);

// ReadInteger for the range of int.
int ReadInt(const char* name, const std::string& text, std::ostream& log);

// ReadInt, then the nearest value in [min, max], with a warning when that is
// another one.
int ReadClampedInt(const char* name, const std::string& text, int min, int max,
                   std::ostream& log);

// Reads a decimal number.  Text after it is ignored with a warning.  Throws
// SettingError when `text` does not start with one or it does not fit.
float ReadFloat(const char* name, const std::string& text, std::ostream& log);

}  // namespace pagespeed

#endif  // SRC_WORKER_SETTING_VALUE_H_
