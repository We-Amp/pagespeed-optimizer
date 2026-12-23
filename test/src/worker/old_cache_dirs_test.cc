// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#include "src/worker/old_cache_dirs.h"

#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

#include "gtest/gtest.h"
#include "src/worker/shared_config.h"
#include "test/test_util/temp_dir.h"

namespace pagespeed {
namespace {

const std::string kRetiredLine =
    "cache_dir_generation=" + std::to_string(kCacheDirGeneration) + "\n";

TEST(OldCacheDirsTest, GenerationOfADirectoryName) {
  EXPECT_EQ(CacheDirGenerationOf("/var/cache/pagespeed-optimizer/v4"), 4);
  EXPECT_EQ(CacheDirGenerationOf("/var/cache/pagespeed-optimizer/v4/"), 4);
  EXPECT_EQ(CacheDirGenerationOf("v12"), 12);
  for (const char* name :
       {"", "/", "/x/v", "/x/v0", "/x/v03", "/x/v3a", "/x/V3", "/x/v-3",
        "/x/v 3", "/x/3", "/x/v3.bak", "/x/v99999999999999999999"}) {
    EXPECT_EQ(CacheDirGenerationOf(name), 0) << name;
  }
}

TEST(OldCacheDirsTest, RetiredSharedConfigKeepsEveryOtherLine) {
  const std::string before =
      "version=1\n"
      "volume_size=1073741824\n"
      "# a comment\n"
      "rsl_cap_enforcement=true\n"
      "a_key_of_a_later_release=x=y\n"
      "cache_dir_generation=3\n"
      "cache_mode=safe\n";
  const std::optional<std::string> after =
      RetiredSharedConfig(before, kCacheDirGeneration);
  ASSERT_TRUE(after.has_value());
  EXPECT_EQ(*after,
            "version=1\n"
            "# a comment\n"
            "rsl_cap_enforcement=true\n"
            "a_key_of_a_later_release=x=y\n"
            "cache_mode=safe\n" +
                kRetiredLine);
  EXPECT_FALSE(IsRetiredSharedConfig(before));
  EXPECT_TRUE(IsRetiredSharedConfig(*after));

  const SharedConfig parsed = ParseSharedConfig(*after);
  EXPECT_EQ(parsed.volume_size, 0u);
  EXPECT_EQ(parsed.cache_dir_generation, kCacheDirGeneration);
  EXPECT_TRUE(parsed.rsl_cap_enforcement);
}

TEST(OldCacheDirsTest, RetiredSharedConfigRefusesWhatItDoesNotUnderstand) {
  const std::string later =
      "version=" + std::to_string(kSharedConfigVersion + 1) + "\n";
  for (const std::string& content :
       {std::string(), std::string("volume_size=1\n"),
        std::string("version=x\n"), std::string("version=0\n"), later,
        "version=1\n" + later, std::string("version=1\n\0binary", 17)}) {
    EXPECT_FALSE(RetiredSharedConfig(content, kCacheDirGeneration).has_value())
        << content;
  }
}

TEST(OldCacheDirsTest, OnlyAnUnsizedConfigOfThisGenerationIsRetired) {
  EXPECT_FALSE(IsRetiredSharedConfig(""));
  EXPECT_FALSE(IsRetiredSharedConfig("version=1\n"));
  EXPECT_FALSE(IsRetiredSharedConfig("version=1\ncache_dir_generation=3\n"));
  EXPECT_FALSE(
      IsRetiredSharedConfig("version=1\nvolume_size=1\n" + kRetiredLine));
  EXPECT_TRUE(IsRetiredSharedConfig("version=1\n" + kRetiredLine));
}

#ifndef _WIN32

class OldCacheDirsFileTest : public ::testing::Test {
 protected:
  void SetUp() override {
    own_ = Dir(kCacheDirGeneration);
    std::filesystem::create_directory(own_);
    cache_path_ = own_ + "/cache";
  }

  std::string Dir(int generation) const {
    return tmp_.path() + "/v" + std::to_string(generation);
  }

  static void Write(const std::string& path, const std::string& content) {
    std::ofstream(path, std::ios::binary) << content;
  }

  static std::string Read(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
  }

