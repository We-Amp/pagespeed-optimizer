// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#include "src/worker/cpu_budget.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <limits>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#ifdef __linux__
#include <sched.h>
#endif

namespace pagespeed {
namespace {

constexpr int64_t kUnlimited = std::numeric_limits<int64_t>::max();

bool ReadFirstLine(const std::string& path, std::string* line) {
  std::ifstream in(path);
  return in.is_open() && static_cast<bool>(std::getline(in, *line));
}

bool ParseInt64(const std::string& text, int64_t* out) {
  try {
    size_t used = 0;
    long long v = std::stoll(text, &used);
    while (used < text.size() && (text[used] == ' ' || text[used] == '\t' ||
                                  text[used] == '\r' || text[used] == '\n')) {
      ++used;
    }
    if (used != text.size()) return false;
    *out = v;
    return true;
  } catch (...) {
    return false;
  }
}

// ceil(quota / period) CPUs, or kUnlimited when there is no usable quota.
int64_t CeilCpus(int64_t quota, int64_t period) {
  if (quota <= 0 || period <= 0) return kUnlimited;
  return quota / period + (quota % period != 0);
}

// The deepest nesting that is followed.  Real hierarchies are a few levels.
constexpr size_t kMaxCgroupDepth = 32;

// The process's own path in the cgroup v2 hierarchy and in the hierarchy of
// the v1 cpu controller; empty when the process has none.
struct OwnCgroup {
  std::string v2;
  std::string v1_cpu;
};

bool HasCpuController(std::string_view controllers) {
  while (!controllers.empty()) {
    const size_t comma = controllers.find(',');
    // Exactly "cpu": cpuset and cpuacct carry no quota.
    if (controllers.substr(0, comma) == "cpu") return true;
    if (comma == std::string_view::npos) break;
    controllers.remove_prefix(comma + 1);
  }
  return false;
}

// Reads the lines "<hierarchy id>:<controllers>:<path>".  The path can hold a
// colon itself.
OwnCgroup ReadOwnCgroup(const std::string& path) {
  OwnCgroup own;
  std::ifstream in(path);
  std::string line;
  while (std::getline(in, line)) {
    const size_t first = line.find(':');
    if (first == std::string::npos) continue;
    const size_t second = line.find(':', first + 1);
    if (second == std::string::npos) continue;
    const std::string_view view(line);
    const std::string_view controllers =
        view.substr(first + 1, second - first - 1);
    if (controllers.empty() && view.substr(0, first) == "0") {
      own.v2 = line.substr(second + 1);
    } else if (HasCpuController(controllers)) {
      own.v1_cpu = line.substr(second + 1);
    }
  }
  return own;
}

// `root` and the directories below it on the way to `relative`.  Only `root`
// when the path does not stay below it: a process whose cgroup lies outside
// its cgroup namespace sees a path with "..".
std::vector<std::string> CgroupChain(const std::string& root,
                                     std::string_view relative) {
  std::vector<std::string> dirs = {root};
  while (!relative.empty()) {
    const size_t slash = relative.find('/');
    const std::string_view name = relative.substr(0, slash);
    relative.remove_prefix(slash == std::string_view::npos ? relative.size()
                                                           : slash + 1);
    if (name.empty()) continue;
    if (name == "." || name == "..") return {root};
    if (dirs.size() > kMaxCgroupDepth) break;  // the outer limits still count
    dirs.push_back(dirs.back() + "/" + std::string(name));
  }
  return dirs;
}

int64_t CgroupV2Cpus(const std::string& dir) {
  std::string line;
  if (!ReadFirstLine(dir + "/cpu.max", &line)) return kUnlimited;
  size_t space = line.find(' ');
  if (space == std::string::npos) return kUnlimited;
  int64_t quota = 0;
  int64_t period = 0;
  if (!ParseInt64(line.substr(0, space), &quota)) return kUnlimited;  // "max"
  if (!ParseInt64(line.substr(space + 1), &period)) return kUnlimited;
  return CeilCpus(quota, period);
}

int64_t CgroupV1Cpus(const std::string& dir) {
  std::string quota_text;
  std::string period_text;
  if (!ReadFirstLine(dir + "/cpu.cfs_quota_us", &quota_text) ||
      !ReadFirstLine(dir + "/cpu.cfs_period_us", &period_text)) {
    return kUnlimited;
  }
  int64_t quota = 0;
  int64_t period = 0;
  if (!ParseInt64(quota_text, &quota) || !ParseInt64(period_text, &period)) {
    return kUnlimited;
  }
  return CeilCpus(quota, period);  // quota -1 -> unlimited
}

CpuBudget QuerySystem() {
  CpuBudget base;
#ifdef __linux__
  cpu_set_t set;
  CPU_ZERO(&set);
  if (sched_getaffinity(0, sizeof(set), &set) == 0 && CPU_COUNT(&set) > 0) {
    base.cpus = CPU_COUNT(&set);
    base.source = "affinity";
    return base;
  }
#endif
  base.cpus = static_cast<int>(std::thread::hardware_concurrency());
  base.source = "hardware";
  return base;
}

}  // namespace

CpuBudget AvailableCpus(const CpuBudgetSources& sources) {
  CpuBudget budget;
  if (sources.cpu_count_override >= 0) {
    budget.cpus = sources.cpu_count_override;
    budget.source = "affinity";
  } else {
    budget = QuerySystem();
  }
  budget.cpus = std::max(budget.cpus, 1);

  const OwnCgroup own = ReadOwnCgroup(sources.proc_self_cgroup);
  int64_t v2 = kUnlimited;
  for (const std::string& dir : CgroupChain(sources.cgroup_v2_root, own.v2)) {
    v2 = std::min(v2, CgroupV2Cpus(dir));
  }
  if (v2 < budget.cpus) {
    budget.cpus = static_cast<int>(v2);
    budget.source = "cgroup v2 quota";
  }
  int64_t v1 = kUnlimited;
  for (const std::string& root : sources.cgroup_v1_roots) {
    for (const std::string& dir : CgroupChain(root, own.v1_cpu)) {
      v1 = std::min(v1, CgroupV1Cpus(dir));
    }
  }
  if (v1 < budget.cpus) {
    budget.cpus = static_cast<int>(v1);
    budget.source = "cgroup v1 quota";
  }
  budget.cpus = std::max(budget.cpus, 1);
  return budget;
}

int DefaultThreadCount(const CpuBudget& budget) {
  return std::clamp(budget.cpus, 2, 128);
}

}  // namespace pagespeed
