// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Proactive Markdown derivation for pages the module's HTML store wrote
// ("warming"): the pieces that decide WHETHER and WHEN, kept free of the
// worker, the cache and the clock so they can be tested on their own.
//
//   - MarkdownWarmMode: the operator setting (on, auto, off).
//   - The churn record (SentinelId::kMarkdownChurn): when the page's content
//     last changed, the hash it describes, and the backoff streak.  It lives
//     on the cache volume beside the content-hash record, so the floor
//     survives a restart.
//   - DecideMarkdownChurn: the floor and backoff rule for one content change.
//   - MarkdownWarmRateLimiter: the global token bucket and the duty cycle.
//   - MarkdownTrailingHeap: the bounded set of deferred ("trailing") derives,
//     one per page.
//   - MarkdownWarmSiteTable: the sites that sent a Markdown request lately,
//     for the auto mode.

#ifndef PAGESPEED_SRC_WORKER_MARKDOWN_WARM_H_
#define PAGESPEED_SRC_WORKER_MARKDOWN_WARM_H_

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>

namespace pagespeed {

// ---------------------------------------------------------------------------
// The setting.
// ---------------------------------------------------------------------------

// What a stored page with no Markdown copy gets when its store frame arrives
// without an agent request:
//   kOn    a copy is derived in the background, under the floor and the rate;
//   kAuto  the same, but only for a site that sent a Markdown request within
//          the last kMarkdownWarmAutoWindow (a table in memory, empty after a
//          restart until the first such request);
//   kOff   nothing; the copy is derived when an agent first asks.
// A page that HAS a copy for older content is rebuilt in the background in
// every mode: that copy is itself proof that agents read the page.
enum class MarkdownWarmMode : uint8_t { kOff = 0, kAuto = 1, kOn = 2 };

// The shipped default.
inline constexpr MarkdownWarmMode kDefaultMarkdownWarmMode =
    MarkdownWarmMode::kAuto;

std::string_view MarkdownWarmModeName(MarkdownWarmMode mode);
std::optional<MarkdownWarmMode> ParseMarkdownWarmMode(std::string_view name);

// Defaults and bounds of the numeric settings.
inline constexpr uint32_t kDefaultMarkdownWarmMinIntervalS = 300;
inline constexpr uint32_t kMinMarkdownWarmMinIntervalS = 1;
inline constexpr uint32_t kMaxMarkdownWarmMinIntervalS = 86400;
inline constexpr uint32_t kDefaultMarkdownWarmMaxPerSecond = 4;
inline constexpr uint32_t kMinMarkdownWarmMaxPerSecond = 1;
inline constexpr uint32_t kMaxMarkdownWarmMaxPerSecond = 100;
inline constexpr size_t kDefaultMarkdownWarmQueueLimit = 256;
inline constexpr size_t kMinMarkdownWarmQueueLimit = 1;
inline constexpr size_t kMaxMarkdownWarmQueueLimit = 65536;

// The backoff never stretches the floor past a day, and the streak stops
// counting where it would.
inline constexpr int64_t kMarkdownWarmMaxFloorS = 86400;
inline constexpr uint8_t kMarkdownWarmMaxStreak = 9;
// The auto mode remembers a site for a week after its last Markdown request,
// and at most this many sites.
inline constexpr int64_t kMarkdownWarmAutoWindowS = 7 * 86400;
inline constexpr size_t kMarkdownWarmAutoSites = 4096;
// Deferred derives held at once.
inline constexpr size_t kMarkdownTrailingCapacity = 8192;
// The duty cycle: after an extraction that took t, the next one waits at
// least this many times t, so extraction uses at most 1/(1+k) of one core.
inline constexpr int kMarkdownWarmDutyFactor = 3;
// The token bucket holds this many seconds' worth of tokens.
inline constexpr uint32_t kMarkdownWarmBurstSeconds = 2;
// The byte budget: background derives write at most this share of the
// volume (in percent) in any 24 hours, counting one freeing step of the
// volume per window (see MarkdownWarmByteBudget).
inline constexpr uint64_t kMarkdownWarmBudgetPercent = 1;
inline constexpr int64_t kMarkdownWarmBudgetWindowS = 86400;
// Pages larger than this are not derived in the background (an agent's own
// request still derives them).  Extraction cost per byte grows on larger
// pages; see the measurements in the change that set it.
inline constexpr size_t kMarkdownWarmMaxHtmlBytes = 512 * 1024;
// What one copy costs on the volume beyond its payload: the document header,
// the key and the metadata prefix, rounded up.  Charged with every write.
inline constexpr uint64_t kMarkdownWarmWriteOverheadBytes = 512;

// ---------------------------------------------------------------------------
// The churn record (SentinelId::kMarkdownChurn, payload format 1).
//
//   [1 B format version = kMarkdownChurnFormatVersion]
//   [32 B the content hash this record describes]
//   [8 B  the time of the last content change, Unix seconds, big-endian]
//   [1 B  streak]
// ---------------------------------------------------------------------------

inline constexpr size_t kMarkdownChurnPayloadSize = 1 + 32 + 8 + 1;

struct MarkdownChurnRecord {
  std::array<std::byte, 32> content_hash{};
  int64_t last_change_s = 0;
  uint8_t streak = 0;
};

std::string EncodeMarkdownChurn(const MarkdownChurnRecord& record);
// nullopt for any payload this build cannot read: a wrong size, an unknown
// version.  The caller treats that exactly like a missing record.
std::optional<MarkdownChurnRecord> DecodeMarkdownChurn(
    std::span<const std::byte> payload);

// The floor for a streak: base * 2^streak, capped at kMarkdownWarmMaxFloorS.
int64_t MarkdownWarmFloorS(uint8_t streak, int64_t base_s);

// ---------------------------------------------------------------------------
// The floor and backoff rule.
// ---------------------------------------------------------------------------

// What is known when the content of a page changes (or is seen for the first
// time).
struct MarkdownChurnInput {
  // A content-hash record was present before this change.  Absent means a
  // first store, or a key an operator purge removed: no history to honour.
  bool had_content_hash = false;
  // The hash that record held (meaningful when had_content_hash).
  std::array<std::byte, 32> previous_hash{};
  // The churn record read before the purge, if one decoded.
  std::optional<MarkdownChurnRecord> previous;
  // The new content's hash.
  std::array<std::byte, 32> new_hash{};
  int64_t now_s = 0;
  int64_t base_floor_s = kDefaultMarkdownWarmMinIntervalS;
};

struct MarkdownChurnDecision {
  // Derive now (subject to the rate), or defer to a trailing derive.
  bool derive_now = false;
  // When deferred: the earliest time the trailing derive may run.
  int64_t not_before_s = 0;
  // The record to write for the new content.
  MarkdownChurnRecord record;
  // Why it was deferred: inside the base floor at streak 0 (or no usable
  // history), or inside a floor stretched by the backoff.
  bool backoff = false;
};

// The rule, for one content change.  Fail-closed: a page with a content-hash
// record but no usable churn record (missing, unreadable, a time of 0, or a
// hash that is neither the previous nor the new content) is treated as
// inside the floor at streak 0, with a trailing derive at now + floor.  A
// time in the future counts as a change just now.
//
//   delta < floor(streak)                 streak + 1, defer (trailing at the
//                                         previous change + floor(streak))
//   floor(streak) <= delta < 2*floor      streak unchanged, derive now
//   delta >= 2*floor(streak)              streak reset to 0, derive now
MarkdownChurnDecision DecideMarkdownChurn(const MarkdownChurnInput& in);

// The same floor for a frame whose content did NOT change (a page whose copy
// went missing, or one stored before the upgrade): whether a derive may run
// now, and if not, when.  `record` is the churn record for the current
// content, if one decoded and describes `current_hash`.
struct MarkdownFloorCheck {
  bool derive_now = false;
  int64_t not_before_s = 0;
  bool backoff = false;
};
MarkdownFloorCheck CheckMarkdownFloor(
    const std::optional<MarkdownChurnRecord>& record,
    const std::array<std::byte, 32>& current_hash, int64_t now_s,
    int64_t base_floor_s);

// ---------------------------------------------------------------------------
// The global rate.
// ---------------------------------------------------------------------------

// A token bucket (rate per second, burst kMarkdownWarmBurstSeconds * rate)
// and a duty cycle (after an extraction of t, no extraction for
// kMarkdownWarmDutyFactor * t).  Not thread-safe: one warm thread owns it.
class MarkdownWarmRateLimiter {
 public:
  using Clock = std::chrono::steady_clock;

