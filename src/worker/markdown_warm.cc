// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#include "src/worker/markdown_warm.h"

#include <algorithm>
#include <cstring>

#include "lib/classify/alternate_id.h"

namespace pagespeed {

std::string_view MarkdownWarmModeName(MarkdownWarmMode mode) {
  switch (mode) {
    case MarkdownWarmMode::kOff:
      return "off";
    case MarkdownWarmMode::kAuto:
      return "auto";
    case MarkdownWarmMode::kOn:
      return "on";
  }
  return "off";
}

std::optional<MarkdownWarmMode> ParseMarkdownWarmMode(std::string_view name) {
  if (name == "off") return MarkdownWarmMode::kOff;
  if (name == "auto") return MarkdownWarmMode::kAuto;
  if (name == "on") return MarkdownWarmMode::kOn;
  return std::nullopt;
}

std::string EncodeMarkdownChurn(const MarkdownChurnRecord& record) {
  std::string out(kMarkdownChurnPayloadSize, '\0');
  size_t at = 0;
  out[at++] = static_cast<char>(kMarkdownChurnFormatVersion);
  std::memcpy(out.data() + at, record.content_hash.data(), 32);
  at += 32;
  const auto t = static_cast<uint64_t>(record.last_change_s);
  for (int i = 7; i >= 0; --i) {
    out[at++] = static_cast<char>((t >> (8 * i)) & 0xFF);
  }
  out[at++] = static_cast<char>(record.streak);
  return out;
}

std::optional<MarkdownChurnRecord> DecodeMarkdownChurn(
    std::span<const std::byte> payload) {
  if (payload.size() != kMarkdownChurnPayloadSize) return std::nullopt;
  if (static_cast<uint8_t>(payload[0]) != kMarkdownChurnFormatVersion) {
    return std::nullopt;
  }
  MarkdownChurnRecord r;
  size_t at = 1;
  std::memcpy(r.content_hash.data(), payload.data() + at, 32);
  at += 32;
  uint64_t t = 0;
  for (int i = 0; i < 8; ++i) {
    t = (t << 8) | static_cast<uint8_t>(payload[at++]);
  }
  r.last_change_s = static_cast<int64_t>(t);
  r.streak =
      std::min(static_cast<uint8_t>(payload[at]), kMarkdownWarmMaxStreak);
  return r;
}

int64_t MarkdownWarmFloorS(uint8_t streak, int64_t base_s) {
  int64_t floor = std::max<int64_t>(base_s, 1);
  for (uint8_t i = 0; i < streak && floor < kMarkdownWarmMaxFloorS; ++i) {
    floor *= 2;
  }
  return std::min(floor, kMarkdownWarmMaxFloorS);
}

MarkdownChurnDecision DecideMarkdownChurn(const MarkdownChurnInput& in) {
  MarkdownChurnDecision d;
  d.record.content_hash = in.new_hash;
  d.record.last_change_s = in.now_s;

  if (!in.had_content_hash) {
    // A first store, or a key purged meanwhile: no history to honour.
    d.derive_now = true;
    return d;
  }

  // History that cannot be trusted reads as "inside the floor": never as
  // "long ago", which would let every page through.
  const bool usable = in.previous.has_value() &&
                      in.previous->last_change_s > 0 &&
                      (in.previous->content_hash == in.previous_hash ||
                       in.previous->content_hash == in.new_hash);
  if (!usable) {
    d.derive_now = false;
    d.record.streak = 0;
    d.not_before_s = in.now_s + MarkdownWarmFloorS(0, in.base_floor_s);
    return d;
  }

  const MarkdownChurnRecord& prev = *in.previous;
  // A time in the future (the clock stepped back): a change just now.
  const int64_t delta = std::max<int64_t>(in.now_s - prev.last_change_s, 0);
  const int64_t floor = MarkdownWarmFloorS(prev.streak, in.base_floor_s);
  if (delta < floor) {
    d.derive_now = false;
    d.backoff = prev.streak > 0;
    d.record.streak =
        std::min<uint8_t>(prev.streak + 1, kMarkdownWarmMaxStreak);
    // The floor is honoured from the previous change: a quick correction
    // after a publish gets its copy one floor after the publish, not one
    // (doubled) floor after the correction.
    d.not_before_s = std::min(prev.last_change_s, in.now_s) + floor;
    return d;
  }
  d.derive_now = true;
  d.record.streak = delta >= 2 * floor ? 0 : prev.streak;
  return d;
}

MarkdownFloorCheck CheckMarkdownFloor(
    const std::optional<MarkdownChurnRecord>& record,
    const std::array<std::byte, 32>& current_hash, int64_t now_s,
    int64_t base_floor_s) {
  MarkdownFloorCheck c;
  if (!record.has_value() || record->last_change_s <= 0 ||
      record->content_hash != current_hash) {
    // No usable history for this content (a page stored before the
    // upgrade, or a record lost): inside the floor at streak 0.
    c.not_before_s = now_s + MarkdownWarmFloorS(0, base_floor_s);
    return c;
  }
  const int64_t delta = std::max<int64_t>(now_s - record->last_change_s, 0);
  const int64_t floor = MarkdownWarmFloorS(record->streak, base_floor_s);
  if (delta >= floor) {
    c.derive_now = true;
    return c;
  }
  c.backoff = record->streak > 0;
  c.not_before_s = now_s - delta + floor;
  return c;
}

MarkdownWarmRateLimiter::MarkdownWarmRateLimiter(uint32_t per_second) {
  per_second_ = std::max<uint32_t>(per_second, 1);
  burst_ = per_second_ * kMarkdownWarmBurstSeconds;
  tokens_ = burst_;
}

void MarkdownWarmRateLimiter::SetRate(uint32_t per_second) {
  per_second_ = std::max<uint32_t>(per_second, 1);
  burst_ = per_second_ * kMarkdownWarmBurstSeconds;
  tokens_ = std::min(tokens_, burst_);
}

void MarkdownWarmRateLimiter::Refill(Clock::time_point now) {
  if (last_refill_.has_value() && now > *last_refill_) {
    const double secs =
        std::chrono::duration<double>(now - *last_refill_).count();
    tokens_ = std::min(burst_, tokens_ + secs * per_second_);
  }
  if (!last_refill_.has_value() || now > *last_refill_) last_refill_ = now;
}

MarkdownWarmRateLimiter::Clock::duration MarkdownWarmRateLimiter::WaitBefore(
    Clock::time_point now) {
  Refill(now);
  Clock::duration wait = Clock::duration::zero();
  if (now < duty_until_) wait = duty_until_ - now;
  if (tokens_ < 1.0) {
    const auto token_wait =
        std::chrono::duration_cast<Clock::duration>(
            std::chrono::duration<double>((1.0 - tokens_) / per_second_)) +
        Clock::duration(1);
    wait = std::max(wait, token_wait);
  }
  return wait;
}

void MarkdownWarmRateLimiter::OnStart(Clock::time_point now) {
  Refill(now);
  tokens_ = std::max(0.0, tokens_ - 1.0);
}

void MarkdownWarmRateLimiter::OnFinish(Clock::time_point end,
                                       Clock::duration took) {
  duty_until_ = std::max(duty_until_, end + kMarkdownWarmDutyFactor * took);
}

void MarkdownWarmSiteTable::Mark(const std::string& site, int64_t now_s) {
  if (auto it = last_seen_.find(site); it != last_seen_.end()) {
    it->second = std::max(it->second, now_s);
    return;
  }
  if (last_seen_.size() >= capacity_) {
    // Forget the site seen longest ago.  A linear scan: bounded by the
    // capacity, and only when a NEW site arrives at a full table.
    auto oldest = last_seen_.begin();
    for (auto it = last_seen_.begin(); it != last_seen_.end(); ++it) {
      if (it->second < oldest->second) oldest = it;
    }
    last_seen_.erase(oldest);
  }
  last_seen_.emplace(site, now_s);
}

bool MarkdownWarmSiteTable::Seen(const std::string& site, int64_t now_s) const {
  auto it = last_seen_.find(site);
  if (it == last_seen_.end()) return false;
  return now_s - it->second <= window_s_;
}

int64_t MarkdownWarmByteBudget::SlotSeconds() const {
  return std::max<int64_t>(1, window_s_ / kSlots);
}

void MarkdownWarmByteBudget::Start(int64_t now_s) {
  slots_.fill(0);
  head_slot_ = now_s / SlotSeconds();
  // The whole window counts as spent, in the newest slot: it ages out one
  // window from now.
  slots_[static_cast<size_t>(head_slot_ % kSlots)] = budget_;
  sum_ = budget_;
  started_ = true;
}

void MarkdownWarmByteBudget::StartEmpty(int64_t now_s) {
  Start(now_s);
  slots_.fill(0);
  sum_ = 0;
}

void MarkdownWarmByteBudget::Advance(int64_t now_s) {
  if (!started_) Start(now_s);
  const int64_t slot = now_s / SlotSeconds();
  if (slot <= head_slot_) return;  // the clock stood still or stepped back
  const int64_t steps = std::min<int64_t>(slot - head_slot_, kSlots);
  for (int64_t i = 1; i <= steps; ++i) {
    uint64_t& old = slots_[static_cast<size_t>((head_slot_ + i) % kSlots)];
    sum_ -= old;
    old = 0;
  }
  head_slot_ = slot;
}

bool MarkdownWarmByteBudget::ReserveLive() const {
  return reserve_slot_.has_value() && *reserve_slot_ > head_slot_ - kSlots;
}

uint64_t MarkdownWarmByteBudget::Remaining(int64_t now_s) {
  Advance(now_s);
  // The reserve the next write would charge counts as spent already.
  const uint64_t used = sum_ + (ReserveLive() ? 0 : reserve_);
  return used >= budget_ ? 0 : budget_ - used;
}

void MarkdownWarmByteBudget::Charge(int64_t now_s, uint64_t bytes) {
  Advance(now_s);
  uint64_t& slot = slots_[static_cast<size_t>(head_slot_ % kSlots)];
  if (!ReserveLive() && reserve_ > 0) {
    slot += reserve_;
    sum_ += reserve_;
    reserve_slot_ = head_slot_;
    ++reserves_charged_;
  }
  slot += bytes;
  sum_ += bytes;
}

}  // namespace pagespeed
