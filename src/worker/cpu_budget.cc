// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#include "src/worker/cpu_budget.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <limits>
#include <optional>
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

// Up to this limit two threads can need more memory than there is.
constexpr int64_t kMiB = 1024 * 1024;
constexpr int64_t kOneThreadMemoryLimit = 512 * kMiB;

// What a worker needs with one large photo per thread.  The documentation
// advises more, which leaves room for the largest images.
constexpr int64_t kBaseMemoryMiB = 150;
constexpr int64_t kThreadMemoryMiB = 300;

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

// The process's own path in the cgroup v2 hierarchy and in the hierarchies of
// the v1 cpu and memory controllers; empty when the process has none.
struct OwnCgroup {
  std::string v2;
  std::string v1_cpu;
  std::string v1_memory;
};

bool HasController(std::string_view controllers, std::string_view name) {
  while (!controllers.empty()) {
    const size_t comma = controllers.find(',');
    // The exact name: cpuset and cpuacct carry no CPU quota.
    if (controllers.substr(0, comma) == name) return true;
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
    } else {
      // One hierarchy can carry both controllers.
      if (HasController(controllers, "cpu")) {
        own.v1_cpu = line.substr(second + 1);
      }
      if (HasController(controllers, "memory")) {
        own.v1_memory = line.substr(second + 1);
      }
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

// Bytes, or kUnlimited for "max", a missing file or an unusable value.
int64_t ReadMemoryLimit(const std::string& path) {
  std::string line;
  int64_t bytes = 0;
  if (!ReadFirstLine(path, &line) || !ParseInt64(line, &bytes) || bytes <= 0) {
    return kUnlimited;
  }
  return bytes;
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

std::optional<int64_t> MemoryLimit(const CpuBudgetSources& sources) {
  const OwnCgroup own = ReadOwnCgroup(sources.proc_self_cgroup);
  int64_t limit = kUnlimited;
  for (const std::string& dir : CgroupChain(sources.cgroup_v2_root, own.v2)) {
    limit = std::min(limit, ReadMemoryLimit(dir + "/memory.max"));
  }
  for (const std::string& dir :
       CgroupChain(sources.cgroup_v1_memory_root, own.v1_memory)) {
    limit = std::min(limit, ReadMemoryLimit(dir + "/memory.limit_in_bytes"));
  }
  // Without a limit, cgroup v1 reports the largest multiple of the page size.
  constexpr int64_t kLargestRealLimit = int64_t{1} << 60;
  if (limit > kLargestRealLimit) return std::nullopt;
  return limit;
}

int DefaultThreadCount(const CpuBudget& budget) {
  return std::clamp(budget.cpus, 2, 128);
}

ThreadChoice ChooseThreads(int configured, const CpuBudgetSources& sources) {
  ThreadChoice choice;
  choice.memory_limit = MemoryLimit(sources);
  if (configured > 0) {
    choice.threads = configured;
    choice.source = "--num-threads";
  } else if (choice.memory_limit.has_value() &&
             *choice.memory_limit <= kOneThreadMemoryLimit) {
    choice.threads = 1;
    choice.source = "memory limit";
  } else {
    const CpuBudget budget = AvailableCpus(sources);
    choice.threads = DefaultThreadCount(budget);
    choice.source = budget.source;
  }
  return choice;
}

std::string LowMemoryAdvice(const ThreadChoice& choice) {
  if (!choice.memory_limit.has_value()) return "";
  const int64_t limit = *choice.memory_limit / kMiB;
  const int64_t needed = kBaseMemoryMiB + kThreadMemoryMiB * choice.threads;
  if (limit >= needed) return "";
  std::string advice = "The memory limit of " + std::to_string(limit) +
                       " MiB is low for " + std::to_string(choice.threads) +
                       (choice.threads == 1 ? " thread" : " threads") +
                       ": the system can stop the worker while it optimizes "
                       "images. Raise the limit to at least " +
                       std::to_string(needed) + " MiB";
  if (choice.threads > 1) {
    const int64_t fitting =
        std::max<int64_t>((limit - kBaseMemoryMiB) / kThreadMemoryMiB, 1);
    advice += ", or start fewer threads with --num-threads " +
              std::to_string(fitting);
  }
  return advice + ".";
}

}  // namespace pagespeed
