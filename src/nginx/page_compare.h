// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

#ifndef PAGESPEED_SRC_NGINX_PAGE_COMPARE_H_
#define PAGESPEED_SRC_NGINX_PAGE_COMPARE_H_

// Using the optimized copy of a page that states no lifetime and has no
// validator.  Pure C++ (no nginx headers) so the decisions are unit-testable
// without an nginx build.
//
// THE RULE.  Every visitor's request goes to the origin.  The answer is held
// until its last byte and hashed as it arrives.  The optimized copy is sent
// instead of it only when the copy was made from a page with exactly these
// bytes and these headers; otherwise the visitor gets the answer the origin
// made for them, unchanged.  So a copy never carries anything that was not in
// the visitor's own answer.
//
// WHAT IT COSTS, and what bounds it: the wait until the last byte (only URLs
// whose last answer arrived within kMaxTransferMs are held) and memory (one
// budget for all held answers of an nginx worker process, HeldBytesBudget).

#include <array>
#include <cstddef>
#include <cstdint>
#include <list>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <unordered_map>

#include "lib/classify/alternate_metadata.h"
#include "sha256.hpp"

namespace pagespeed {

using PageHash = std::array<std::byte, AlternateMetadata::kHashSize>;

// A larger answer is never held.
inline constexpr size_t kMaxHeldPageBytes = 1024 * 1024;

// The memory all held answers of this process may take together.
class HeldBytesBudget {
 public:
  static constexpr size_t kMaxBytes = 16 * 1024 * 1024;

  // False when `bytes` more would pass the limit; then nothing is taken.
  bool Take(size_t bytes);
  void Give(size_t bytes);
  size_t held() const { return held_; }

 private:
  size_t held_ = 0;
};

// One held answer: its bytes and their running hash.  What it takes from the
// budget goes back when it is destroyed.
class HeldPage {
 public:
  enum class AppendResult : uint8_t { kOk, kTooLarge, kOverBudget };

  explicit HeldPage(HeldBytesBudget* budget) : budget_(budget) {}
  ~HeldPage();
  HeldPage(const HeldPage&) = delete;
  HeldPage& operator=(const HeldPage&) = delete;

  // Make room for a known length up front.  Same results as Append.
  AppendResult Reserve(size_t bytes);
  // Anything but kOk leaves what was held as it was.
  AppendResult Append(std::span<const unsigned char> piece);

  unsigned char* data() const { return data_.get(); }
  size_t size() const { return size_; }
  size_t capacity() const { return capacity_; }
  std::string_view bytes() const {
    return {reinterpret_cast<const char*>(data_.get()), size_};
  }
  // Once, after the last piece.
  PageHash Finish() { return hash_.finalize(); }

 private:
  HeldBytesBudget* budget_;
  std::unique_ptr<unsigned char[]> data_;
  size_t size_ = 0;
  size_t capacity_ = 0;
  cyclone::crypto::SHA256 hash_;
};

// True when `copy` is the worker's work and was made from a page with exactly
// this hash: the worker's mark, a stamp of its own, all 32 bytes equal.
bool CopyMadeFrom(const AlternateMetadata& copy, const PageHash& answer);

// What an entry of a page and a new answer must have in common besides the
// bytes: everything the optimizer's work depends on.
struct AnswerHeaders {
  std::string_view content_type;  // as sent, with charset
  uint16_t cc_flags = 0;          // the stated lifetime, Expires folded in
  uint32_t max_age = 0;
  uint32_t s_maxage = 0;
  // The block that recording this answer would store
  // (SidecarClassification::payload); empty: nothing to store.
  std::string_view header_block;
};
// `stored_block` is the entry's stored block, nullopt when it has none or it
// cannot be read.  A header that only one side has is a difference.
bool SameHeaders(const AlternateMetadata& stored,
                 std::optional<std::string_view> stored_block,
                 const AnswerHeaders& answer);

// What this process knows about the answers of each URL: how long the last
// one took to arrive, its hash, and whether comparing is of any use.
//
// A page is recorded only when two whole answers in a row had the same bytes,
// so a page that differs every time is never written, whatever the number of
// such pages.  A URL stops for kStopSeconds (not held, not hashed, not
// recorded) after kMaxDiffering differing answers or kMaxRefreshes overwrites
// without a copy having been sent in between, and when no copy arrives.
//
// Bounded: kMaxUrls, the one not seen for longest goes.  Keys are 64-bit
// hashes; two URLs that share one only cost each other the saving.
class PageCompareTable {
 public:
  static constexpr size_t kMaxUrls = 4096;
  static constexpr uint32_t kMaxTransferMs = 50;
  static constexpr uint32_t kMaxDiffering = 3;
  static constexpr uint32_t kMaxRefreshes = 3;
  static constexpr int64_t kStopSeconds = 600;
  static constexpr int64_t kCopyWaitSeconds = 60;
  static constexpr int64_t kNotifyAgainSeconds = 15;

  enum class Plan : uint8_t {
    kLearn,    // unknown URL: pass on, time it and hash it
    kHold,     // hold it
    kSlow,     // its last answer took too long: pass on, time it
    kStopped,  // pass on
  };
  Plan PlanFor(std::string_view key, int64_t now) const;

  // A whole answer arrived in `transfer_ms`.  `hash` is empty when it was not
  // hashed.  Returns true when it has the same bytes as the one before it.
  bool OnAnswer(std::string_view key, int64_t now, uint32_t transfer_ms,
                const std::optional<PageHash>& hash);
  // May a stored page be overwritten by a newer one?  Counts it if so.
  bool AllowRefresh(std::string_view key, int64_t now);
  // The page is stored and no copy of it can be sent yet.  Returns true when
  // the worker should be told again.
  bool OnNoCopy(std::string_view key, int64_t now);
  // A copy was sent.
  void OnCopySent(std::string_view key);
  // Comparing this URL is of no use for now.
  void Stop(std::string_view key, int64_t now);

  size_t size() const { return urls_.size(); }

 private:
  struct Url {
    uint64_t key = 0;
    uint32_t transfer_ms = 0;
    uint8_t differing = 0;
    uint8_t refreshes = 0;
    bool hashed = false;
    PageHash hash{};
    int64_t stopped_until = 0;
    int64_t no_copy_since = 0;
    int64_t notified_at = 0;
  };
  using List = std::list<Url>;

  Url& Touch(std::string_view key);
  static void StopUrl(Url& url, int64_t now);

  List urls_;  // most recently seen first
  std::unordered_map<uint64_t, List::iterator> index_;
};

}  // namespace pagespeed

#endif  // PAGESPEED_SRC_NGINX_PAGE_COMPARE_H_
