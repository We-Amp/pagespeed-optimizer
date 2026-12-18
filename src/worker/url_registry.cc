// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// PageSpeed 2.0 - In-Memory URL Registry Implementation

#include "src/worker/url_registry.h"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <utility>

#include "lib/classify/hostname.h"
#include "src/worker/known_sites.h"

namespace pagespeed {

UrlRegistry::UrlRegistry(size_t max_entries)
    : max_entries_(std::max(max_entries, size_t{1})) {}

std::string UrlRegistry::MakeKey(std::string_view url,
                                 std::string_view hostname,
                                 std::string_view scheme,
                                 std::string_view site) {
  std::string key;
  key.reserve(url.size() + 1 + hostname.size() + 1 + scheme.size() + 1 +
              site.size());
  key.append(url);
  key.push_back('\0');
  key.append(hostname);
  key.push_back('\0');
  key.append(scheme);
  if (!site.empty()) {
    key.push_back('\0');
    key.append(site);
  }
  return key;
}

void UrlRegistry::Record(std::string_view url, std::string_view hostname,
                         std::string_view scheme, std::string_view site) {
  std::string key = MakeKey(url, hostname, scheme, site);
  std::lock_guard<std::mutex> lock(mutex_);

  if (!site.empty() && !known_sites_.contains(std::string(site))) {
    if (known_sites_.size() < kMaxKnownSites) {
      known_sites_.emplace(site);
      known_sites_changed_ = true;
    } else {
      ++known_sites_overflow_;
    }
  }

  auto it = entries_.find(key);
  if (it != entries_.end()) {
    // Move to front of LRU order (O(1) splice).  A row the sweep is about to
    // reach moves out of its way: the sweep goes on with the next one.
    if (sweep_it_ == it->second.order_it) ++sweep_it_;
    order_.splice(order_.begin(), order_, it->second.order_it);
    it->second.generation = ++next_generation_;
    it->second.missed = false;
    return;
  }

  // Evict oldest if at capacity.
  while (!order_.empty() && order_.size() >= max_entries_) {
    auto oldest = entries_.find(order_.back());
    if (oldest == entries_.end()) {
      // Cannot happen while the list and the map agree; never spin on it.
      if (sweep_it_ == std::prev(order_.end())) sweep_it_ = order_.end();
      order_.pop_back();
      continue;
    }
    EraseLocked(oldest);
  }

  order_.push_front(key);
  entries_[key] = MapEntry{
      .entry = Entry{std::string(url), std::string(hostname),
                     std::string(scheme), std::string(site)},
      .order_it = order_.begin(),
      .generation = ++next_generation_,
  };

  std::string normalized_host = NormalizeHostname(hostname);
  if (!site.empty()) ++host_site_rows_[normalized_host][std::string(site)];
  known_hostnames_.emplace(std::move(normalized_host));
}

void UrlRegistry::EraseLocked(
    std::unordered_map<std::string, MapEntry>::iterator it) {
  if (it == entries_.end()) return;
  const Entry& entry = it->second.entry;
  if (!entry.site.empty()) {
    auto host = host_site_rows_.find(NormalizeHostname(entry.hostname));
    if (host != host_site_rows_.end()) {
      auto site = host->second.find(entry.site);
      if (site != host->second.end() && --site->second == 0) {
        host->second.erase(site);
        if (host->second.empty()) host_site_rows_.erase(host);
      }
    }
  }
  if (sweep_it_ == it->second.order_it) ++sweep_it_;
  order_.erase(it->second.order_it);
  entries_.erase(it);
}

void UrlRegistry::Remove(std::string_view url, std::string_view hostname,
                         std::string_view scheme, std::string_view site) {
  std::string key = MakeKey(url, hostname, scheme, site);
  std::lock_guard<std::mutex> lock(mutex_);

  EraseLocked(entries_.find(key));
}

std::optional<UrlRegistry::SweepRow> UrlRegistry::Find(
    std::string_view url, std::string_view hostname, std::string_view scheme,
    std::string_view site) const {
  std::string key = MakeKey(url, hostname, scheme, site);
  std::lock_guard<std::mutex> lock(mutex_);
  auto it = entries_.find(key);
  if (it == entries_.end()) return std::nullopt;
  return SweepRow{it->second.entry, it->second.generation};
}

bool UrlRegistry::NoteMiss(const SweepRow& row) {
  std::string key = MakeKey(row.entry.url, row.entry.hostname, row.entry.scheme,
                            row.entry.site);
  std::lock_guard<std::mutex> lock(mutex_);
  auto it = entries_.find(key);
  if (it == entries_.end() || it->second.generation != row.generation) {
    return false;
  }
  if (!it->second.missed) {
    it->second.missed = true;
    return false;
  }
  EraseLocked(it);
  return true;
}

void UrlRegistry::NoteStored(const SweepRow& row, uint32_t count) {
  std::string key = MakeKey(row.entry.url, row.entry.hostname, row.entry.scheme,
                            row.entry.site);
  std::lock_guard<std::mutex> lock(mutex_);
  auto it = entries_.find(key);
  if (it == entries_.end() || it->second.generation != row.generation) {
    return;
  }
  it->second.missed = false;
  it->second.entry.alternate_count = count;
}

std::vector<UrlRegistry::SweepRow> UrlRegistry::NextSweepBatch(
    size_t max_rows) {
  std::vector<SweepRow> out;
  std::lock_guard<std::mutex> lock(mutex_);
  if (sweep_it_ == order_.end()) sweep_it_ = order_.begin();
  out.reserve(std::min(max_rows, order_.size()));
  while (out.size() < max_rows && sweep_it_ != order_.end()) {
    const MapEntry& map_entry = entries_.at(*sweep_it_);
    out.push_back(SweepRow{map_entry.entry, map_entry.generation});
    ++sweep_it_;
  }
  return out;
}

std::optional<std::string> UrlRegistry::SiteForHostname(
    std::string_view hostname) const {
  if (hostname.empty()) return std::nullopt;
  const std::string normalized = NormalizeHostname(hostname);
  std::lock_guard<std::mutex> lock(mutex_);
  auto it = host_site_rows_.find(normalized);
  if (it == host_site_rows_.end() || it->second.size() != 1) {
    return std::nullopt;
  }
  return it->second.begin()->first;
}

void UrlRegistry::SetAlternateCount(std::string_view url,
                                    std::string_view hostname,
                                    std::string_view scheme, uint32_t count,
                                    std::string_view site) {
  std::string key = MakeKey(url, hostname, scheme, site);
  std::lock_guard<std::mutex> lock(mutex_);

  auto it = entries_.find(key);
  if (it == entries_.end()) return;  // evicted / never recorded: skip.

  it->second.entry.alternate_count = count;
}

std::vector<UrlRegistry::Entry> UrlRegistry::ClearAll() {
  std::lock_guard<std::mutex> lock(mutex_);
  std::vector<Entry> result;
  result.reserve(entries_.size());
  for (const auto& [key, map_entry] : entries_) {
    result.push_back(map_entry.entry);
  }
  entries_.clear();
  order_.clear();
  sweep_it_ = order_.end();
  host_site_rows_.clear();
  return result;
}

size_t UrlRegistry::size() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return entries_.size();
}

