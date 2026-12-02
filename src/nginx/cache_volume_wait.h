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
// one existence check at most once per interval per process, no open
// attempts, no retry sleep, and one log line when the wait starts rather than
// one per request.
//
// A check that cannot look at all (the directory cannot be listed, the path
// is wrong) is NOT that state: it is a configuration problem, usually the
// web-server user outside the cache directory's group or a cache path that
// differs from the optimizer's.  It is checked at the same cadence, but it is
// reported again every error-log interval for as long as it lasts, so it
// cannot go quiet after one line.

#include <chrono>
#include <cstdint>

namespace pagespeed {

class CacheVolumeWait {
 public:
  using Clock = std::chrono::steady_clock;

  CacheVolumeWait(Clock::duration check_interval,
                  Clock::duration error_log_interval)
      : check_interval_(check_interval),
        error_log_interval_(error_log_interval) {}

  // Whether to look for the volume now: always when not waiting, and at most
  // once per check interval while waiting or failing to look.
  bool ShouldCheck(Clock::time_point now) const {
    return state_ == State::kIdle || now - last_check_ >= check_interval_;
  }

  // Records that the volume is cleanly not there at `now`.  Returns true when
  // this starts a wait (the caller logs once); false while it goes on.
  bool NoteNoVolume(Clock::time_point now) {
    last_check_ = now;
    const bool started = state_ != State::kWaiting;
    state_ = State::kWaiting;
    return started;
  }

  // Records that looking for the volume failed at `now`.  Returns true when
  // the caller should log the error: when looking starts to fail, and again
  // every error-log interval while it keeps failing.
  bool NoteCheckError(Clock::time_point now) {
    last_check_ = now;
    const bool log =
        state_ != State::kError || now - last_error_log_ >= error_log_interval_;
    state_ = State::kError;
    if (log) {
      last_error_log_ = now;
    }
    return log;
  }

  // Records that a volume was found (whether or not the open then
  // succeeded), ending the wait.
  void NoteVolumePresent() { state_ = State::kIdle; }

  // True while waiting for the volume or failing to look for it: GetCache
  // reports either itself, so the per-request open-failure lines stay quiet.
  bool reporting() const { return state_ != State::kIdle; }

 private:
  enum class State : std::uint8_t { kIdle, kWaiting, kError };

  const Clock::duration check_interval_;
  const Clock::duration error_log_interval_;
  State state_ = State::kIdle;
  Clock::time_point last_check_{};
  Clock::time_point last_error_log_{};
};

}  // namespace pagespeed

#endif  // PAGESPEED_SRC_NGINX_CACHE_VOLUME_WAIT_H_