  static size_t EntriesIn(const std::string& dir) {
    return static_cast<size_t>(
        std::distance(std::filesystem::directory_iterator(dir),
                      std::filesystem::directory_iterator()));
  }

  std::string CarryOver() {
    return CarryOverConfigFile(cache_path_, uid_, &carry_over_failed_);
  }

  test::TempDir tmp_;
  bool carry_over_failed_ = false;
  std::string own_;
  std::string cache_path_;
  const uint32_t uid_ = EffectiveUid();
  const std::string v3_ = Dir(kCacheDirGeneration - 1);
  const std::string v3_conf_ = v3_ + "/pagespeed-shared.conf";
  const std::string v3_json_ = v3_ + "/pagespeed.json";
};

TEST_F(OldCacheDirsFileTest, FindsOnlyRealOlderDirectoriesOfTheSameUser) {
  std::filesystem::create_directory(v3_);
  std::filesystem::create_directory(Dir(1));
  std::filesystem::create_directory(Dir(kCacheDirGeneration + 1));
  std::filesystem::create_directory_symlink(v3_, Dir(2));

  const std::vector<OldCacheDir> found = FindOldCacheDirs(cache_path_, uid_);
  ASSERT_EQ(found.size(), 2u);
  EXPECT_EQ(found[0].path, v3_);
  EXPECT_EQ(found[0].generation, kCacheDirGeneration - 1);
  EXPECT_EQ(found[1].path, Dir(1));

  EXPECT_TRUE(FindOldCacheDirs(cache_path_, uid_ + 1).empty());
}

TEST_F(OldCacheDirsFileTest, ADirectoryWithAnotherNameHasNoOlderOnes) {
  std::filesystem::create_directory(v3_);
  const std::string custom = tmp_.path() + "/custom";
  std::filesystem::create_directory(custom);
  EXPECT_TRUE(FindOldCacheDirs(custom + "/cache", uid_).empty());
  EXPECT_TRUE(FindOldCacheDirs(v3_ + "/cache", uid_).empty());
}

TEST_F(OldCacheDirsFileTest, RetireRewritesOnceAndKeepsTheMode) {
  std::filesystem::create_directory(v3_);
  Write(v3_conf_, "version=1\nvolume_size=5\ncache_dir_generation=3\n");
  ASSERT_EQ(::chmod(v3_conf_.c_str(), 0640), 0);
  Write(v3_ + "/operator-file", "keep");

  std::string why;
  EXPECT_EQ(RetireOldCacheDir(v3_, uid_, &why), RetireResult::kRetired) << why;
  EXPECT_EQ(Read(v3_conf_), "version=1\n" + kRetiredLine);
  struct stat st;
  ASSERT_EQ(::stat(v3_conf_.c_str(), &st), 0);
  EXPECT_EQ(static_cast<unsigned>(st.st_mode & 0777), 0640u);
  EXPECT_EQ(EntriesIn(v3_), 2u);

  EXPECT_EQ(RetireOldCacheDir(v3_, uid_, &why), RetireResult::kAlreadyRetired);
  EXPECT_EQ(Read(v3_conf_), "version=1\n" + kRetiredLine);
}

TEST_F(OldCacheDirsFileTest, RetireNeverTakesTheFileFromItsGroup) {
  std::filesystem::create_directory(v3_);
  const std::string valid = "version=1\nvolume_size=5\n";
  Write(v3_conf_, valid);
  // Another group of this user, when there is one.
  std::vector<gid_t> groups(256);
  const int count = ::getgroups(static_cast<int>(groups.size()), groups.data());
  struct stat st;
  ASSERT_EQ(::stat(v3_conf_.c_str(), &st), 0);
  bool changed = false;
  for (int i = 0; i < count && !changed; ++i) {
    const gid_t group = groups[static_cast<size_t>(i)];
    changed = group != st.st_gid &&
              ::chown(v3_conf_.c_str(), static_cast<uid_t>(-1), group) == 0;
  }
  if (!changed) GTEST_SKIP() << "this user has only one group";

  ASSERT_EQ(::chmod(v3_conf_.c_str(), 0640), 0);
  std::string why;
  EXPECT_EQ(RetireOldCacheDir(v3_, uid_, &why), RetireResult::kLeftAlone);
  EXPECT_NE(why.find("another group"), std::string::npos) << why;
  EXPECT_EQ(Read(v3_conf_), valid);

  // Readable for everyone: the group does not matter.
  ASSERT_EQ(::chmod(v3_conf_.c_str(), 0644), 0);
  EXPECT_EQ(RetireOldCacheDir(v3_, uid_, &why), RetireResult::kRetired) << why;
}

TEST_F(OldCacheDirsFileTest, RetireCreatesNothing) {
  std::filesystem::create_directory(v3_);
  std::string why;
  EXPECT_EQ(RetireOldCacheDir(v3_, uid_, &why), RetireResult::kLeftAlone);
  EXPECT_FALSE(why.empty());
  EXPECT_EQ(EntriesIn(v3_), 0u);
}

TEST_F(OldCacheDirsFileTest, RetireLeavesWhatItCannotTrustAlone) {
  std::filesystem::create_directory(v3_);
  std::string why;

  // Not a shared configuration.
  Write(v3_conf_, "something else\n");
  EXPECT_EQ(RetireOldCacheDir(v3_, uid_, &why), RetireResult::kLeftAlone);
  EXPECT_EQ(Read(v3_conf_), "something else\n");

  // Another user's.
  const std::string valid = "version=1\nvolume_size=5\n";
  Write(v3_conf_, valid);
  EXPECT_EQ(RetireOldCacheDir(v3_, uid_ + 1, &why), RetireResult::kLeftAlone);
  EXPECT_EQ(Read(v3_conf_), valid);

  // A file with a second name.
  const std::string second = tmp_.path() + "/second";
  std::filesystem::create_hard_link(v3_conf_, second);
  EXPECT_EQ(RetireOldCacheDir(v3_, uid_, &why), RetireResult::kLeftAlone);
  EXPECT_EQ(Read(v3_conf_), valid);

  // A symlink: neither replaced nor followed.
  std::filesystem::remove(v3_conf_);
  std::filesystem::create_symlink(second, v3_conf_);
  EXPECT_EQ(RetireOldCacheDir(v3_, uid_, &why), RetireResult::kLeftAlone);
  EXPECT_TRUE(std::filesystem::is_symlink(v3_conf_));
  EXPECT_EQ(Read(second), valid);

  // A FIFO: must not block.
  std::filesystem::remove(v3_conf_);
  ASSERT_EQ(::mkfifo(v3_conf_.c_str(), 0600), 0);
  EXPECT_EQ(RetireOldCacheDir(v3_, uid_, &why), RetireResult::kLeftAlone);
}

// A failure of any kind says what is not in force and what to do.
TEST_F(OldCacheDirsFileTest, FailedCarryOverSaysSettingsAreNotInForce) {
  std::filesystem::create_directory(v3_);
  Write(v3_json_, "{\"rsl_cap_enforcement\":true}");
  // Something in the way of the staged copy.
  std::filesystem::create_directories(own_ + "/pagespeed.json.carry-over/x");
  const std::string line = CarryOver();
  EXPECT_TRUE(carry_over_failed_);
  for (const std::string& part :
       {"not carried over from " + v3_json_, std::string("default settings"),
        std::string("rsl_cap_enforcement"), std::string("NOT in force"),
        std::string("Copy the file by hand")}) {
    EXPECT_NE(line.find(part), std::string::npos) << part << ": " << line;
  }
  EXPECT_FALSE(std::filesystem::exists(own_ + "/pagespeed.json"));
  EXPECT_EQ(Read(v3_json_), "{\"rsl_cap_enforcement\":true}");
}

TEST_F(OldCacheDirsFileTest, CarriesSettingsOverAndKeepsTheOriginal) {
  std::filesystem::create_directory(v3_);
  Write(v3_json_, "{\"a\":1}");
  ASSERT_EQ(::chmod(v3_json_.c_str(), 0600), 0);

  const std::string line = CarryOver();
  EXPECT_NE(line.find("carried over from " + v3_json_), std::string::npos)
      << line;
  EXPECT_FALSE(carry_over_failed_);
  EXPECT_EQ(Read(own_ + "/pagespeed.json"), "{\"a\":1}");
  EXPECT_EQ(Read(v3_json_), "{\"a\":1}");
  struct stat st;
  ASSERT_EQ(::stat((own_ + "/pagespeed.json").c_str(), &st), 0);
  EXPECT_EQ(static_cast<unsigned>(st.st_mode & 0777), 0600u);
  EXPECT_EQ(static_cast<unsigned>(st.st_nlink), 1u);
  EXPECT_EQ(EntriesIn(own_), 1u) << "a staged copy was left behind";
}

TEST_F(OldCacheDirsFileTest, NeverOverwritesSettings) {
  std::filesystem::create_directory(v3_);
  Write(v3_json_, "{\"a\":1}");
  const std::string own_json = own_ + "/pagespeed.json";
  Write(own_json, "{\"b\":2}");
  EXPECT_EQ(CarryOver(), "");
  EXPECT_EQ(Read(own_json), "{\"b\":2}");

  // Not even a dangling symlink.
  std::filesystem::remove(own_json);
  std::filesystem::create_symlink(tmp_.path() + "/nowhere", own_json);
  EXPECT_EQ(CarryOver(), "");
  EXPECT_TRUE(std::filesystem::is_symlink(own_json));
  EXPECT_FALSE(std::filesystem::exists(tmp_.path() + "/nowhere"));
}

TEST_F(OldCacheDirsFileTest, OnlyTheMostRecentOlderDirectoryIsASource) {
  // No v3: v2 is the most recent one.
  std::filesystem::create_directory(Dir(2));
  Write(Dir(2) + "/pagespeed.json", "{\"v\":2}");
  EXPECT_NE(CarryOver(), "");
  EXPECT_EQ(Read(own_ + "/pagespeed.json"), "{\"v\":2}");

  // With a v3 that has no settings, those of v2 are out of date.
  std::filesystem::remove(own_ + "/pagespeed.json");
  std::filesystem::create_directory(v3_);
  EXPECT_EQ(CarryOver(), "");
  EXPECT_EQ(EntriesIn(own_), 0u);
}

TEST_F(OldCacheDirsFileTest, SettingsThatCannotBeTrustedAreReported) {
  std::filesystem::create_directory(v3_);
  Write(tmp_.path() + "/elsewhere", "{}");
  std::filesystem::create_symlink(tmp_.path() + "/elsewhere", v3_json_);
  EXPECT_NE(CarryOver().find("not carried over"), std::string::npos);
  EXPECT_TRUE(carry_over_failed_);
  EXPECT_EQ(EntriesIn(own_), 0u);

  std::filesystem::remove(v3_json_);
  Write(v3_json_, std::string((size_t{1024} * 1024) + 1, ' '));
  EXPECT_NE(CarryOver().find("too large"), std::string::npos);
  EXPECT_EQ(EntriesIn(own_), 0u);
}

class ReclaimOldCacheDirTest : public OldCacheDirsFileTest {
 protected:
  void SetUp() override {
    OldCacheDirsFileTest::SetUp();
    if (uid_ == 0) GTEST_SKIP() << "refused as root";
    std::filesystem::create_directory(v3_);
    Write(v3_conf_, "version=1\n" + kRetiredLine);
  }