  explicit MarkdownWarmRateLimiter(uint32_t per_second);

  // Changes the rate; tokens already earned are kept, up to the new burst.
  void SetRate(uint32_t per_second);

  // How long to wait before the next extraction may start; zero when it may
  // start now.  Does not take a token.
  Clock::duration WaitBefore(Clock::time_point now);

  // An extraction starts now (takes a token).  Call only when WaitBefore
  // returned zero.
  void OnStart(Clock::time_point now);

  // The extraction that started took `took`; the duty cycle holds the next
  // one off until `end + kMarkdownWarmDutyFactor * took`.
  void OnFinish(Clock::time_point end, Clock::duration took);

 private:
  void Refill(Clock::time_point now);

  double per_second_;
  double burst_;
  double tokens_;
  std::optional<Clock::time_point> last_refill_;
  Clock::time_point duty_until_{};
};

// ---------------------------------------------------------------------------
// The byte budget.
// ---------------------------------------------------------------------------

// Volume bytes written by background derives over a rolling window, kept in
// fixed slots (each kMarkdownWarmBudgetWindowS / kSlots seconds).  A new
// budget, after a start or a restart, counts its whole window as already
// spent, so a restart never buys a second allowance: background writes
// resume one window after the start.
//
// The volume frees space a step at a time, so the writes of one window can
// cost up to one step more than their own bytes.  The first write of a
// window is charged that step up front (the reserve), once: it stays in the
// window until it ages out, and the next write after that charges it again.
// Single writes are not rounded up.  A budget not larger than the reserve
// never allows a write.  Not thread-safe: the caller locks it.
class MarkdownWarmByteBudget {
 public:
  static constexpr int kSlots = 288;

