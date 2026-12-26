// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Default worker thread count that respects the CPU limit and the memory limit
// of the container or the systemd service.
//
// std::thread::hardware_concurrency() honours CPU affinity (cpusets) but
// ignores CFS quotas, so a container started with a CPU limit on a large host
// would size its pool for the whole host.  AvailableCpus() takes the smallest
// of the affinity count and the cgroup v2 / v1 quota.
//
// The quota is read from the process's own cgroup and every cgroup above it,
// because each of them applies.  In a container with its own cgroup namespace
// the own cgroup is the root of the hierarchy; for a systemd service it is a
// directory below it (system.slice/<unit>), and that is where CPUQuota= and
// MemoryMax= go.  The memory limit is read the same way.

#ifndef SRC_WORKER_CPU_BUDGET_H_
#define SRC_WORKER_CPU_BUDGET_H_

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace pagespeed {

// Where the CPU count and the memory limit are read from.  The defaults are the
// real system paths; tests point them at fixture files.
struct CpuBudgetSources {
  // Names the process's own cgroup, one line per hierarchy.
  std::string proc_self_cgroup = "/proc/self/cgroup";
  // cgroup v2, with a cpu.max ("<quota|max> <period>") and a memory.max (bytes
  // or "max") in each directory.
  std::string cgroup_v2_root = "/sys/fs/cgroup";
  // The cgroup v1 cpu controller, under the names distributions mount it at,
  // with cpu.cfs_quota_us (-1 = unlimited) and cpu.cfs_period_us in each
  // directory.
  std::vector<std::string> cgroup_v1_roots = {"/sys/fs/cgroup/cpu",
                                              "/sys/fs/cgroup/cpu,cpuacct"};
  // The cgroup v1 memory controller, with a memory.limit_in_bytes in each
  // directory.
  std::string cgroup_v1_memory_root = "/sys/fs/cgroup/memory";
  // CPU count to use instead of querying the system (affinity, falling back
  // to hardware_concurrency); a negative value means "query the system".
  int cpu_count_override = -1;
};

struct CpuBudget {
  int cpus = 1;                     // Never below 1.
  const char* source = "hardware";  // "affinity", "cgroup v2 quota",
                                    // "cgroup v1 quota" or "hardware".
};

// The effective CPU count and the source that set it.  A quota wins only when
// it is strictly smaller than the affinity/hardware count.
CpuBudget AvailableCpus(const CpuBudgetSources& sources = {});

// The default pool size: AvailableCpus() clamped to [2, 128].
int DefaultThreadCount(const CpuBudget& budget);

// The smallest memory limit in bytes that applies to the process, from its own
// cgroup and every cgroup above it; empty when there is none.
std::optional<int64_t> MemoryLimit(const CpuBudgetSources& sources = {});

struct ThreadChoice {
  int threads = 1;
  const char* source = "hardware";      // "--num-threads", "memory limit" or a
                                        // CpuBudget source.
  std::optional<int64_t> memory_limit;  // In bytes.
};

// The pool size to use: `configured` when it is above 0.  Otherwise one thread
// with a memory limit of 512 MiB or less, else DefaultThreadCount().
ThreadChoice ChooseThreads(int configured,
                           const CpuBudgetSources& sources = {});

// What to do when the memory limit is low for the number of threads; empty when
// it is not, or when there is no limit.
std::string LowMemoryAdvice(const ThreadChoice& choice);

}  // namespace pagespeed

#endif  // SRC_WORKER_CPU_BUDGET_H_
