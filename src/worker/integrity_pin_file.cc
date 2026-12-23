// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

#include "src/worker/integrity_pin_file.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <optional>
#include <span>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "lib/base/atomic_file_writer.h"
#include "sha256.hpp"

namespace pagespeed {

namespace {

// Lines are "k <id> <site>" for a key and "s <site> <since> <reason>" for a
// site. An id is a hash, so the size of the file does not depend on the length
// of URLs.
constexpr char kKeyLine = 'k';
constexpr char kSiteLine = 's';
constexpr size_t kIdLength = 32;
// In the file, for the site without an id.
constexpr std::string_view kNoSite = "-";
constexpr std::streamoff kMaxFileSize = std::streamoff{64} * 1024 * 1024;

std::string IdOf(std::string_view name) {
  constexpr char kHex[] = "0123456789abcdef";
  const auto digest = cyclone::crypto::SHA256::hash(
      std::as_bytes(std::span<const char>(name.data(), name.size())));
  std::string id;
  id.reserve(kIdLength);
  for (size_t i = 0; i < kIdLength / 2; ++i) {
    const auto byte = std::to_integer<unsigned>(digest[i]);
    id += kHex[byte >> 4];
    id += kHex[byte & 15];
  }
  return id;
}

std::string KeyLine(const std::string& id, const std::string& site) {
  std::string line(1, kKeyLine);
  line.append(1, ' ').append(id).append(1, ' ');
  line.append(site.empty() ? kNoSite : site).append(1, '\n');
  return line;
}

std::string SiteLine(const IntegritySitePin& pin) {
  std::string line(1, kSiteLine);
  line.append(1, ' ').append(pin.site.empty() ? kNoSite : pin.site);
  line.append(1, ' ').append(std::to_string(pin.since)).append(1, ' ');
  line.append(1, static_cast<char>(pin.reason)).append(1, '\n');
  return line;
}

// The text up to the next space or the end, which is removed.
std::string TakeWord(std::string_view* line) {
  const size_t end = std::min(line->find(' '), line->size());
  std::string word(line->substr(0, end));
  line->remove_prefix(std::min(end + 1, line->size()));
  return word;
}

std::string SiteFromFile(const std::string& word) {
  return word == kNoSite ? std::string() : word;
}

std::optional<IntegritySitePin> SitePinFromLine(std::string_view line) {
  IntegritySitePin pin{};
  const std::string site = TakeWord(&line);
  const std::string since = TakeWord(&line);
  if (site.empty() || line.size() != 1) return std::nullopt;
  pin.site = SiteFromFile(site);
  const char* end = since.data() + since.size();
  const auto parsed = std::from_chars(since.data(), end, pin.since);
  if (parsed.ec != std::errc() || parsed.ptr != end) return std::nullopt;
  pin.reason = static_cast<IntegritySitePinReason>(line[0]);
  return pin;
}

bool IsId(std::string_view text) {
  return text.size() == kIdLength &&
         text.find_first_not_of("0123456789abcdef") == std::string_view::npos;
}

int64_t Now() {
  return std::chrono::duration_cast<std::chrono::seconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

}  // namespace

std::string IntegrityPinFilePath(const std::string& cache_path) {
  if (cache_path.empty()) return {};
  const std::filesystem::path path(cache_path);
  return (path.parent_path() / "pagespeed-integrity-pins.conf").string();
}

std::string IntegrityPinKey(const std::string& url, const std::string& host) {
  // No host name has a line end.
  return host + '\n' + url;
}

const char* IntegritySitePinReasonName(IntegritySitePinReason reason) {
  switch (reason) {
    case IntegritySitePinReason::kManyFiles:
      return "many_files";
    case IntegritySitePinReason::kSetFull:
      return "list_full";
    case IntegritySitePinReason::kImportMap:
      return "import_map_too_long";
  }
  return "unknown";
}

bool IntegrityPinSet::Open(const std::string& path) {
  std::lock_guard<std::mutex> file_lock(file_mutex_);
  std::error_code error;
  std::string content;
  if (std::filesystem::exists(path, error)) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const std::streamoff size =
        file.is_open() ? std::streamoff{file.tellg()} : std::streamoff{-1};
    if (size < 0 || size > kMaxFileSize) return false;
    content.resize(static_cast<size_t>(size));
    file.seekg(0, std::ios::beg);
    if (size > 0 && !file.read(content.data(), size)) return false;
  } else if (error) {
    return false;
  }

