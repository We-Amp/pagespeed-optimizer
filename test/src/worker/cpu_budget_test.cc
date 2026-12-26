// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#include "src/worker/cpu_budget.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>

#include "gtest/gtest.h"

namespace pagespeed {
namespace {

class CpuBudgetTest : public ::testing::Test {
 protected:
  void SetUp() override {
    dir_ =
        std::filesystem::temp_directory_path() /
        ("cpu_budget_test_" +
         std::string(
             ::testing::UnitTest::GetInstance()->current_test_info()->name()));
    std::filesystem::remove_all(dir_);
    std::filesystem::create_directories(dir_);
    sources_.proc_self_cgroup = (dir_ / "self").string();
    sources_.cgroup_v2_root = (dir_ / "v2").string();
    sources_.cgroup_v1_roots = {(dir_ / "cpu").string(),
                                (dir_ / "cpu,cpuacct").string()};
    sources_.cgroup_v1_memory_root = (dir_ / "memory").string();
    sources_.cpu_count_override = 64;
  }
  void TearDown() override { std::filesystem::remove_all(dir_); }

  void Write(const std::string& path, const std::string& text) {
    std::ofstream(path) << text << "\n";
  }
  // The limit files of one cgroup; `cgroup` is "" for the root, or "/a/b".
  void V2(const std::string& text, const std::string& cgroup = "") {
    const std::string dir = sources_.cgroup_v2_root + cgroup;
    std::filesystem::create_directories(dir);
    Write(dir + "/cpu.max", text);
  }
  void V1(const std::string& quota, const std::string& period,
          const std::string& cgroup = "", size_t root = 0) {
    const std::string dir = sources_.cgroup_v1_roots[root] + cgroup;
    std::filesystem::create_directories(dir);
    Write(dir + "/cpu.cfs_quota_us", quota);
    Write(dir + "/cpu.cfs_period_us", period);
  }
  void V2Memory(const std::string& text, const std::string& cgroup = "") {
    const std::string dir = sources_.cgroup_v2_root + cgroup;
    std::filesystem::create_directories(dir);
    Write(dir + "/memory.max", text);
  }
  void V1Memory(const std::string& text, const std::string& cgroup = "") {
    const std::string dir = sources_.cgroup_v1_memory_root + cgroup;
    std::filesystem::create_directories(dir);
    Write(dir + "/memory.limit_in_bytes", text);
  }
  void Self(const std::string& lines) {
    Write(sources_.proc_self_cgroup, lines);
  }

