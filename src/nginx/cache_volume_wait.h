// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#ifndef PAGESPEED_SRC_NGINX_CACHE_VOLUME_WAIT_H_
#define PAGESPEED_SRC_NGINX_CACHE_VOLUME_WAIT_H_

// The nginx module's wait for the optimizer to create the cache volume, and
// its pause after an open of an existing volume failed.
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
// cadence, under its own message.
//
// Nor is a volume that is there but cannot be opened (a damaged file, one the
// web-server user may not open, one the storage layer refuses).  An open runs
// on nginx's event loop, so a failed one is not repeated for every request:
// the next attempt waits for the check interval, and the failure is reported
// at the same cadence, under its own message.  Seeing the file again before
// the next attempt says nothing about whether it opens, so only a successful
// open (NoteOpened) or another state ends this one.
//
// Moving from one state to another is reported at once, and so is another
// reason for the same state (a damaged file that has become one with the wrong
// permissions): what the operator has to do has changed.

#include <chrono>
#include <cstdint>

namespace pagespeed {

class CacheVolumeWait {
 public:
  using Clock = std::chrono::steady_clock;

  CacheVolumeWait(Clock::duration check_interval,
                  Clock::duration report_interval)
      : check_interval_(check_interval), report_interval_(report_interval) {}

  // Whether to look for the volume (and open it) now: always when idle, and
  // at most once per check interval while waiting, failing to look or failing
  // to open.
  bool ShouldCheck(Clock::time_point now) const {
    return state_ == State::kIdle || now - last_check_ >= check_interval_;
  }

  // Records that the volume is cleanly not there at `now`.  Returns true when
  // the caller should log the wait: when it starts, and again every report
  // interval while it lasts.  `reason` is any number that tells one cause from
  // another; a different one is reported at once.
  bool NoteNoVolume(Clock::time_point now, int reason = 0) {
    return Note(State::kWaiting, reason, now);
  }

  // Records that looking for the volume failed at `now`.  Returns true when
  // the caller should log the error: when looking starts to fail, and again
  // every report interval while it keeps failing.
  bool NoteCheckError(Clock::time_point now) {
    return Note(State::kError, 0, now);
  }

  // Records that opening the volume failed at `now` (the time the attempt
  // ended, so a slow one is still followed by a full pause).  Returns true
  // when the caller should log the failure: when opens start to fail, and
  // again every report interval while they keep failing.  `reason` is as for
  // NoteNoVolume.
  bool NoteOpenFailed(Clock::time_point now, int reason = 0) {
    return Note(State::kOpenFailed, reason, now);
  }

  // Records that a volume was found, before it is opened.  Ends a wait or a
  // failure to look, but not a run of failed opens: the file being there is
  // what those have in common.
  void NoteVolumePresent() {
    if (state_ != State::kOpenFailed) {
      state_ = State::kIdle;
    }
  }

  // Records that the volume was opened, ending every state.
  void NoteOpened() { state_ = State::kIdle; }

  // True while waiting for the volume, failing to look for it or failing to
  // open it.
  bool reporting() const { return state_ != State::kIdle; }

 private:
  enum class State : std::uint8_t { kIdle, kWaiting, kError, kOpenFailed };

  bool Note(State state, int reason, Clock::time_point now) {
    last_check_ = now;
    const bool report = state_ != state || reason_ != reason ||
                        now - last_report_ >= report_interval_;
    state_ = state;
    reason_ = reason;
    if (report) {
      last_report_ = now;
    }
    return report;
  }

  const Clock::duration check_interval_;
  const Clock::duration report_interval_;
  State state_ = State::kIdle;
  int reason_ = 0;
  Clock::time_point last_check_{};
  Clock::time_point last_report_{};
};

}  // namespace pagespeed

#endif  // PAGESPEED_SRC_NGINX_CACHE_VOLUME_WAIT_H_