  {
    std::lock_guard<std::mutex> lock(mutex_);
    std::string_view rest(content);
    // A last line without its end was cut off by a crash or a full disk.
    for (bool header = true;; header = false) {
      const size_t end = rest.find('\n');
      if (end == std::string_view::npos) break;
      const std::string_view line = rest.substr(0, end);
      rest.remove_prefix(end + 1);
      if (header) {
        if (line != kIntegrityPinFileHeader) break;
        continue;
      }
      if (line.size() < 2 || line[1] != ' ') continue;
      std::string_view words = line.substr(2);
      if (line[0] == kSiteLine) {
        std::optional<IntegritySitePin> pin = SitePinFromLine(words);
        if (!pin.has_value()) continue;
        if (pin->site == kEverySite) {
          every_site_ = std::move(pin);
          continue;
        }
        Site& site = sites_[pin->site];
        Pin(pin->site, &site, pin->reason);
        site.pin->since = pin->since;
      } else if (line[0] == kKeyLine) {
        const std::string id = TakeWord(&words);
        const std::string name = TakeWord(&words);
        if (!IsId(id) || name.empty() || !words.empty()) continue;
        Site& site = sites_[SiteFromFile(name)];
        if (!site.pin && site.keys.emplace(id, true).second) ++entries_;
      }
    }
    if (every_site_) {
      sites_ = {};
      entries_ = 0;
    }
    for (auto& [name, site] : sites_) {
      if (site.keys.size() > max_per_site_) {
        Pin(name, &site, IntegritySitePinReason::kManyFiles);
      }
    }
    while (!every_site_ && entries_ > max_entries_) MakeRoom();
    newly_pinned_.clear();
  }
  path_ = path;
  if (!Rewrite()) {
    path_.clear();
    return false;
  }
  return true;
}

bool IntegrityPinSet::Add(const std::string& key, const std::string& site) {
  const std::string id = IdOf(key);
  std::lock_guard<std::mutex> lock(mutex_);
  if (every_site_) return false;
  Site& entry = sites_[site];
  if (entry.pin || entry.keys.contains(id)) return false;
  entry.keys.emplace(id, false);
  ++entries_;
  if (entry.keys.size() > max_per_site_) {
    Pin(site, &entry, IntegritySitePinReason::kManyFiles);
  }
  while (!every_site_ && entries_ > max_entries_) MakeRoom();
  return !every_site_ && !entry.pin;
}

bool IntegrityPinSet::PinSite(const std::string& site) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (every_site_) return false;
  Site& entry = sites_[site];
  if (entry.pin) return false;
  Pin(site, &entry, IntegritySitePinReason::kImportMap);
  while (!every_site_ && entries_ > max_entries_) MakeRoom();
  return true;
}

bool IntegrityPinSet::Store(const std::string& key, const std::string& site) {
  const std::string id = IdOf(key);
  std::lock_guard<std::mutex> file_lock(file_mutex_);
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = sites_.find(site);
    if (it == sites_.end()) return true;
    const auto entry = it->second.keys.find(id);
    // The site was pinned since.
    if (entry == it->second.keys.end()) return true;
    entry->second = true;
  }
  return Append(KeyLine(id, site), 1);
}