bool UrlRegistry::HasHostname(std::string_view hostname) const {
  std::lock_guard<std::mutex> lock(mutex_);
  // std::unordered_set has no heterogeneous lookup, so we construct a
  // temporary std::string.  This is cold-path only (management API).
  return known_hostnames_.contains(std::string(hostname));
}

bool UrlRegistry::HasSite(std::string_view site) const {
  std::lock_guard<std::mutex> lock(mutex_);
  return known_sites_.contains(std::string(site));
}

std::vector<std::string> UrlRegistry::KnownSites() const {
  std::vector<std::string> out;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    out.assign(known_sites_.begin(), known_sites_.end());
  }
  std::sort(out.begin(), out.end());
  return out;
}

void UrlRegistry::ClearKnownSites() {
  std::lock_guard<std::mutex> lock(mutex_);
  known_sites_.clear();
  known_sites_changed_ = true;
}

void UrlRegistry::LoadKnownSites(const std::vector<std::string>& sites) {
  std::lock_guard<std::mutex> lock(mutex_);
  for (const std::string& site : sites) {
    if (known_sites_.size() >= kMaxKnownSites) break;
    known_sites_.insert(site);
  }
}

std::optional<std::vector<std::string>> UrlRegistry::TakeKnownSitesIfChanged() {
  std::vector<std::string> out;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!known_sites_changed_) return std::nullopt;
    known_sites_changed_ = false;
    out.assign(known_sites_.begin(), known_sites_.end());
  }
  std::sort(out.begin(), out.end());
  return out;
}

