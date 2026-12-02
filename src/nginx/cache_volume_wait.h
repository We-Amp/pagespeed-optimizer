// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#ifndef PAGESPEED_SRC_NGINX_CACHE_VOLUME_WAIT_H_
#define PAGESPEED_SRC_NGINX_CACHE_VOLUME_WAIT_H_

// The nginx module's wait for the optimizer to create the cache volume.
// Pure C++ (no nginx headers) so the decision and the log-once bookkeeping
// are unit-testable without an nginx build (same pattern as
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

#include <chrono>

namespace pagespeed {

class CacheVolumeWait {
 public:
  using Clock = std::chrono::steady_clock;

  explicit CacheVolumeWait(Clock::duration interval) : interval_(interval) {}

  // Whether to look for the volume now: always when not waiting, and at most
  // once per interval while waiting.
  bool ShouldCheck(Clock::time_point now) const {
    return !waiting_ || now - last_check_ >= interval_;
  }

  // Records that there was no volume at `now`.  Returns true when this starts
  // a wait (the caller logs once); false while the wait goes on.
  bool NoteNoVolume(Clock::time_point now) {
    last_check_ = now;
    const bool started = !waiting_;
    waiting_ = true;
    return started;
  }

  // Records that a volume was found (whether or not the open then
  // succeeded), ending the wait.
  void NoteVolumePresent() { waiting_ = false; }

  bool waiting() const { return waiting_; }

 private:
  const Clock::duration interval_;
  bool waiting_ = false;
  Clock::time_point last_check_{};
};

}  // namespace pagespeed

#endif  // PAGESPEED_SRC_NGINX_CACHE_VOLUME_WAIT_H_
