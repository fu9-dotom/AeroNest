#pragma once
#include "Protocol.h"

namespace native_v3::session {
// A destroyed window, a failed cleanup and a successful readback must not
// be interchangeable. Only a successful terminal Stop publishes Verified.
constexpr LONG Unverified = 1, Verified = 2;

inline bool accepted(const Reply& r) noexcept {
 return r.complete && r.success && r.othersUnchanged && r.hr == S_OK;
}

inline void publish(Shared& state, const Reply& stop, bool engineStopped) noexcept {
 const bool ok = engineStopped && accepted(stop);
 InterlockedExchange(&state.failed, ok ? 0 : 1);
 // Unexpected teardown is terminal too; it cannot be promoted afterwards.
 InterlockedCompareExchange(&state.stopped, ok ? Verified : Unverified, 0);
}

inline void destroyed(Shared& state) noexcept {
 InterlockedCompareExchange(&state.stopped, Unverified, 0);
}

inline bool confirmed(Shared* state, Cookie cookie, Identity view, DWORD controller) noexcept {
 if (!state || InterlockedCompareExchange(&state->stopped, 0, 0) != Verified ||
     InterlockedCompareExchange(&state->failed, 0, 0) != 0) return false;
 return state->magic == Magic && state->version == Version && state->size == sizeof(Shared) &&
        state->installed == 1 && same(state->cookie, cookie) && view.generation == cookie.low &&
        state->controllerPid == controller && state->list == view.window &&
        state->targetStart == view.processCreation && view.window != 0 && view.processCreation != 0;
}

// Both ends use the same clock. Time spent asleep or hibernating does not
// consume a controller's five-second lease.
inline ULONGLONG activeMillis() noexcept {
 ULONGLONG elapsed = 0;
 return QueryUnbiasedInterruptTime(&elapsed) ? elapsed / 10000ULL : GetTickCount64();
}

class LeaseWatch {
 static constexpr ULONGLONG timeout = 5000, grace = 1500;
 ULONGLONG lastTick_, graceStart_ = 0;
 bool waiting_ = false;
 bool cleanupInProgress_ = false, retryPending_ = false;
 ULONGLONG failureTime_ = 0;
public:
 explicit LeaseWatch(ULONGLONG now = activeMillis()) noexcept : lastTick_(now) {}
 // Timer cleanup is terminal, unlike an explicit Stop that a live user can retry.
 // Bound attempts even if the owner has already exited or the view is changing.
 bool beginCleanup(ULONGLONG now, ULONGLONG beat, bool ownerAlive, bool recovery) noexcept {
  if (cleanupInProgress_) return false;
  if (retryPending_) {
   if (now < failureTime_ || now - failureTime_ < grace) return false;
  } else if (!expired(now, beat, ownerAlive, recovery)) return false;
  cleanupInProgress_ = true; // Guard reentrant timer delivery during the native call.
  return true;
 }
 bool deferOnce(ULONGLONG now) noexcept {
  if (retryPending_ || !cleanupInProgress_) return false;
  retryPending_ = true;
  failureTime_ = now;
  cleanupInProgress_ = false;
  return true;
 }
 bool expired(ULONGLONG now, ULONGLONG beat, bool ownerAlive, bool recovery) noexcept {
  if (!ownerAlive || recovery) return true;
  const bool delayed = now > lastTick_ && now - lastTick_ > timeout;
  lastTick_ = now;
  if (now <= beat || now - beat <= timeout) {
   waiting_ = false;
   return false;
  }
  // Some power states pause both event loops but still advance the clock.
  // Give a live controller one chance to deliver its next 500 ms pulse.
  // Further timer gaps cannot extend the same stale lease indefinitely.
  if (!waiting_ && delayed) {
   waiting_ = true;
   graceStart_ = now;
  }
  return !waiting_ || (now >= graceStart_ && now - graceStart_ >= grace);
 }
};
}