  // The reclaimer here removes `volumes_`: which files of a volume may go is
  // the cache library's decision, tested with it.
  bool Reclaim(const std::string& dir) {
    log_.clear();
    return ReclaimOldCacheDir(
        dir, uid_,
        [this](const std::string& in) {
          for (const std::string& name : volumes_) {
            std::filesystem::remove(std::filesystem::path(in) / name);
          }
        },
        &log_);
  }

  bool Logged(const std::string& text) const {
    for (const std::string& line : log_) {
      if (line.find(text) != std::string::npos) return true;
    }
    return false;
  }

  bool Exists(const std::string& name) const {
    return std::filesystem::exists(
        std::filesystem::symlink_status(v3_ + "/" + name));
  }

  std::vector<std::string> volumes_;
  std::vector<std::string> log_;
  const std::string site_ = std::string(64, 'a');
};

TEST_F(ReclaimOldCacheDirTest, RemovesEverythingTheDaemonWrote) {
  volumes_ = {"cache-9-0123456789abcdef"};
  for (const std::string& name :
       {std::string("cache-9-0123456789abcdef"), std::string("cache.gen"),
        std::string("cache.gen.tmp"), std::string(".pagespeed-serve-stats"),
        std::string("pagespeed-hosts.conf"),
        std::string("pagespeed-integrity-pins.conf"),
        std::string("pagespeed-integrity-pins.conf.tmp"),
        std::string("pagespeed-sites.conf"),
        std::string("pagespeed-rslcap-keys.conf"),
        std::string("pagespeed-webbotauth-keys.conf"),
        std::string("pagespeed-shared.conf.tmp"), "cache.purge-epoch." + site_,
        "cache.html-trip." + site_}) {
    Write(v3_ + "/" + name, "x");
  }
  EXPECT_TRUE(Reclaim(v3_ + "/"));
  EXPECT_EQ(EntriesIn(v3_), 0u);
  EXPECT_TRUE(std::filesystem::is_directory(v3_));
}

TEST_F(ReclaimOldCacheDirTest, AVolumeInUseKeepsEverything) {
  Write(v3_ + "/cache-9-0123456789abcdef", "x");
  Write(v3_ + "/cache.gen", "1");
  EXPECT_TRUE(Reclaim(v3_));
  EXPECT_EQ(EntriesIn(v3_), 3u);
  EXPECT_TRUE(Logged("in use"));
}

TEST_F(ReclaimOldCacheDirTest, SavedSettingsStayWithTheSharedConfig) {
  Write(v3_json_, "{}");
  Write(v3_json_ + ".tmp", "{");
  Write(v3_ + "/cache.gen", "1");
  EXPECT_TRUE(Reclaim(v3_));
  EXPECT_FALSE(Exists("cache.gen"));
  EXPECT_TRUE(Exists("pagespeed.json"));
  EXPECT_TRUE(Exists("pagespeed.json.tmp"));
  EXPECT_TRUE(Exists("pagespeed-shared.conf"));
  EXPECT_TRUE(Logged("saved settings"));
}

TEST_F(ReclaimOldCacheDirTest, KeyFilesStayAsLongAsTheSharedConfig) {
  Write(v3_ + "/pagespeed-rslcap-keys.conf", "k");
  Write(v3_ + "/pagespeed-webbotauth-keys.conf", "k");
  Write(v3_json_, "{}");
  EXPECT_TRUE(Reclaim(v3_));
  EXPECT_EQ(EntriesIn(v3_), 4u);

  std::filesystem::remove(v3_json_);
  EXPECT_TRUE(Reclaim(v3_));
  EXPECT_EQ(EntriesIn(v3_), 0u);
}

TEST_F(ReclaimOldCacheDirTest, KeyFilesGoTogetherOrNotAtAll) {
  Write(tmp_.path() + "/outside", "x");
  Write(v3_ + "/pagespeed-rslcap-keys.conf", "k");
  std::filesystem::create_symlink(tmp_.path() + "/outside",
                                  v3_ + "/pagespeed-webbotauth-keys.conf");
  EXPECT_TRUE(Reclaim(v3_));
  EXPECT_EQ(EntriesIn(v3_), 3u);
}

TEST_F(ReclaimOldCacheDirTest, EnforcedAccessRulesKeepAllButTheVolumes) {
  volumes_ = {"cache-9-0123456789abcdef"};
  const std::vector<std::string> names = {"pagespeed-rslcap-keys.conf",
                                          "pagespeed-webbotauth-keys.conf",
                                          "cache.gen", "pagespeed-hosts.conf"};
  // "yes" is not a value the modules read as on: when in doubt, keep.
  for (const char* value : {"true", "1", "yes"}) {
    for (const bool with_settings : {false, true}) {
      Write(v3_conf_, "version=1\nrsl_cap_enforcement=" + std::string(value) +
                          "\n" + kRetiredLine);
      Write(v3_ + "/cache-9-0123456789abcdef", "x");
      for (const std::string& name : names) Write(v3_ + "/" + name, "x");
      if (with_settings) Write(v3_json_, "{}");

      EXPECT_TRUE(Reclaim(v3_)) << value;
      EXPECT_FALSE(Exists("cache-9-0123456789abcdef")) << value;
      for (const std::string& name : names) {
        EXPECT_TRUE(Exists(name)) << value << " " << name;
      }
      EXPECT_TRUE(Exists("pagespeed-shared.conf")) << value;
      EXPECT_EQ(Exists("pagespeed.json"), with_settings) << value;
      EXPECT_TRUE(Logged("rsl_cap_enforcement")) << value;
      std::filesystem::remove(v3_json_);
    }
  }
  // Off: everything goes.
  for (const char* value : {"false", "0"}) {
    Write(v3_conf_, "version=1\nrsl_cap_enforcement=" + std::string(value) +
                        "\n" + kRetiredLine);
    for (const std::string& name : names) Write(v3_ + "/" + name, "x");
    EXPECT_TRUE(Reclaim(v3_)) << value;
    EXPECT_EQ(EntriesIn(v3_), 0u) << value;
  }
}

TEST_F(ReclaimOldCacheDirTest, KeepsWhatTheDaemonDidNotWrite) {
  const std::string outside = tmp_.path() + "/outside";
  Write(outside, "x");
  std::filesystem::create_directory(v3_ + "/lost+found");
  std::filesystem::create_directory(v3_ + "/cache.gen");
  std::filesystem::create_symlink(outside, v3_ + "/pagespeed-hosts.conf");
  std::filesystem::create_symlink(outside, v3_ + "/cache.html-trip." + site_);
  const std::vector<std::string> names = {
      "notes.txt",
      "pagespeed.license",
      "cache.genX",
      "cache.purge-epoch.short",
      "cache.purge-epoch." + std::string(64, 'A'),
      "cache.purge-epoch." + site_ + ".bak"};
  for (const std::string& name : names) Write(v3_ + "/" + name, "x");

  EXPECT_TRUE(Reclaim(v3_));
  for (const std::string& name : names) EXPECT_TRUE(Exists(name)) << name;
  EXPECT_TRUE(Exists("lost+found"));
  EXPECT_TRUE(Exists("cache.gen"));
  EXPECT_TRUE(Exists("pagespeed-hosts.conf"));
  EXPECT_TRUE(Exists("cache.html-trip." + site_));
  EXPECT_TRUE(Exists("pagespeed-shared.conf"));
  EXPECT_EQ(Read(outside), "x");
}

TEST_F(ReclaimOldCacheDirTest, RefusesEveryOtherDirectory) {
  Write(v3_ + "/cache.gen", "1");

  // Root, and a directory of another user.
  EXPECT_FALSE(ReclaimOldCacheDir(v3_, 0, [](const std::string&) {}, &log_));
  EXPECT_FALSE(
      ReclaimOldCacheDir(v3_, uid_ + 1, [](const std::string&) {}, &log_));

  // The current generation, a later one and another name, all marked.
  for (const std::string& dir :
       {own_, Dir(kCacheDirGeneration + 1), tmp_.path() + "/custom"}) {
    std::filesystem::create_directories(dir);
    Write(dir + "/pagespeed-shared.conf", "version=1\n" + kRetiredLine);
    EXPECT_FALSE(Reclaim(dir)) << dir;
    EXPECT_EQ(EntriesIn(dir), 1u) << dir;
  }

  // A symlink, also with a trailing slash.
  std::filesystem::create_directory_symlink(v3_, Dir(2));
  EXPECT_FALSE(Reclaim(Dir(2)));
  EXPECT_FALSE(Reclaim(Dir(2) + "/"));

  // Missing.
  EXPECT_FALSE(Reclaim(Dir(1)));

  // Not marked as retired, and without a shared config.
  Write(v3_conf_, "version=1\nvolume_size=5\n" + kRetiredLine);
  EXPECT_FALSE(Reclaim(v3_));
  std::filesystem::remove(v3_conf_);
  EXPECT_FALSE(Reclaim(v3_));
  EXPECT_TRUE(Exists("cache.gen"));
}

#endif  // !_WIN32

}  // namespace
}  // namespace pagespeed
