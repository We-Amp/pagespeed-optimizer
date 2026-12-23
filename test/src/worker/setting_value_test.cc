// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Tests for reading numbers and sizes (src/worker/setting_value.h): units,
// what a value that is not quite right becomes, and that every message names
// the setting and the value in use.

#include "src/worker/setting_value.h"

#include <cstdint>
#include <optional>
#include <sstream>
#include <string>

#include "gtest/gtest.h"
#include "lib/cache/cache.h"
#include "test/test_util/temp_dir.h"

namespace pagespeed {
namespace {

constexpr uint64_t kKiB = 1024;
constexpr uint64_t kMiB = 1024 * kKiB;
constexpr uint64_t kGiB = 1024 * kMiB;

// As main.cc reads --cache-size, with a recognisable fallback.
constexpr SizeSetting kCache{.name = "--cache-size (CACHE_SIZE)",
                             .fallback = 7 * kGiB,
                             .unusable_below = kSmallestCacheSize,
                             .raise_from = kRaiseCacheSizeFrom,
                             .raise_to = kRaisedCacheSize,
                             .warn_below = 8 * kMiB};
constexpr SizeSetting kLimit{.name = "--max-html-size", .warn_below = kKiB};

TEST(SettingValueTest, SizeUnits) {
  struct Case {
    const char* text;
    uint64_t bytes;
  };
  for (const Case& c : {
           Case{"536870912", 536870912},
           Case{"536870912B", 536870912},
           Case{"2G", 2 * kGiB},
           Case{"2g", 2 * kGiB},
           Case{"2GB", 2 * kGiB},
           Case{"2GiB", 2 * kGiB},
           Case{"2gib", 2 * kGiB},
           Case{"512M", 512 * kMiB},
           Case{"512mb", 512 * kMiB},
           Case{"512MiB", 512 * kMiB},
           Case{"65536K", 64 * kMiB},
           Case{"65536KiB", 64 * kMiB},
           // As Kubernetes writes a quantity.
           Case{"512Mi", 512 * kMiB},
           Case{"2Gi", 2 * kGiB},
           Case{"2gi", 2 * kGiB},
           Case{"65536Ki", 64 * kMiB},
       }) {
    std::ostringstream log;
    EXPECT_EQ(ReadSize(kCache, c.text, log), c.bytes) << c.text;
    EXPECT_EQ(log.str(), "") << c.text;
    EXPECT_EQ(ParseSize(c.text), std::optional<uint64_t>(c.bytes)) << c.text;
  }
}

// An environment file can leave a line end behind the value.
TEST(SettingValueTest, SurroundingSpaceIsNoPartOfASize) {
  std::ostringstream log;
  EXPECT_EQ(ReadSize(kCache, " 2G\r\n", log), 2 * kGiB);
  EXPECT_EQ(log.str(), "");
}

TEST(SettingValueTest, TextThatIsNoUnitIsIgnoredWithAWarning) {
  for (const char* text : {"1073741824 bytes", "1073741824i", "1073741824T",
                           "1073741824 G", "1073741824MBs"}) {
    std::ostringstream log;
    EXPECT_EQ(ReadSize(kCache, text, log), kGiB) << text;
    EXPECT_NE(log.str().find("--cache-size (CACHE_SIZE) \"" +
                             std::string(text) + "\""),
              std::string::npos)
        << log.str();
    EXPECT_NE(log.str().find("using 1073741824 bytes"), std::string::npos)
        << log.str();
    EXPECT_EQ(ParseSize(text), std::nullopt) << text;
  }
}

// None of these can hold a cache.  They used to start the worker without one.
TEST(SettingValueTest, ACacheSizeThatCannotWorkIsReplaced) {
  for (const char* text :
       {"2", "512", "2T", "1.5G", "4.294967296e+09", "64K", "-1", "-2G",
        "99999999999999999999", "99999999999G"}) {
    std::ostringstream log;
    EXPECT_EQ(ReadSize(kCache, text, log), 7 * kGiB) << text;
    EXPECT_NE(log.str().find("using 7516192768 bytes"), std::string::npos)
        << log.str();
    EXPECT_EQ(log.str().find('\n'), log.str().size() - 1) << "one line";
  }
}

TEST(SettingValueTest, ASmallSizeIsUsedWithAWarning) {
  std::ostringstream log;
  EXPECT_EQ(ReadSize(kCache, "1M", log), kMiB);
  EXPECT_NE(log.str().find("very small; using 1048576 bytes"),
            std::string::npos)
      << log.str();
  std::ostringstream limit_log;
  EXPECT_EQ(ReadSize(kLimit, "5T", limit_log), 5U);
  EXPECT_NE(limit_log.str().find("--max-html-size \"5T\""), std::string::npos)
      << limit_log.str();
  EXPECT_NE(limit_log.str().find("using 5 bytes"), std::string::npos)
      << limit_log.str();
}

TEST(SettingValueTest, ZeroIsLeftToTheCaller) {
  for (const char* text : {"0", "0G"}) {
    std::ostringstream log;
    EXPECT_EQ(ReadSize(kCache, text, log), 0U) << text;
    EXPECT_EQ(log.str(), "") << text;
  }
}

// "-1" has always lifted a limit.
TEST(SettingValueTest, ANegativeLimitIsNoLimit) {
  std::ostringstream log;
  EXPECT_EQ(ReadSize(kLimit, "-1", log), kNoSizeLimit);
  EXPECT_NE(log.str().find("using no limit"), std::string::npos) << log.str();
}

TEST(SettingValueTest, ErrorsNameTheSettingAndTheValue) {
  const auto message = [](auto read) {
    std::ostringstream log;
    try {
      read(log);
    } catch (const SettingError& e) {
      return std::string(e.what());
    }
    return std::string("no error");
  };
  EXPECT_EQ(message([](auto& log) {
              (void)ReadSize(kCache, "big", log);
            }).find("--cache-size (CACHE_SIZE) \"big\" is not a size"),
            0U);
  EXPECT_NE(message([](auto& log) { (void)ReadSize(kCache, "", log); }),
            "no error");
  EXPECT_EQ(
      message([](auto& log) { (void)ReadInt("--num-threads", "many", log); }),
      "--num-threads \"many\" is not a number");
  EXPECT_EQ(message([](auto& log) {
              (void)ReadInt("--num-threads", "3000000000", log);
            }),
            "--num-threads \"3000000000\" is out of range");
  EXPECT_EQ(message([](auto& log) {
              (void)ReadInt("--num-threads", "99999999999999999999", log);
            }),
            "--num-threads \"99999999999999999999\" is out of range");
  EXPECT_EQ(message([](auto& log) { (void)ReadFloat("--target", "x", log); }),
            "--target \"x\" is not a number");
}

TEST(SettingValueTest, TextAfterANumberIsIgnoredWithAWarning) {
  std::ostringstream log;
  EXPECT_EQ(ReadInt("--connection-timeout", "30s", log), 30);
  EXPECT_EQ(log.str(),
            "Warning: --connection-timeout \"30s\": the text after the number "
            "is ignored; using 30\n");
  std::ostringstream float_log;
  EXPECT_FLOAT_EQ(ReadFloat("--target-ssimulacra2", "70%", float_log), 70.0F);
  EXPECT_NE(float_log.str().find("using 70\n"), std::string::npos)
      << float_log.str();
  std::ostringstream quiet;
  EXPECT_EQ(ReadInt("--connection-timeout", "30\n", quiet), 30);
  EXPECT_EQ(quiet.str(), "");
}

TEST(SettingValueTest, AClampedValueIsReported) {
  std::ostringstream log;
  EXPECT_EQ(ReadClampedInt("--svg-preset", "9", 0, 2, log), 2);
  EXPECT_EQ(log.str(),
            "Warning: --svg-preset \"9\": the value is not in 0-2; using 2\n");
  std::ostringstream quiet;
  EXPECT_EQ(ReadClampedInt("--svg-preset", "2", 0, 2, quiet), 2);
  EXPECT_EQ(quiet.str(), "");
}

TEST(SettingValueTest, ACacheSizeJustTooSmallIsRaised) {
  for (const char* text : {"512K", "600Ki", "729151"}) {
    std::ostringstream log;
    EXPECT_EQ(ReadSize(kCache, text, log), kRaisedCacheSize) << text;
    EXPECT_NE(log.str().find("too small to work; using 1048576 bytes"),
              std::string::npos)
        << log.str();
  }
  std::ostringstream log;
  EXPECT_EQ(ReadSize(kCache, "729152", log), 729152U);
}

// Every size that ReadSize replaces is one the cache refuses, so no size that
// worked before is replaced; and every size it lets through opens.
TEST(SettingValueTest, TheSmallestCacheSizeIsTheSmallestThatOpens) {
  const auto opens = [](uint64_t size) {
    const test::TempDir dir;
    PageSpeedCacheConfig config;
    config.volume_path = dir.path() + "/cache";
    config.volume_size = size;
    return PageSpeedCache::Create(config).has_value();
  };
  EXPECT_FALSE(opens(kSmallestCacheSize - 1));
  EXPECT_TRUE(opens(kSmallestCacheSize));
  EXPECT_TRUE(opens(kRaisedCacheSize));
}

}  // namespace
}  // namespace pagespeed
