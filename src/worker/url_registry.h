// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// PageSpeed 2.0 - In-Memory URL Registry
//
// Tracks all cached URLs for enumeration via the management API.
// Cyclone's cache is content-addressable (SHA-256 keys) and does not
// support URL iteration, so we maintain a bounded in-memory index.
//
// Thread-safe: accessed from worker threads (on write) and the event
// loop (on read/list).

#ifndef PAGESPEED_SRC_WORKER_URL_REGISTRY_H_
#define PAGESPEED_SRC_WORKER_URL_REGISTRY_H_

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <list>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace pagespeed {

// Bounded URL registry with LRU eviction.
//
// Record() is called on every WriteAlternate.  When the registry
// exceeds max_entries, the least-recently recorded URL is evicted.
// Uses std::list + iterator map for O(1) Record/Remove operations.
class UrlRegistry {
 public:
  explicit UrlRegistry(size_t max_entries = 500000);

  // Record a URL+hostname+scheme as cached in `site`'s keyspace (empty: the
  // unsited keyspace).  Moves to front if already present.  A non-empty site
  // is also remembered as a known site; see KnownSites().
  void Record(std::string_view url, std::string_view hostname,
              std::string_view scheme, std::string_view site = {});

  // Remove a URL+hostname+scheme in one keyspace (e.g., on purge).
  void Remove(std::string_view url, std::string_view hostname,
              std::string_view scheme, std::string_view site = {});

  // Update the cached alternate count for an already-recorded URL.
  // No-op when the URL is not currently tracked (e.g., LRU-evicted between
  // Record() and this call) — never re-inserts.  Thread-safe.
  //
  // The count is maintained by the worker on the notification (worker-pool)
  // thread so the /v1/cache/urls listing can report it without doing a
  // per-row cache chain traversal on the event-loop thread.
  void SetAlternateCount(std::string_view url, std::string_view hostname,
                         std::string_view scheme, uint32_t count,
                         std::string_view site = {});

  // Current number of tracked URLs.
  size_t size() const;

  // The site whose keyspace holds this hostname's listed URLs: set only when
  // the listed URLs of the hostname are all in one site.  Nothing when it has
  // none there (only unsited URLs, or none at all) or URLs in more than one
  // site.  Used to find a URL looked up without a site; it never names a
  // site the hostname has no listed URL in.
  std::optional<std::string> SiteForHostname(std::string_view hostname) const;

  // Check whether any URL has ever been recorded for the given hostname.
  // The set of known hostnames is never evicted, so this remains accurate
  // even after LRU eviction purges all entries for a hostname.
  bool HasHostname(std::string_view hostname) const;

  // Known sites: every non-empty site recorded since the set was last
  // cleared, up to kMaxKnownSites. Like the known hostnames they survive LRU
  // eviction and ClearAll(); only ClearKnownSites() drops them.
  bool HasSite(std::string_view site) const;
  // Sorted.
  std::vector<std::string> KnownSites() const;
  // Drops the known sites and marks the set changed, so the known-sites file
  // is rewritten as empty. Called only when the whole volume is purged.
  void ClearKnownSites();
  // Seeds the known sites from the known-sites file at start, without
  // marking the set changed.
  void LoadKnownSites(const std::vector<std::string>& sites);
  // The known sites when they changed since the last call, or nothing. For
  // the known-sites file writer.
  std::optional<std::vector<std::string>> TakeKnownSitesIfChanged();
  // Sites seen past the kMaxKnownSites cap, which were not remembered.
  uint64_t known_sites_overflow() const;

  struct Entry {
    std::string url;
    std::string hostname;
    std::string scheme;
    // The keyspace the entry was stored in; empty for the unsited one.
    std::string site;
    // Number of unique cached alternates for this URL, refreshed by the
    // worker on each notification (and on async agent-markdown writes).
    // Cached here so listing avoids a per-row cache traversal.
    uint32_t alternate_count = 0;
  };

  // Remove all entries atomically.  Returns the entries that were removed.
  std::vector<Entry> ClearAll();

  struct Page {
    std::vector<Entry> entries;
    size_t next_offset;
    bool has_more;
    size_t total;
  };

  // One row handed to the sweep (see NextSweepBatch), with the generation it
  // was last recorded at.
  struct SweepRow {
    Entry entry;
    uint64_t generation = 0;
  };

  // The next `max_rows` rows of a walk that goes round the whole registry,
  // newest to oldest, then starts again.  Rows recorded while a walk is under
  // way move to the front and wait for the next round.
  std::vector<SweepRow> NextSweepBatch(size_t max_rows);

  // The row for this URL in one keyspace, with its generation, if listed.
  std::optional<SweepRow> Find(std::string_view url, std::string_view hostname,
                               std::string_view scheme,
                               std::string_view site = {}) const;

  // The cache answered "not found" for `row`.  One such answer can be a read
  // that raced another process's write, so the first only marks the row; a
  // second, with no recording or stored answer in between, removes it.
  // Nothing happens when the row was recorded again since `row` was read, so
  // a URL stored again in the meantime stays listed.  Returns whether it
  // removed the row.
  bool NoteMiss(const SweepRow& row);

  // The cache holds `count` unique alternates for `row`: clears a miss mark
  // and stores the count, unless the row was recorded again since `row` was
  // read (the recording's own count is newer).
  void NoteStored(const SweepRow& row, uint32_t count);

  // List URLs with offset-based pagination.
  // Returns up to `limit` entries starting at `offset`.
  // When `hostname` is non-empty, only entries matching that hostname
  // are included, and when `site` is non-empty only entries of that site
  // (offset/total reflect the filtered set).
  Page List(size_t offset, size_t limit, std::string_view hostname = {},
            std::string_view site = {}) const;

 private:
  // Composite key for the map: "url\0hostname\0scheme", followed by
  // "\0site" for a non-empty site.
  static std::string MakeKey(std::string_view url, std::string_view hostname,
                             std::string_view scheme, std::string_view site);

  mutable std::mutex mutex_;
  size_t max_entries_;
  // Ordered from newest (front) to oldest (back).
  std::list<std::string> order_;

  struct MapEntry {
    Entry entry;
    std::list<std::string>::iterator order_it;
    // Bumped each time the row is recorded (see NoteMiss).
    uint64_t generation = 0;
    // The cache answered "not found" once since the last recording or
    // stored answer (see NoteMiss).
    bool missed = false;
  };
  std::unordered_map<std::string, MapEntry> entries_;

  // Erases one row and keeps the sweep position and the per-host site
  // counts in step.  Caller holds mutex_.
  void EraseLocked(std::unordered_map<std::string, MapEntry>::iterator it);

  uint64_t next_generation_ = 0;
  // Where the next sweep batch starts; end() starts a new round.
  std::list<std::string>::iterator sweep_it_ = order_.end();

  // Normalized hostname -> site -> number of listed rows of that hostname in
  // that site (non-empty sites only).  Feeds SiteForHostname.
  std::unordered_map<std::string, std::unordered_map<std::string, size_t>>
      host_site_rows_;

  // Unbounded set of all hostnames ever seen via Record().
  // Intentionally never pruned on LRU eviction or ClearAll() — the
  // cardinality is tiny (number of distinct vhosts) and a hostname
  // should remain valid for purge/reprocess even after all its entries
  // have been evicted.  Stores normalized forms (lowercase, no trailing
  // dot, default ports stripped).
  std::unordered_set<std::string> known_hostnames_;

  // Known sites (see HasSite). Bounded by kMaxKnownSites.
  std::unordered_set<std::string> known_sites_;
  bool known_sites_changed_ = false;
  uint64_t known_sites_overflow_ = 0;
};

// Background check of the registry against the cache.  The registry hears
// about URLs as they are stored, but not about every removal: a front end or
// the cache itself can drop a URL's entries without telling the worker.  The
// sweeper walks the registry a few rows at a time on its own thread, asks
// `probe` for each row whether the cache still holds an entry, removes the
// rows that have none (on the second "not found" in a row, see
// UrlRegistry::NoteMiss) and refreshes the alternate count of the others.
// Each
// step costs `batch_size` cache lookups, once per `interval`, so a full round
// takes registry size / batch_size intervals.
class UrlRegistrySweeper {
 public:
  // The number of unique alternates the cache holds for the row's URL, or
  // nothing when the cache holds no entry for it.  On any other failure,
  // return the row's own alternate_count to leave it as it is.
  using Probe =
      std::function<std::optional<uint32_t>(const UrlRegistry::Entry&)>;

  static constexpr size_t kDefaultBatchSize = 8;
  static constexpr std::chrono::milliseconds kDefaultInterval{2000};

  UrlRegistrySweeper(UrlRegistry* registry, Probe probe,
                     size_t batch_size = kDefaultBatchSize,
                     std::chrono::milliseconds interval = kDefaultInterval);
  ~UrlRegistrySweeper();

  UrlRegistrySweeper(const UrlRegistrySweeper&) = delete;
  UrlRegistrySweeper& operator=(const UrlRegistrySweeper&) = delete;

  // Starts the sweep thread; Stop() joins it.  Both may be called once each.
  void Start();
  void Stop();

  // One batch on the calling thread.  Returns the number of rows removed.
  size_t SweepOnce();

  uint64_t rows_checked() const {
    return rows_checked_.load(std::memory_order_relaxed);
  }
  uint64_t rows_removed() const {
    return rows_removed_.load(std::memory_order_relaxed);
  }

 private:
  void Run();

  UrlRegistry* const registry_;
  const Probe probe_;
  const size_t batch_size_;
  const std::chrono::milliseconds interval_;
  std::mutex mutex_;
  std::condition_variable cv_;
  bool stop_ = false;
  std::thread thread_;
  std::atomic<uint64_t> rows_checked_{0};
  std::atomic<uint64_t> rows_removed_{0};
};

}  // namespace pagespeed

#endif  // PAGESPEED_SRC_WORKER_URL_REGISTRY_H_