  std::filesystem::path dir_;
  CpuBudgetSources sources_;
};

TEST_F(CpuBudgetTest, MissingFilesAreUnlimited) {
  CpuBudget b = AvailableCpus(sources_);
  EXPECT_EQ(b.cpus, 64);
  EXPECT_STREQ(b.source, "affinity");
}

TEST_F(CpuBudgetTest, V2MaxIsUnlimited) {
  V2("max 100000");
  EXPECT_EQ(AvailableCpus(sources_).cpus, 64);
}

// Of a chain deeper than any real one, the outer levels still count.
TEST_F(CpuBudgetTest, V2LimitNearTheTopOfAVeryDeepChain) {
  std::string cgroup = "/limited";
  for (int i = 0; i < 40; ++i) cgroup += "/d";
  Self("0::" + cgroup);
  V2("300000 100000", "/limited");
  EXPECT_EQ(AvailableCpus(sources_).cpus, 3);
}

TEST_F(CpuBudgetTest, V2QuotaWholeCpus) {
  V2("1200000 100000");
  CpuBudget b = AvailableCpus(sources_);
  EXPECT_EQ(b.cpus, 12);
  EXPECT_STREQ(b.source, "cgroup v2 quota");
}

TEST_F(CpuBudgetTest, V2QuotaRoundsUp) {
  V2("150000 100000");
  EXPECT_EQ(AvailableCpus(sources_).cpus, 2);
}

TEST_F(CpuBudgetTest, V1Quota) {
  V1("600000", "100000");
  CpuBudget b = AvailableCpus(sources_);
  EXPECT_EQ(b.cpus, 6);
  EXPECT_STREQ(b.source, "cgroup v1 quota");
}

TEST_F(CpuBudgetTest, V1NegativeQuotaIsUnlimited) {
  V1("-1", "100000");
  EXPECT_EQ(AvailableCpus(sources_).cpus, 64);
}

// A systemd service with CPUQuota=300%.  The root cgroup of a host has no
// cpu.max at all.
TEST_F(CpuBudgetTest, V2QuotaOfTheServiceItself) {
  Self("0::/system.slice/pagespeed-optimizer.service");
  V2("max 100000", "/system.slice");
  V2("300000 100000", "/system.slice/pagespeed-optimizer.service");
  CpuBudget b = AvailableCpus(sources_);
  EXPECT_EQ(b.cpus, 3);
  EXPECT_STREQ(b.source, "cgroup v2 quota");
}

TEST_F(CpuBudgetTest, V2TightestQuotaOnTheWayUpWins) {
  Self("0::/system.slice/pagespeed-optimizer.service");
  V2("400000 100000", "/system.slice");
  V2("800000 100000", "/system.slice/pagespeed-optimizer.service");
  EXPECT_EQ(AvailableCpus(sources_).cpus, 4);
  V2("200000 100000", "/system.slice/pagespeed-optimizer.service");
  EXPECT_EQ(AvailableCpus(sources_).cpus, 2);
}

TEST_F(CpuBudgetTest, V2QuotaOfAnotherServiceIsNotOurs) {
  Self("0::/system.slice/pagespeed-optimizer.service");
  V2("100000 100000", "/system.slice/other.service");
  EXPECT_EQ(AvailableCpus(sources_).cpus, 64);
}

// A container with the cgroup namespace of its host sees the host's path, and
// its own cgroup mounted as the root.
TEST_F(CpuBudgetTest, OwnPathThatIsNotMountedFallsBackToTheRoot) {
  Self("0::/system.slice/docker-0123.scope");
  V2("500000 100000");
  EXPECT_EQ(AvailableCpus(sources_).cpus, 5);
}

TEST_F(CpuBudgetTest, PathOutsideTheNamespaceIsNotFollowed) {
  Self("0::/../other.service");
  V2("600000 100000");
  V2("100000 100000", "/../other.service");
  EXPECT_EQ(AvailableCpus(sources_).cpus, 6);
}

TEST_F(CpuBudgetTest, V1QuotaOfTheServiceItself) {
  Self(
      "5:cpuset:/set\n4:cpu,cpuacct:/system.slice/a.service\n"
      "1:name=systemd:/system.slice/a.service");
  V1("-1", "100000", "/system.slice", 1);
  V1("700000", "100000", "/system.slice/a.service", 1);
  V1("100000", "100000", "/set", 1);
  CpuBudget b = AvailableCpus(sources_);
  EXPECT_EQ(b.cpus, 7);
  EXPECT_STREQ(b.source, "cgroup v1 quota");
}

TEST_F(CpuBudgetTest, MalformedOwnCgroupReadsTheRoot) {
  Self("garbage\n0:\n::\n");
  V2("900000 100000");
  EXPECT_EQ(AvailableCpus(sources_).cpus, 9);
}

TEST_F(CpuBudgetTest, AffinitySmallerThanQuotaWins) {
  sources_.cpu_count_override = 4;
  V2("1200000 100000");
  CpuBudget b = AvailableCpus(sources_);
  EXPECT_EQ(b.cpus, 4);
  EXPECT_STREQ(b.source, "affinity");
}

TEST_F(CpuBudgetTest, MalformedFilesAreUnlimited) {
  V2("garbage");
  EXPECT_EQ(AvailableCpus(sources_).cpus, 64);
  V2("12abc 100000");
  EXPECT_EQ(AvailableCpus(sources_).cpus, 64);
  V2("garbage");
  V1("abc", "100000");
  EXPECT_EQ(AvailableCpus(sources_).cpus, 64);
}

TEST_F(CpuBudgetTest, NeverBelowOne) {
  V2("1000 100000");  // 0.01 CPU rounds up to 1
  EXPECT_EQ(AvailableCpus(sources_).cpus, 1);
  sources_.cpu_count_override = 0;
  EXPECT_EQ(AvailableCpus(sources_).cpus, 1);
}

TEST_F(CpuBudgetTest, DefaultThreadCountClamps) {
  EXPECT_EQ(DefaultThreadCount({1, "affinity"}), 2);
  EXPECT_EQ(DefaultThreadCount({12, "affinity"}), 12);
  EXPECT_EQ(DefaultThreadCount({512, "affinity"}), 128);
}

TEST_F(CpuBudgetTest, NoMemoryLimitKeepsTheCpuCount) {
  EXPECT_EQ(MemoryLimit(sources_), std::nullopt);
  EXPECT_EQ(ChooseThreads(0, sources_).threads, 64);
  EXPECT_STREQ(ChooseThreads(0, sources_).source, "affinity");
  V2Memory("max");
  V1Memory("9223372036854771712");  // what cgroup v1 shows without a limit
  EXPECT_EQ(MemoryLimit(sources_), std::nullopt);
  EXPECT_EQ(ChooseThreads(0, sources_).threads, 64);
  V2Memory("garbage");
  V1Memory("-1");
  EXPECT_EQ(MemoryLimit(sources_), std::nullopt);
}

TEST_F(CpuBudgetTest, OneThreadUpTo512MiB) {
  struct Case {
    const char* bytes;
    int threads;
    const char* source;
  };
  for (const Case& c : {Case{"536870911", 1, "memory limit"},
                        Case{"536870912", 1, "memory limit"},
                        Case{"536870913", 64, "affinity"}}) {
    SCOPED_TRACE(c.bytes);
    V2Memory(c.bytes);
    V1Memory("9223372036854771712");
    EXPECT_EQ(ChooseThreads(0, sources_).threads, c.threads);
    EXPECT_STREQ(ChooseThreads(0, sources_).source, c.source);
    V2Memory("max");
    V1Memory(c.bytes);
    EXPECT_EQ(ChooseThreads(0, sources_).threads, c.threads);
    EXPECT_STREQ(ChooseThreads(0, sources_).source, c.source);
  }
}

TEST_F(CpuBudgetTest, AboveThatOneCpuStillGetsTwoThreads) {
  sources_.cpu_count_override = 1;
  V2Memory("536870913");
  EXPECT_EQ(ChooseThreads(0, sources_).threads, 2);
}

TEST_F(CpuBudgetTest, ConfiguredThreadsWinOverTheMemoryLimit) {
  V2Memory("268435456");
  const ThreadChoice choice = ChooseThreads(2, sources_);
  EXPECT_EQ(choice.threads, 2);
  EXPECT_STREQ(choice.source, "--num-threads");
  EXPECT_EQ(choice.memory_limit, 268435456);
}

TEST_F(CpuBudgetTest, V2SmallestMemoryLimitOnTheWayUpWins) {
  Self("0::/system.slice/pagespeed-optimizer.service");
  V2Memory("400000000", "/system.slice");
  V2Memory("800000000", "/system.slice/pagespeed-optimizer.service");
  EXPECT_EQ(MemoryLimit(sources_), 400000000);
  V2Memory("300000000", "/system.slice/pagespeed-optimizer.service");
  EXPECT_EQ(MemoryLimit(sources_), 300000000);
  V2Memory("100000000", "/system.slice/other.service");
  EXPECT_EQ(MemoryLimit(sources_), 300000000);
}

TEST_F(CpuBudgetTest, V1SmallestMemoryLimitOnTheWayUpWins) {
  Self(
      "5:cpu,cpuacct:/cpu\n4:memory:/system.slice/a.service\n"
      "1:name=systemd:/system.slice/a.service");
  V1Memory("400000000", "/system.slice");
  V1Memory("800000000", "/system.slice/a.service");
  V1Memory("100000000", "/cpu");
  EXPECT_EQ(MemoryLimit(sources_), 400000000);
  V1Memory("300000000", "/system.slice/a.service");
  EXPECT_EQ(MemoryLimit(sources_), 300000000);
}

TEST_F(CpuBudgetTest, V1HierarchyWithBothControllers) {
  Self("4:cpu,memory:/a.service");
  V1("300000", "100000", "/a.service");
  V1Memory("800000000", "/a.service");
  EXPECT_EQ(ChooseThreads(0, sources_).threads, 3);
  EXPECT_EQ(MemoryLimit(sources_), 800000000);
}

TEST(LowMemoryAdviceTest, NothingWithoutALimitOrWithEnough) {
  constexpr int64_t kMiB = 1024 * 1024;
  EXPECT_EQ(LowMemoryAdvice({64, "affinity", std::nullopt}), "");
  EXPECT_EQ(LowMemoryAdvice({1, "memory limit", 450 * kMiB}), "");
  EXPECT_EQ(LowMemoryAdvice({2, "affinity", 750 * kMiB}), "");
  EXPECT_EQ(LowMemoryAdvice({8, "affinity", 2550 * kMiB}), "");
}

TEST(LowMemoryAdviceTest, NamesALimitAndAThreadCountThatFit) {
  constexpr int64_t kMiB = 1024 * 1024;
  EXPECT_EQ(LowMemoryAdvice({8, "affinity", 1024 * kMiB}),
            "The memory limit of 1024 MiB is low for 8 threads: the system can "
            "stop the worker while it optimizes images. Raise the limit to at "
            "least 2550 MiB, or start fewer threads with --num-threads 2.");
  // The advice fits the limit, and does not lead to the next warning.
  EXPECT_EQ(LowMemoryAdvice({2, "--num-threads", 1024 * kMiB}), "");
  EXPECT_NE(LowMemoryAdvice({2, "--num-threads", 128 * kMiB})
                .find("--num-threads 1."),
            std::string::npos);
}

TEST(LowMemoryAdviceTest, OneThreadCanOnlyGetMoreMemory) {
  EXPECT_EQ(LowMemoryAdvice({1, "memory limit", int64_t{384} * 1024 * 1024}),
            "The memory limit of 384 MiB is low for 1 thread: the system can "
            "stop the worker while it optimizes images. Raise the limit to at "
            "least 450 MiB.");
}

TEST(CpuBudgetSystemTest, RealSystemIsAtLeastOne) {
  EXPECT_GE(AvailableCpus().cpus, 1);
  EXPECT_GE(ChooseThreads(0).threads, 1);
}

}  // namespace
}  // namespace pagespeed
