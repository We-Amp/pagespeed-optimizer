// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.
//
// The cache keys of the files that pages name with an integrity hash
// (Worker::RegisterIntegrityPinnedUrl). They are kept in a file beside the
// cache, so that they are still known after a restart.

#ifndef PAGESPEED_SRC_WORKER_INTEGRITY_PIN_FILE_H_
#define PAGESPEED_SRC_WORKER_INTEGRITY_PIN_FILE_H_

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace pagespeed {

// The first line of the file. Each further line is a key with its site, or a
// site that is pinned as a whole, since when and why.
inline constexpr char kIntegrityPinFileHeader[] =
    "# pagespeed-integrity-pins v1";

// The file for the cache at `cache_path`; empty when there is none.
std::string IntegrityPinFilePath(const std::string& cache_path);

// The key of a pinned file within its site. `url` is normalized. `host` is
// empty for a file on the page's own host: that name is what the client sent,
// so such a file is pinned under every host name of the site.
std::string IntegrityPinKey(const std::string& url, const std::string& host);

// Why no CSS or JavaScript of a site is optimized. The value is in the file.
enum class IntegritySitePinReason : char {
  // Its pages name more files than are remembered for one site.
  kManyFiles = 'f',
  // The set was full, and this site had the most files in it.
  kSetFull = 'l',
  // A page has an import map that is too long to be read.
  kImportMap = 'm',
};
const char* IntegritySitePinReasonName(IntegritySitePinReason reason);

struct IntegritySitePin {
  // The site id; IntegrityPinSet::kEverySite for all of them.
  std::string site;
  // Seconds since 1970.
  int64_t since;
  IntegritySitePinReason reason;
};

// What GET /v1/stats has about the set.
struct IntegrityPinStatus {
  size_t files = 0;
  size_t max_files = 0;
  size_t max_files_per_site = 0;
  std::vector<IntegritySitePin> sites;
};

// A bounded set of keys that never gives up a file it protects. The worker
// does not hear about a page again once that has its optimized copy, so it
// cannot tell which keys are still in use, and none expires. A site with more
// than its share of keys is pinned as a whole, in place of its keys; so is the
// site with the most keys when the set is full. That makes room, and the other
// sites lose nothing. A pinned site stays pinned until the file is removed,
// for the same reason.
//
// A site is a site id (IsSiteId) or empty.
//
// All methods may be called from several threads. Contains() and Add() never
// wait for the file.
class IntegrityPinSet {
 public:
  // The site of the pin when there are more sites than fit.
  static constexpr char kEverySite[] = "*";

  IntegrityPinSet(size_t max_entries, size_t max_per_site)
      : max_entries_(max_entries), max_per_site_(max_per_site) {}
  IntegrityPinSet(const IntegrityPinSet&) = delete;
  IntegrityPinSet& operator=(const IntegrityPinSet&) = delete;

  // Reads the file at `path`, and adds to it from then on. False when the
  // file cannot be used; the set is then kept in memory only.
  bool Open(const std::string& path);

  // True for a new key: call Store() once no optimized copy of the file is
  // left. False when the key was known, or its site is pinned, now or before.
  bool Add(const std::string& key, const std::string& site);

  // Pins everything of `site`, for its import map. False when it was pinned.
  bool PinSite(const std::string& site);

  // Writes a new key to the file. False when that failed.
  bool Store(const std::string& key, const std::string& site);

  // Writes the pinned sites that the file does not have. False when that
  // failed.
  bool StoreSites();

  bool Contains(const std::string& key, const std::string& site) const;

  // The sites that were pinned since the last call, for the log.
  std::vector<IntegritySitePin> TakeNewlyPinnedSites();
  IntegrityPinStatus Status() const;

 private:
  struct Site {
    // For a site that is pinned.
    std::optional<IntegritySitePin> pin;
    // Whether the file has the pin.
    bool stored = false;
    // The ids of the keys, and whether the file may hold them: no optimized
    // copy from before is left.
    std::unordered_map<std::string, bool> keys;
  };

  // With mutex_ held.
  void Pin(const std::string& name, Site* site, IntegritySitePinReason reason);
  void MakeRoom();
  // With file_mutex_ held, and not mutex_.
  bool Append(const std::string& lines, size_t count);
  bool Rewrite();

  const size_t max_entries_;
  const size_t max_per_site_;

  mutable std::mutex mutex_;
  std::unordered_map<std::string, Site> sites_;
  // Keys and pinned sites.
  size_t entries_ = 0;
  // Set when all sites are pinned; sites_ is not used then.
  std::optional<IntegritySitePin> every_site_;
  bool every_site_stored_ = false;
  // Whether a pinned site is not in the file.
  bool sites_to_store_ = false;
  std::vector<IntegritySitePin> newly_pinned_;

  // Taken before mutex_ when both are needed.
  std::mutex file_mutex_;
  // Empty when there is no file.
  std::string path_;
  size_t lines_ = 0;
};

}  // namespace pagespeed

#endif  // PAGESPEED_SRC_WORKER_INTEGRITY_PIN_FILE_H_
