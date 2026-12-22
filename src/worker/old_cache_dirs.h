// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// PageSpeed 2.0 - What the daemon does with the cache directories of earlier
// generations.
//
// The default cache directory carries a generation (v<N>, kCacheDirGeneration).
// After a move to a new one the earlier directories stay behind beside it.  The
// daemon never reads them again, but a web server may still be configured for
// one.  So the daemon
//   - marks each one as retired in its shared config, so that a module that is
//     still configured for it turns the cache off instead of using a dead one;
//   - carries the saved settings (pagespeed.json) over once;
//   - removes volume files there that no process has open.
//
// All of it applies only when the daemon's own directory is named v<N> with the
// N of this build.  An older directory counts only when it is a real directory
// (no symlink) owned by the daemon's user.  When in doubt, a file stays and the
// reason is logged.  POSIX only: on Windows every function here does nothing.

#ifndef SRC_WORKER_OLD_CACHE_DIRS_H_
#define SRC_WORKER_OLD_CACHE_DIRS_H_

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace pagespeed {

// The first generation whose web-server modules all compare the published
// generation with their own before they open a volume.  Modules of an earlier
// generation do not, and one that is still configured for its old directory
// expects to find the volume there and slows requests down when it is gone.  So
// the daemon, which cannot see the web server's configuration, leaves the
// volumes of earlier generations in place.
inline constexpr int kFirstGenerationCheckedByModules = 2;

struct OldCacheDir {
  std::string path;
  int generation = 0;
};

// The older directories beside the one that holds `cache_path`, newest first.
// `self_uid` is the user the daemon runs as; the functions below take it too,
// so that a test can look at its own files as another user's.
std::vector<OldCacheDir> FindOldCacheDirs(const std::string& cache_path,
                                          uint32_t self_uid);

// The effective user id; 0 on Windows.
uint32_t EffectiveUid();

// The shared config `content` of an old directory, marked as retired: every
// line stays, except that volume_size goes and cache_dir_generation becomes
// `generation`.  The other lines matter: a module reads its access-control
// settings from this file whatever the generation.  Nullopt when
// `content` is not a shared config this build understands.
std::optional<std::string> RetiredSharedConfig(std::string_view content,
                                               int generation);

// Whether the shared config `content` is marked as retired by this build's
// generation or by a later one.
bool IsRetiredSharedConfig(std::string_view content);

enum class RetireResult : std::uint8_t {
  kRetired,         // rewritten now
  kAlreadyRetired,  // nothing to do
  kLeftAlone,       // not touched; `why` says why
};

// Marks an old directory as retired, in place and with the same mode.  Creates
// nothing: a directory without a shared config is left alone.
RetireResult RetireOldCacheDir(const std::string& dir, uint32_t self_uid,
                               std::string* why);

// When the daemon's directory has no pagespeed.json and the most recent older
// directory has one, copies it.  Never overwrites one and never removes the
// original.  Only the most recent older directory counts: settings from further
// back were not in use any more.  Returns a line to log, empty when there was
// nothing to do.  `*failed` says whether there were settings that could not be
// copied: the daemon then runs without them, and the line is an error.
std::string CarryOverConfigFile(const std::string& cache_path,
                                uint32_t self_uid, bool* failed);

// Whether the shared config `content` turns on access rules.  Any value but the
// two that modules read as off counts as on.
bool EnforcesAccessRules(std::string_view content);

// Removes the volume files in a directory that no process has open.
using VolumeReclaimer = std::function<void(const std::string& dir)>;

// Empties a retired directory (--reclaim-cache-dir, which the package scripts
// run once no web-server configuration names it).  The caller removes the
// directory itself: that takes rights on its parent.
//
// Refuses, returning false, to run as root, and to touch anything but a real
// directory of this user named v<M>, M older than this build's, whose shared
// config is marked as retired.  Otherwise removes, in this order:
//   1. the volume files, through `reclaim_volumes`; when one stays because it
//      is in use, nothing else is removed;
//   2. the files the daemon and the web-server modules write beside a volume,
//      each by its exact name;
//   3. the published key files and then the shared config, only when nothing
//      else is left.  An older module that finds a directory without a shared
//      config would open a volume there, and one that enforces access rules
//      refuses every token without the keys.
// When the shared config turns on access rules (rsl_cap_enforcement), steps 2
// and 3 are left out: a web server that is still configured for the directory,
// in a place the package scripts cannot see, takes the rules from there and
// would stop enforcing them at its next start.
// pagespeed.json is never removed: it holds the operator's settings, and a
// return to the earlier release finds them there.  Neither is any file not
// named above.  `log` gets a line for each file removed or kept in step 2 and
// 3, and one for a refusal.
bool ReclaimOldCacheDir(const std::string& dir, uint32_t self_uid,
                        const VolumeReclaimer& reclaim_volumes,
                        std::vector<std::string>* log);

}  // namespace pagespeed

#endif  // SRC_WORKER_OLD_CACHE_DIRS_H_
