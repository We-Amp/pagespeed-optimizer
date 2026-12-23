// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Default worker thread count that respects the CPU limit of the container or
// the systemd service.
//
// std::thread::hardware_concurrency() honours CPU affinity (cpusets) but
// ignores CFS quotas, so a container started with a CPU limit on a large host
// would size its pool for the whole host.  AvailableCpus() takes the smallest
// of the affinity count and the cgroup v2 / v1 quota.
//
// The quota is read from the process's own cgroup and every cgroup above it,
// because each of them applies.  In a container with its own cgroup namespace
// the own cgroup is the root of the hierarchy; for a systemd service it is a
// directory below it (system.slice/<unit>), and that is where CPUQuota= goes.

#ifndef SRC_WORKER_CPU_BUDGET_H_
#define SRC_WORKER_CPU_BUDGET_H_

#include <string>
#include <vector>

namespace pagespeed {

// Where the CPU count is read from.  The defaults are the real system paths;
// tests point them at fixture files.
struct CpuBudgetSources {
  // Names the process's own cgroup, one line per hierarchy.
  std::string proc_self_cgroup = "/proc/self/cgroup";
  // cgroup v2, with a cpu.max ("<quota|max> <period>") in each directory.
  std::string cgroup_v2_root = "/sys/fs/cgroup";
  // The cgroup v1 cpu controller, under the names distributions mount it at,
  // with cpu.cfs_quota_us (-1 = unlimited) and cpu.cfs_period_us in each
  // directory.
  std::vector<std::string> cgroup_v1_roots = {"/sys/fs/cgroup/cpu",
                                              "/sys/fs/cgroup/cpu,cpuacct"};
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

}  // namespace pagespeed

#endif  // SRC_WORKER_CPU_BUDGET_H_