uint64_t UrlRegistry::known_sites_overflow() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return known_sites_overflow_;
}

UrlRegistry::Page UrlRegistry::List(size_t offset, size_t limit,
                                    std::string_view hostname,
                                    std::string_view site) const {
  std::lock_guard<std::mutex> lock(mutex_);

  Page page;

  if (hostname.empty() && site.empty()) {
    // Unfiltered: fast path using positional offset.
    page.total = order_.size();
    if (offset >= order_.size()) {
      page.next_offset = order_.size();
      page.has_more = false;
      return page;
    }

    auto it = order_.begin();
    std::advance(it, offset);

    size_t remaining = order_.size() - offset;
    size_t to_read = std::min(limit, remaining);
    page.entries.reserve(to_read);

    for (size_t count = 0; count < to_read && it != order_.end();
         ++it, ++count) {
      auto map_it = entries_.find(*it);
      if (map_it != entries_.end()) {
        page.entries.push_back(map_it->second.entry);
      }
    }

    page.next_offset = offset + to_read;
    page.has_more = page.next_offset < order_.size();
    return page;
  }

  // Filtered by hostname and/or site: scan the full list, count matches, skip to
  // offset, then collect up to limit entries.
  size_t matched = 0;
  page.entries.reserve(std::min(limit, size_t{128}));

  for (const auto& key : order_) {
    auto map_it = entries_.find(key);
    if (map_it == entries_.end()) continue;
    if (!hostname.empty() && map_it->second.entry.hostname != hostname) {
      continue;
    }
    if (!site.empty() && map_it->second.entry.site != site) continue;

    if (matched >= offset && page.entries.size() < limit) {
      page.entries.push_back(map_it->second.entry);
    }
    ++matched;
  }

  page.total = matched;
  page.next_offset = offset + page.entries.size();
  page.has_more = page.next_offset < matched;
  return page;
}

UrlRegistrySweeper::UrlRegistrySweeper(UrlRegistry* registry, Probe probe,
                                       size_t batch_size,
                                       std::chrono::milliseconds interval)
    : registry_(registry),
      probe_(std::move(probe)),
      batch_size_(std::max(batch_size, size_t{1})),
      interval_(interval) {}

UrlRegistrySweeper::~UrlRegistrySweeper() { Stop(); }

void UrlRegistrySweeper::Start() {
  if (thread_.joinable()) return;
  thread_ = std::thread([this] { Run(); });
}

void UrlRegistrySweeper::Stop() {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    stop_ = true;
  }
  cv_.notify_all();
  if (thread_.joinable()) thread_.join();
}

size_t UrlRegistrySweeper::SweepOnce() {
  size_t removed = 0;
  for (const UrlRegistry::SweepRow& row :
       registry_->NextSweepBatch(batch_size_)) {
    const std::optional<uint32_t> count = probe_(row.entry);
    rows_checked_.fetch_add(1, std::memory_order_relaxed);
    if (!count.has_value()) {
      if (registry_->NoteMiss(row)) ++removed;
    } else {
      registry_->NoteStored(row, *count);
    }
  }
  rows_removed_.fetch_add(removed, std::memory_order_relaxed);
  return removed;
}

void UrlRegistrySweeper::Run() {
  std::unique_lock<std::mutex> lock(mutex_);
  while (!stop_) {
    if (cv_.wait_for(lock, interval_, [this] { return stop_; })) break;
    lock.unlock();
    SweepOnce();
    lock.lock();
  }
}

}  // namespace pagespeed
