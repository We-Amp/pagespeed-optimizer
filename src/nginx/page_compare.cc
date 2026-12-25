// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

#include "src/nginx/page_compare.h"

#include <algorithm>
#include <cstring>
#include <functional>
#include <limits>
#include <new>
#include <utility>

namespace pagespeed {

namespace {

constexpr size_t kFirstHeldBytes = 32 * 1024;

uint64_t KeyHash(std::string_view key) {
  return std::hash<std::string_view>{}(key);
}

}  // namespace

bool HeldBytesBudget::Take(size_t bytes) {
  if (bytes > kMaxBytes - held_) return false;
  held_ += bytes;
  return true;
}

void HeldBytesBudget::Give(size_t bytes) { held_ -= std::min(bytes, held_); }

HeldPage::~HeldPage() { budget_->Give(capacity_); }

HeldPage::AppendResult HeldPage::Reserve(size_t bytes) {
  if (bytes > kMaxHeldPageBytes) return AppendResult::kTooLarge;
  if (bytes <= capacity_) return AppendResult::kOk;
  if (!budget_->Take(bytes - capacity_)) return AppendResult::kOverBudget;
  std::unique_ptr<unsigned char[]> grown(
      new (std::nothrow) unsigned char[bytes]);
  if (grown == nullptr) {
    budget_->Give(bytes - capacity_);
    return AppendResult::kOverBudget;
  }
  if (size_ > 0) std::memcpy(grown.get(), data_.get(), size_);
  data_ = std::move(grown);
  capacity_ = bytes;
  return AppendResult::kOk;
}

HeldPage::AppendResult HeldPage::Append(std::span<const unsigned char> piece) {
  if (piece.size() > kMaxHeldPageBytes - size_) return AppendResult::kTooLarge;
  const size_t needed = size_ + piece.size();
  if (needed > capacity_) {
    const size_t room = std::min(
        std::max({needed, capacity_ * 2, kFirstHeldBytes}), kMaxHeldPageBytes);
    const AppendResult result = Reserve(room);
    if (result != AppendResult::kOk) return result;
  }
  if (!piece.empty()) {
    std::memcpy(data_.get() + size_, piece.data(), piece.size());
    hash_.update(std::as_bytes(piece));
    size_ = needed;
  }
  return AppendResult::kOk;
}

bool CopyMadeFrom(const AlternateMetadata& copy, const PageHash& answer) {
  return (copy.flags & AlternateMetadata::kFlagWorkerProcessed) != 0 &&
         copy.origin_html_hash != PageHash{} && copy.origin_html_hash == answer;
}

bool SameHeaders(const AlternateMetadata& stored,
                 std::optional<std::string_view> stored_block,
                 const AnswerHeaders& answer) {
  // An entry that was not looked at for its headers says nothing about them.
  if ((stored.flags & AlternateMetadata::kFlagHeadersClassified) == 0 ||
      (stored.flags & AlternateMetadata::kFlagOriginVariesAccept) != 0) {
    return false;
  }
  if ((stored.flags & AlternateMetadata::kFlagHeadersSidecarRequired) != 0) {
    if (!stored_block.has_value() || *stored_block != answer.header_block) {
      return false;
    }
  } else if (!answer.header_block.empty()) {
    return false;
  }
  return stored.origin_content_type == answer.content_type &&
         stored.origin_cc_flags == answer.cc_flags &&
         stored.origin_max_age == answer.max_age &&
         stored.origin_s_maxage == answer.s_maxage &&
         // Answers that are compared have no validator.
         stored.origin_etag.empty() && stored.origin_last_modified == 0;
}

PageCompareTable::Plan PageCompareTable::PlanFor(std::string_view key,
                                                 int64_t now) const {
  const auto it = index_.find(KeyHash(key));
  if (it == index_.end()) return Plan::kLearn;
  const Url& url = *it->second;
  if (now < url.stopped_until) return Plan::kStopped;
  return url.transfer_ms > kMaxTransferMs ? Plan::kSlow : Plan::kHold;
}

bool PageCompareTable::OnAnswer(std::string_view key, int64_t now,
                                uint32_t transfer_ms,
                                const std::optional<PageHash>& hash) {
  Url& url = Touch(key);
  url.transfer_ms = transfer_ms;
  const bool same = url.hashed && hash.has_value() && url.hash == *hash;
  if (url.hashed && hash.has_value() && !same &&
      ++url.differing >= kMaxDiffering) {
    StopUrl(url, now);
    return false;
  }
  url.hashed = hash.has_value();
  if (hash.has_value()) url.hash = *hash;
  return same;
}

bool PageCompareTable::AllowRefresh(std::string_view key, int64_t now) {
  Url& url = Touch(key);
  if (url.refreshes >= kMaxRefreshes) {
    StopUrl(url, now);
    return false;
  }
  ++url.refreshes;
  // The worker is told of the new page now, and gets the full time for it.
  url.no_copy_since = now;
  url.notified_at = now;
  return true;
}

bool PageCompareTable::OnNoCopy(std::string_view key, int64_t now) {
  Url& url = Touch(key);
  if (url.no_copy_since == 0) {
    url.no_copy_since = now;
    url.notified_at = now;
    return false;
  }
  if (now - url.no_copy_since >= kCopyWaitSeconds) {
    StopUrl(url, now);
    return false;
  }
  if (now - url.notified_at < kNotifyAgainSeconds) return false;
  url.notified_at = now;
  return true;
}

void PageCompareTable::OnCopySent(std::string_view key) {
  Url& url = Touch(key);
  url.differing = 0;
  url.refreshes = 0;
  url.no_copy_since = 0;
  // Also when this very answer was the one that stopped the URL.
  url.stopped_until = 0;
}

void PageCompareTable::Stop(std::string_view key, int64_t now) {
  StopUrl(Touch(key), now);
}

void PageCompareTable::StopUrl(Url& url, int64_t now) {
  // After the stop the URL starts again; nothing is known about its bytes.
  const uint64_t key = url.key;
  url = Url{};
  url.key = key;
  url.stopped_until = now + kStopSeconds;
}

PageCompareTable::Url& PageCompareTable::Touch(std::string_view key) {
  const uint64_t hash = KeyHash(key);
  if (const auto it = index_.find(hash); it != index_.end()) {
    urls_.splice(urls_.begin(), urls_, it->second);
    return urls_.front();
  }
  if (urls_.size() >= kMaxUrls) {
    index_.erase(urls_.back().key);
    urls_.pop_back();
  }
  urls_.push_front(Url{.key = hash});
  index_.emplace(hash, urls_.begin());
  return urls_.front();
}

}  // namespace pagespeed