  explicit MarkdownWarmByteBudget(uint64_t budget_bytes,
                                  int64_t window_s = kMarkdownWarmBudgetWindowS)
      : budget_(budget_bytes), window_s_(window_s) {}

  // Starts the window at `now_s` (spent in full).  The first call to
  // Remaining or Charge does this on its own.
  void Start(int64_t now_s);
  // Starts the window at `now_s` with nothing spent (tests only).
  void StartEmpty(int64_t now_s);

  // Bytes that may still be written now.
  uint64_t Remaining(int64_t now_s);
  // Records `bytes` written at `now_s`.
  void Charge(int64_t now_s, uint64_t bytes);

  // The step charged once per window (0 = none).
  void set_reserve(uint64_t reserve_bytes) { reserve_ = reserve_bytes; }
  uint64_t reserve() const { return reserve_; }
  // How many times the reserve was charged.
  uint64_t reserves_charged() const { return reserves_charged_; }

  uint64_t budget() const { return budget_; }
  bool started() const { return started_; }

 private:
  int64_t SlotSeconds() const;
  void Advance(int64_t now_s);
  // Whether a reserve charged earlier is still inside the window.
  bool ReserveLive() const;

  uint64_t budget_;
  uint64_t reserve_ = 0;
  uint64_t reserves_charged_ = 0;
  // Absolute slot the reserve was last charged in, if ever.
  std::optional<int64_t> reserve_slot_;
  int64_t window_s_;
  bool started_ = false;
  // Bytes per slot; slot i covers [slot_start_s + i * SlotSeconds(), ...)
  // relative to the ring head.
  std::array<uint64_t, kSlots> slots_{};
  int64_t head_slot_ = 0;  // absolute slot number of the newest slot
  uint64_t sum_ = 0;
};

// ---------------------------------------------------------------------------
// Deferred (trailing) derives.
// ---------------------------------------------------------------------------

// One entry per key, ordered by its not-before time.  A key already present
// keeps its time: a churning page is not pushed out by its own later changes,
// so it still gets one derive per window.  Bounded: a full heap refuses (and
// the caller counts it).
template <typename Payload>
class MarkdownTrailingHeap {
 public:
  explicit MarkdownTrailingHeap(size_t capacity = kMarkdownTrailingCapacity)
      : capacity_(capacity) {}

  enum class Insert : uint8_t { kAdded, kKept, kFull };

  Insert Add(const std::string& key, int64_t not_before_s, Payload payload) {
    if (by_key_.contains(key)) return Insert::kKept;
    if (by_key_.size() >= capacity_) return Insert::kFull;
    auto it = by_time_.emplace(not_before_s, key);
    by_key_.emplace(key, Entry{it, std::move(payload)});
    return Insert::kAdded;
  }

  // The earliest not-before time, if any entry is held.
  std::optional<int64_t> Earliest() const {
    if (by_time_.empty()) return std::nullopt;
    return by_time_.begin()->first;
  }

  // Removes and returns one entry that is due at `now_s`, if any.
  std::optional<Payload> PopDue(int64_t now_s) {
    if (by_time_.empty() || by_time_.begin()->first > now_s) {
      return std::nullopt;
    }
    auto t = by_time_.begin();
    auto k = by_key_.find(t->second);
    Payload out = std::move(k->second.payload);
    by_key_.erase(k);
    by_time_.erase(t);
    return out;
  }

  bool Contains(const std::string& key) const { return by_key_.contains(key); }
  size_t size() const { return by_key_.size(); }
  void Clear() {
    by_key_.clear();
    by_time_.clear();
  }

 private:
  using TimeIndex = std::multimap<int64_t, std::string>;
  struct Entry {
    TimeIndex::iterator at;
    Payload payload;
  };
  size_t capacity_;
  TimeIndex by_time_;
  std::unordered_map<std::string, Entry> by_key_;
};

// ---------------------------------------------------------------------------
// The auto mode's site table.
// ---------------------------------------------------------------------------

// Sites that sent a Markdown-preferring request, with the time of the last
// one.  In memory only (empty after a restart), bounded: a full table forgets
// the site seen longest ago.  Keys are the worker's internal site keys; the
// table is never exported.  Not thread-safe: the caller holds its lock.
class MarkdownWarmSiteTable {
 public:
  explicit MarkdownWarmSiteTable(size_t capacity = kMarkdownWarmAutoSites,
                                 int64_t window_s = kMarkdownWarmAutoWindowS)
      : capacity_(capacity), window_s_(window_s) {}

  void Mark(const std::string& site, int64_t now_s);
  bool Seen(const std::string& site, int64_t now_s) const;
  size_t size() const { return last_seen_.size(); }
  void Clear() { last_seen_.clear(); }

 private:
  size_t capacity_;
  int64_t window_s_;
  std::unordered_map<std::string, int64_t> last_seen_;
};

}  // namespace pagespeed

#endif  // PAGESPEED_SRC_WORKER_MARKDOWN_WARM_H_
