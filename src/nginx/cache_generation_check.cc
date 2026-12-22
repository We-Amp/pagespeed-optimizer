// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#include "src/nginx/cache_generation_check.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

#include "src/worker/shared_config.h"

namespace pagespeed {

int ModuleCacheDirGeneration() { return kCacheDirGeneration; }

const char* CacheGenerationStateName(CacheGenerationState state) {
  switch (state) {
    case CacheGenerationState::kMatch:
      return "match";
    case CacheGenerationState::kMismatch:
      return "mismatch";
    case CacheGenerationState::kRetired:
      return "retired";
    case CacheGenerationState::kUnknown:
      break;
  }
  return "unknown";
}

CacheGenerationVerdict EvaluateCacheGeneration(int optimizer_generation,
                                               int module_generation,
                                               bool retired_directory) {
  CacheGenerationVerdict v;
  v.module_generation = module_generation;
  if (optimizer_generation <= 0) {
    v.state = CacheGenerationState::kUnknown;
    return v;
  }
  v.optimizer_generation = optimizer_generation;
  if (optimizer_generation != module_generation) {
    v.state = CacheGenerationState::kMismatch;
  } else {
    v.state = retired_directory ? CacheGenerationState::kRetired
                                : CacheGenerationState::kMatch;
  }
  return v;
}

bool IsRetiredCacheDirectory(const std::string& cache_dir,
                             uint64_t published_volume_size,
                             int module_generation) {
  const int generation = CacheDirGenerationOf(cache_dir);
  return published_volume_size == 0 && generation > 0 &&
         generation < module_generation;
}

uint64_t VolumeSizeToAttach(int optimizer_generation,
                            uint64_t published_volume_size,
                            int module_generation) {
  return optimizer_generation == module_generation ? published_volume_size : 0;
}

std::string DescribeCacheGenerationVerdict(
    const CacheGenerationVerdict& v, CacheGenerationState previous,
    std::string_view shared_config_path) {
  const std::string module_gen = std::to_string(v.module_generation);
  const std::string path(shared_config_path);
  switch (v.state) {
    case CacheGenerationState::kMismatch: {
      const std::string opt_gen = std::to_string(v.optimizer_generation);
      const char* older = v.optimizer_generation < v.module_generation
                              ? "the optimizer is older than this module"
                              : "this module is older than the optimizer";
      return "pagespeed: cache-directory generation mismatch: this module "
             "is generation " +
             module_gen + ", the optimizer (" + path + ") is generation " +
             opt_gen + " -- " + older +
             ". They use different cache formats and would open different "
             "cache files, so the cache is DISABLED: requests pass through "
             "to the origin unoptimized, and nothing is read from, stored "
             "in, or sent to the optimizer until the generations match. "
             "Fix: upgrade the optimizer and the nginx module to the same "
             "release (packages), or run both from the same image tag "
             "(containers). Rechecked whenever the optimizer rewrites its "
             "shared config; no nginx reload needed.";
    }
    case CacheGenerationState::kRetired: {
      const std::filesystem::path old_dir =
          std::filesystem::path(path).parent_path();
      const std::string new_cache =
          (old_dir.parent_path() / ("v" + module_gen) / "cache")
              .generic_string();
      return "pagespeed: the optimizer's cache has moved: " + old_dir.string() +
             " is no longer used, so the cache is DISABLED and requests pass "
             "through to the origin unoptimized. Fix: set the cache path to " +
             new_cache + " and reload nginx.";
    }
    case CacheGenerationState::kMatch:
      if (previous == CacheGenerationState::kMismatch ||
          previous == CacheGenerationState::kRetired) {
        return "pagespeed: cache-directory generation now matches the "
               "optimizer (" +
               path + "): both are generation " + module_gen +
               "; the cache is enabled again";
      }
      return "pagespeed: cache-directory generation " + module_gen +
             " matches the optimizer (" + path + ")";
    case CacheGenerationState::kUnknown:
      break;
  }
  return "pagespeed: cannot verify the cache-directory generation: " + path +
         " states none (an optimizer older than this check, or it has not "
         "written its shared config yet). Using the cache as before; this "
         "module is generation " +
         module_gen +
         ". If the optimizer is older, upgrade both to the same release.";
}

bool CacheGenerationMonitor::Update(int optimizer_generation,
                                    bool retired_directory) {
  const CacheGenerationVerdict next = EvaluateCacheGeneration(
      optimizer_generation, module_generation_, retired_directory);
  const bool changed = !has_verdict_ || next != verdict_;
  has_verdict_ = true;
  verdict_ = next;
  if (changed) {
    log_pending_ = true;
  }
  return changed;
}

}  // namespace pagespeed
