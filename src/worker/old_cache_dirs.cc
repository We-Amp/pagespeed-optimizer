// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#include "src/worker/old_cache_dirs.h"

#ifndef _WIN32
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#endif

#include <algorithm>
#include <charconv>
#include <filesystem>
#include <string>
#include <string_view>

#include "absl/strings/str_cat.h"
#include "lib/base/atomic_file_writer.h"
#include "src/worker/cache_dir.h"
#include "src/worker/shared_config.h"

namespace pagespeed {

namespace {

// Calls `line(raw, key, value)` for each line of a shared config, split the way
// its readers do.  `raw` excludes the newline; `key` is empty for a comment, an
// empty line and a line without '='.
template <typename Fn>
void ForEachLine(std::string_view content, Fn line) {
  while (!content.empty()) {
    const size_t eol = content.find('\n');
    const std::string_view raw = content.substr(0, eol);
    content.remove_prefix(eol == std::string_view::npos ? content.size()
                                                        : eol + 1);
    std::string_view text = raw;
    if (!text.empty() && text.back() == '\r') text.remove_suffix(1);
    const size_t eq = text.find('=');
    if (text.empty() || text.front() == '#' || eq == std::string_view::npos) {
      line(raw, std::string_view{}, std::string_view{});
    } else {
      line(raw, text.substr(0, eq), text.substr(eq + 1));
    }
  }
}

// The directory that holds `cache_path`, without a trailing separator.
std::filesystem::path CacheDirOf(const std::string& cache_path) {
  return std::filesystem::path(cache_path).parent_path().lexically_normal();
}

#ifndef _WIN32

// The size limits the readers of these files apply.
constexpr off_t kMaxSharedConfigBytes = off_t{64} * 1024;
constexpr off_t kMaxConfigFileBytes = off_t{1024} * 1024;

// ConfigFilePath() (config_file.h) names it; that target depends on the worker.
constexpr char kSettingsFile[] = "pagespeed.json";

bool IsOwnDirectory(const std::string& dir, uint32_t self_uid) {
  struct stat st;
  return ::lstat(dir.c_str(), &st) == 0 && S_ISDIR(st.st_mode) &&
         st.st_uid == static_cast<uid_t>(self_uid);
}

// The group a file created in `dir` gets.
gid_t GroupOfNewFilesIn(const std::string& dir) {
  struct stat st;
  if (::stat(dir.c_str(), &st) != 0) return ::getegid();
#ifdef __APPLE__
  return st.st_gid;
#else
  return (st.st_mode & S_ISGID) != 0 ? st.st_gid : ::getegid();
#endif
}

// Reads `path` when it is a plain file with one name, owned by `self_uid` and
// at most `max_bytes` long.  A link is not followed.  Otherwise false, with
// `error` set to the errno of a failed call (ENOENT: no such file) or 0, and
// `why` to the reason.
bool ReadOwnFile(const std::string& path, uint32_t self_uid, off_t max_bytes,
                 std::string* content, struct stat* st, int* error,
                 std::string* why) {
  *error = 0;
  // O_NONBLOCK: a FIFO under this name must not hang the start.
  const int fd =
      ::open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
  if (fd < 0) {
    *error = errno;
    *why = path + ": " + std::strerror(*error);
    return false;
  }
  bool ok = false;
  if (::fstat(fd, st) != 0) {
    *error = errno;
    *why = path + ": " + std::strerror(*error);
  } else if (!S_ISREG(st->st_mode) || st->st_nlink != 1) {
    *why = path + " is not a plain file";
  } else if (st->st_uid != static_cast<uid_t>(self_uid)) {
    *why = path + " belongs to uid " + std::to_string(st->st_uid) +
           ", not to this daemon's user";
  } else if (st->st_size > max_bytes) {
    *why = path + " is too large";
  } else {
    content->assign(static_cast<size_t>(st->st_size), '\0');
    size_t done = 0;
    while (done < content->size()) {
      const ssize_t n =
          ::read(fd, content->data() + done, content->size() - done);
      if (n < 0 && errno == EINTR) continue;
      if (n <= 0) break;
      done += static_cast<size_t>(n);
    }
    ok = done == content->size();
    if (!ok) *why = path + " could not be read";
  }
  ::close(fd);
  return ok;
}

constexpr std::string_view kSharedConfigName = "pagespeed-shared.conf";

// The name of the volume in a default cache directory.
constexpr std::string_view kVolumeName = "cache";

// The keys a module checks tokens with.  They stay as long as the shared config.
constexpr std::string_view kKeyFiles[] = {
    "pagespeed-rslcap-keys.conf",
    "pagespeed-webbotauth-keys.conf",
};

// The other files the daemon writes beside its volume, except its volumes, its
// shared config and the saved settings.  Each is also staged as "<name>.tmp".
constexpr std::string_view kRemovableFiles[] = {
    ".pagespeed-serve-stats", "cache.gen",
    "pagespeed-hosts.conf",   "pagespeed-integrity-pins.conf",
    "pagespeed-sites.conf",
};

bool IsKeyFile(std::string_view name) {
  return std::ranges::find(kKeyFiles, name) != std::ranges::end(kKeyFiles);
}

bool IsRemovableFile(std::string_view name) {
  if (name.ends_with(".tmp")) {
    name.remove_suffix(4);
    if (name == kSharedConfigName || IsKeyFile(name)) return true;
  }
  return std::ranges::find(kRemovableFiles, name) !=
         std::ranges::end(kRemovableFiles);
}

bool IsVolumeFile(std::string_view name) {
  return name == kVolumeName || name == "cache.small" ||
         name.starts_with("cache-");
}

// The names in the directory open as `dir_fd`, sorted.  False when it cannot be
// read in full.
bool ListDirectory(int dir_fd, std::vector<std::string>* names) {
  names->clear();
  const int fd = ::openat(dir_fd, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  if (fd < 0) return false;
  DIR* stream = ::fdopendir(fd);
  if (stream == nullptr) {
    ::close(fd);
    return false;
  }
  errno = 0;
  while (const struct dirent* entry = ::readdir(stream)) {
    const std::string_view name = entry->d_name;
    if (name != "." && name != "..") names->emplace_back(name);
    errno = 0;
  }
  const bool ok = errno == 0;
  ::closedir(stream);
  std::ranges::sort(*names);
  return ok;
}

// Why `name` must stay: it is not a regular file, or not owned by `self_uid`
// (unless `any_owner`).  Empty when it may go.
std::string WhyFileStays(int dir_fd, const std::string& name, uint32_t self_uid,
                         bool any_owner) {
  struct stat st;
  if (::fstatat(dir_fd, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) != 0) {
    return std::strerror(errno);
  }
  if (!S_ISREG(st.st_mode)) return "not a plain file";
  if (!any_owner && st.st_uid != static_cast<uid_t>(self_uid)) {
    return "belongs to uid " + std::to_string(st.st_uid);
  }
  return {};
}

// Steps 2 and 3 of ReclaimOldCacheDir, in the directory open as `dir_fd`.
void RemoveOwnFiles(int dir_fd, const std::string& dir, uint32_t self_uid,
                    std::vector<std::string>* log) {
  std::vector<std::string> names;
  if (!ListDirectory(dir_fd, &names)) {
    log->push_back("kept " + dir + ": it could not be listed");
    return;
  }
  for (const std::string& name : names) {
    if (IsVolumeFile(name)) {
      log->push_back(absl::StrCat("kept ", dir, ": ", name,
                                  " is in use or could not be checked"));
      return;
    }
  }
  const auto remove = [&](const std::string& name, bool any_owner) {
    std::string why = WhyFileStays(dir_fd, name, self_uid, any_owner);
    if (why.empty() && ::unlinkat(dir_fd, name.c_str(), 0) != 0) {
      why = std::strerror(errno);
    }
    log->push_back(why.empty() ? "removed " + dir + "/" + name
                               : "kept " + dir + "/" + name + ": " + why);
  };
  for (const std::string& name : names) {
    if (IsSharedSiteRecordEntry(name, std::string(kVolumeName))) {
      remove(name, /*any_owner=*/true);
    } else if (IsRemovableFile(name)) {
      remove(name, /*any_owner=*/false);
    }
  }
  if (!ListDirectory(dir_fd, &names)) return;
  // The rest goes together or not at all.
  bool complete = true;
  for (const std::string& name : names) {
    std::string why;
    if (name == kSettingsFile) {
      why = "saved settings";
    } else if (name == kSharedConfigName || IsKeyFile(name)) {
      why = WhyFileStays(dir_fd, name, self_uid, /*any_owner=*/false);
      if (why.empty()) continue;
    } else {
      why = "not a file the optimizer removes";
    }
    complete = false;
    log->push_back(absl::StrCat("kept ", dir, "/", name, ": ", why));
  }
  if (!complete) return;
  for (const std::string& name : names) {
    if (IsKeyFile(name)) remove(name, /*any_owner=*/false);
  }
  if (ListDirectory(dir_fd, &names) && names.size() == 1 &&
      names.front() == kSharedConfigName) {
    remove(names.front(), /*any_owner=*/false);
  }
}

#endif  // !_WIN32

}  // namespace

uint32_t EffectiveUid() {
#ifdef _WIN32
  return 0;
#else
  return static_cast<uint32_t>(::geteuid());
#endif
}

std::vector<OldCacheDir> FindOldCacheDirs(const std::string& cache_path,
                                          uint32_t self_uid) {
  std::vector<OldCacheDir> dirs;
#ifdef _WIN32
  (void)cache_path;
  (void)self_uid;
#else
  const std::filesystem::path own = CacheDirOf(cache_path);
  if (CacheDirGenerationOf(own.string()) != kCacheDirGeneration) return dirs;
  for (int generation = kCacheDirGeneration - 1; generation > 0; --generation) {
    const std::string dir =
        (own.parent_path() / ("v" + std::to_string(generation))).string();
    if (IsOwnDirectory(dir, self_uid)) dirs.push_back({dir, generation});
  }
#endif
  return dirs;
}

std::optional<std::string> RetiredSharedConfig(std::string_view content,
                                               int generation) {
  if (content.find('\0') != std::string_view::npos) return std::nullopt;
  std::string retired;
  int version = 0;
  bool understood = true;
  ForEachLine(content, [&](std::string_view raw, std::string_view key,
                           std::string_view value) {
    if (key == "version") {
      version = ParseCacheDirGeneration(value);
      understood = understood && version > 0 && version <= kSharedConfigVersion;
    }
    if (key == "volume_size" || key == "cache_dir_generation") return;
    retired += raw;
    retired += '\n';
  });
  if (version == 0 || !understood) return std::nullopt;
  retired += "cache_dir_generation=" + std::to_string(generation) + "\n";
  return retired;
}

bool IsRetiredSharedConfig(std::string_view content) {
  int generation = 0;
  bool publishes_size = false;
  ForEachLine(content, [&](std::string_view /*raw*/, std::string_view key,
                           std::string_view value) {
    if (key == "cache_dir_generation")
      generation = ParseCacheDirGeneration(value);
    if (key == "volume_size") publishes_size = true;
  });
  return generation >= kCacheDirGeneration && !publishes_size;
}

bool EnforcesAccessRules(std::string_view content) {
  bool enforces = false;
  ForEachLine(content, [&](std::string_view /*raw*/, std::string_view key,
                           std::string_view value) {
    if (key == "rsl_cap_enforcement" && value != "false" && value != "0") {
      enforces = true;
    }
  });
  return enforces;
}

RetireResult RetireOldCacheDir(const std::string& dir, uint32_t self_uid,
                               std::string* why) {
#ifdef _WIN32
  (void)dir;
  (void)self_uid;
  *why = "not supported on Windows";
  return RetireResult::kLeftAlone;
#else
  if (!IsOwnDirectory(dir, self_uid)) {
    *why = dir + " is not a directory of this daemon's user";
    return RetireResult::kLeftAlone;
  }
  const std::string path = SharedConfigFilePath(dir + "/cache");
  std::string content;
  struct stat st;
  int error = 0;
  if (!ReadOwnFile(path, self_uid, kMaxSharedConfigBytes, &content, &st, &error,
                   why)) {
    return RetireResult::kLeftAlone;
  }
  if (IsRetiredSharedConfig(content)) return RetireResult::kAlreadyRetired;
  const std::optional<std::string> retired =
      RetiredSharedConfig(content, kCacheDirGeneration);
  if (!retired) {
    *why = path + " is not a shared configuration this daemon understands";
    return RetireResult::kLeftAlone;
  }
  // The web server reads the file through its group, so a rewritten file that
  // gets another one would take its settings away.  The group cannot be set
  // here: the packaged unit does not allow the chown calls.
  if ((st.st_mode & S_IROTH) == 0 && st.st_gid != GroupOfNewFilesIn(dir)) {
    *why = path + " has another group than a new file there would get";
    return RetireResult::kLeftAlone;
  }
  if (!AtomicWriteFile(path, *retired, static_cast<int>(st.st_mode & 0777))) {
    *why = path + " could not be rewritten: " + std::strerror(errno);
    return RetireResult::kLeftAlone;
  }
  return RetireResult::kRetired;
#endif
}

std::string CarryOverConfigFile(const std::string& cache_path,
                                uint32_t self_uid, bool* failed) {
  *failed = false;
#ifdef _WIN32
  (void)cache_path;
  (void)self_uid;
  return {};
#else
  const std::filesystem::path own = CacheDirOf(cache_path);
  if (CacheDirGenerationOf(own.string()) != kCacheDirGeneration ||
      !IsOwnDirectory(own.string(), self_uid)) {
    return {};
  }
  const std::string target = (own / kSettingsFile).string();
  struct stat st;
  if (::lstat(target.c_str(), &st) == 0 || errno != ENOENT) return {};

  // The most recent older directory, whatever its state.
  for (int generation = kCacheDirGeneration - 1; generation > 0; --generation) {
    const std::string dir =
        (own.parent_path() / ("v" + std::to_string(generation))).string();
    if (::lstat(dir.c_str(), &st) != 0) {
      if (errno == ENOENT) continue;
      return {};
    }
    const std::string source = dir + "/" + kSettingsFile;
    const auto fail = [&](std::string_view why) {
      *failed = true;
      return absl::StrCat(
          "Saved settings were not carried over from ", source, " to ", target,
          ": ", why,
          ". The daemon runs with default settings: settings saved in the "
          "admin console or through the API, access rules "
          "(rsl_cap_enforcement) included, are NOT in force. Copy the file by "
          "hand, as the daemon's user, then restart the daemon");
    };
    std::string content;
    int error = 0;
    std::string why;
    if (!IsOwnDirectory(dir, self_uid)) {
      if (::lstat(source.c_str(), &st) != 0) return {};
      return fail(dir + " is not a directory of this daemon's user");
    }
    if (!ReadOwnFile(source, self_uid, kMaxConfigFileBytes, &content, &st,
                     &error, &why)) {
      return error == ENOENT ? std::string() : fail(why);
    }
    // Written in full under another name first, then linked: linking fails when
    // the target has appeared meanwhile, where a rename would replace it.
    const std::string staged = target + ".carry-over";
    if (!AtomicWriteFile(staged, content,
                         static_cast<int>(st.st_mode & 0777))) {
      return fail(std::strerror(errno));
    }
    const bool linked = ::link(staged.c_str(), target.c_str()) == 0;
    const int link_error = errno;
    ::unlink(staged.c_str());
    if (!linked) {
      return link_error == EEXIST ? std::string()
                                  : fail(std::strerror(link_error));
    }
    return absl::StrCat("Saved settings carried over from ", source, " to ",
                        target);
  }
  return {};
#endif
}

bool ReclaimOldCacheDir(const std::string& dir, uint32_t self_uid,
                        const VolumeReclaimer& reclaim_volumes,
                        std::vector<std::string>* log) {
#ifdef _WIN32
  (void)self_uid;
  (void)reclaim_volumes;
  log->push_back("refused " + dir + ": not supported on Windows");
  return false;
#else
  const auto refuse = [&](const std::string& why) {
    log->push_back("refused " + dir + ": " + why);
    return false;
  };
  if (self_uid == 0)
    return refuse("run this as the daemon's user, not as root");
  // Without a trailing slash, which would make the open below follow a link.
  std::filesystem::path path = std::filesystem::path(dir).lexically_normal();
  if (!path.has_filename()) path = path.parent_path();
  const std::string clean = path.string();
  const int generation = CacheDirGenerationOf(clean);
  if (generation == 0 || generation >= kCacheDirGeneration) {
    return refuse("not the cache directory of an earlier generation");
  }
  const int dir_fd =
      ::open(clean.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
  if (dir_fd < 0) return refuse(std::strerror(errno));
  struct stat st;
  bool own =
      ::fstat(dir_fd, &st) == 0 && st.st_uid == static_cast<uid_t>(self_uid);
  std::string content;
  int error = 0;
  std::string why = "it does not belong to this user";
  own =
      own && ReadOwnFile(clean + "/" + std::string(kSharedConfigName), self_uid,
                         kMaxSharedConfigBytes, &content, &st, &error, &why);
  if (own && !IsRetiredSharedConfig(content)) {
    own = false;
    why = "its shared config is not marked as retired";
  }
  if (!own) {
    ::close(dir_fd);
    return refuse(why);
  }
  reclaim_volumes(clean);
  if (EnforcesAccessRules(content)) {
    log->push_back("kept " + clean +
                   ": its shared config turns on access rules "
                   "(rsl_cap_enforcement), which a web server that is still "
                   "configured for it needs; delete it by hand when none is");
  } else {
    RemoveOwnFiles(dir_fd, clean, self_uid, log);
  }
  ::close(dir_fd);
  return true;
#endif
}

}  // namespace pagespeed
