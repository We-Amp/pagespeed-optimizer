// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#ifndef PAGESPEED_SRC_NGINX_CACHE_VOLUME_WAIT_H_
#define PAGESPEED_SRC_NGINX_CACHE_VOLUME_WAIT_H_

// The nginx module's wait for the optimizer to create the cache volume.
// Pure C++ (no nginx headers) so the decision and the log bookkeeping are
// unit-testable without an nginx build (same pattern as
// cache_generation_check).
//
// The module attaches to the volume the optimizer creates; it never creates
// one itself (PageSpeedCache::Create refuses an unsized open with no volume).
// Until the optimizer has created it -- on a fresh install, after a
// cache-directory change, or while the optimizer is stopped -- every request
// runs without the cache.  That is an expected state, so it has to be cheap:
// one existence check at most once per check interval per process, no open
// attempts, no retry sleep, and one log line when the wait starts rather than
// one per request -- repeated every report interval while it lasts, so an
// optimizer that never comes up stays visible in the log.
//
// A check that cannot look at all (the directory cannot be listed, the path
// is wrong) is NOT that state: it is a configuration problem, usually the
// web-server user outside the cache directory's group or a cache path that
// differs from the optimizer's.  It is checked and reported at the same
// cadence, under its own message.  Moving from one state to the other is
// reported at once.

#include <chrono>
#include <cstdint>

namespace pagespeed {

class CacheVolumeWait {
 public:
  using Clock = std::chrono::steady_clock;

  CacheVolumeWait(Clock::duration check_interval,
                  Clock::duration report_interval)
      : check_interval_(check_interval), report_interval_(report_interval) {}

  // Whether to look for the volume now: always when not waiting, and at most
  // once per check interval while waiting or failing to look.
  bool ShouldCheck(Clock::time_point now) const {
    return state_ == State::kIdle || now - last_check_ >= check_interval_;
  }

  // Records that the volume is cleanly not there at `now`.  Returns true when
  // the caller should log the wait: when it starts, and again every report
  // interval while it lasts.
  bool NoteNoVolume(Clock::time_point now) {
    return Note(State::kWaiting, now);
  }

  // Records that looking for the volume failed at `now`.  Returns true when
  // the caller should log the error: when looking starts to fail, and again
  // every report interval while it keeps failing.
  bool NoteCheckError(Clock::time_point now) {
    return Note(State::kError, now);
  }

  // Records that a volume was found (whether or not the open then
  // succeeded), ending the wait.
  void NoteVolumePresent() { state_ = State::kIdle; }

  // True while waiting for the volume or failing to look for it: GetCache
  // reports either itself, so the per-request open-failure lines stay quiet.
  bool reporting() const { return state_ != State::kIdle; }

 private:
  enum class State : std::uint8_t { kIdle, kWaiting, kError };

  bool Note(State state, Clock::time_point now) {
    last_check_ = now;
    const bool report =
        state_ != state || now - last_report_ >= report_interval_;
    state_ = state;
    if (report) {
      last_report_ = now;
    }
    return report;
  }

  const Clock::duration check_interval_;
  const Clock::duration report_interval_;
  State state_ = State::kIdle;
  Clock::time_point last_check_{};
  Clock::time_point last_report_{};
};

}  // namespace pagespeed

#endif  // PAGESPEED_SRC_NGINX_CACHE_VOLUME_WAIT_H_