bool IntegrityPinSet::StoreSites() {
  std::lock_guard<std::mutex> file_lock(file_mutex_);
  std::vector<std::string> names;
  std::string lines;
  bool every_site = false;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (every_site_) {
      if (every_site_stored_) return true;
      every_site = true;
      lines = SiteLine(*every_site_);
    } else {
      if (!sites_to_store_) return true;
      for (const auto& [name, site] : sites_) {
        if (!site.pin || site.stored) continue;
        names.push_back(name);
        lines += SiteLine(*site.pin);
      }
    }
  }
  if (!Append(lines, every_site ? 1 : names.size())) return false;
  std::lock_guard<std::mutex> lock(mutex_);
  if (every_site) {
    every_site_stored_ = true;
    return true;
  }
  for (const std::string& name : names) {
    if (const auto it = sites_.find(name); it != sites_.end()) {
      it->second.stored = true;
    }
  }
  sites_to_store_ = std::ranges::any_of(sites_, [](const auto& site) {
    return site.second.pin && !site.second.stored;
  });
  return true;
}

bool IntegrityPinSet::Contains(const std::string& key,
                               const std::string& site) const {
  const std::string id = IdOf(key);
  std::lock_guard<std::mutex> lock(mutex_);
  if (every_site_) return true;
  const auto it = sites_.find(site);
  return it != sites_.end() && (it->second.pin || it->second.keys.contains(id));
}

std::vector<IntegritySitePin> IntegrityPinSet::TakeNewlyPinnedSites() {
  std::lock_guard<std::mutex> lock(mutex_);
  return std::exchange(newly_pinned_, {});
}

IntegrityPinStatus IntegrityPinSet::Status() const {
  IntegrityPinStatus status;
  status.max_files = max_entries_;
  status.max_files_per_site = max_per_site_;
  std::lock_guard<std::mutex> lock(mutex_);
  if (every_site_) {
    status.sites.push_back(*every_site_);
    return status;
  }
  for (const auto& [name, site] : sites_) {
    if (site.pin) status.sites.push_back(*site.pin);
    status.files += site.keys.size();
  }
  std::ranges::sort(status.sites, {}, &IntegritySitePin::site);
  return status;
}

void IntegrityPinSet::Pin(const std::string& name, Site* site,
                          IntegritySitePinReason reason) {
  if (site->pin) return;
  entries_ -= site->keys.size();
  ++entries_;
  // Not clear(), which keeps the memory.
  site->keys = {};
  site->pin = IntegritySitePin{name, Now(), reason};
  sites_to_store_ = true;
  newly_pinned_.push_back(*site->pin);
}

void IntegrityPinSet::MakeRoom() {
  const auto largest = std::ranges::max_element(
      sites_, {}, [](const auto& site) { return site.second.keys.size(); });
  if (largest != sites_.end() && largest->second.keys.size() > 1) {
    Pin(largest->first, &largest->second, IntegritySitePinReason::kSetFull);
    return;
  }
  // A site for each entry: pinning one more frees nothing. The caller may
  // hold a reference to a site, so they are left as they are and not used.
  every_site_ =
      IntegritySitePin{kEverySite, Now(), IntegritySitePinReason::kSetFull};
  entries_ = 0;
  newly_pinned_.push_back(*every_site_);
}

bool IntegrityPinSet::Append(const std::string& lines, size_t count) {
  if (path_.empty()) return true;
  size_t entries = 0;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    entries = entries_;
  }
  // The keys of a site that is pinned since are still in the file.
  if (lines_ > 2 * entries + 1000) return Rewrite();
  std::ofstream file(path_, std::ios::binary | std::ios::app);
  file.write(lines.data(), static_cast<std::streamsize>(lines.size()));
  file.flush();
  lines_ += count;
  return file.good();
}

bool IntegrityPinSet::Rewrite() {
  std::string content(kIntegrityPinFileHeader);
  content += '\n';
  size_t lines = 0;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (every_site_) {
      content += SiteLine(*every_site_);
      ++lines;
    } else {
      for (const auto& [name, site] : sites_) {
        if (site.pin) {
          content += SiteLine(*site.pin);
          ++lines;
        }
        for (const auto& [id, stored] : site.keys) {
          if (!stored) continue;
          content += KeyLine(id, name);
          ++lines;
        }
      }
    }
  }
  // Also after a failure, so that the next line does not try again.
  lines_ = lines;
  return AtomicWriteFile(path_, content, 0644);
}

}  // namespace pagespeed
