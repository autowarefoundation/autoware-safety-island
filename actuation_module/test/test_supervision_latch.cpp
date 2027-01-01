// Copyright (c) 2026, Open AD Kit contributors.
// SPDX-License-Identifier: Apache-2.0

#include "autoware/trajectory_follower_node/supervision_latch.hpp"

#include <cassert>
#include <cmath>
#include <limits>

using autoware::motion::control::trajectory_follower_node::supervision::Envelope;
using autoware::motion::control::trajectory_follower_node::supervision::ReenableRequest;
using autoware::motion::control::trajectory_follower_node::supervision::SourceWatch;
using autoware::motion::control::trajectory_follower_node::supervision::envelopeViolation;
using autoware::motion::control::trajectory_follower_node::supervision::SupervisionState;
using autoware::motion::control::trajectory_follower_node::supervision::siSessionFromClock;
using autoware::motion::control::trajectory_follower_node::supervision::stopRampVelocity;
using autoware::motion::control::trajectory_follower_node::supervision::StopRamp;

static_assert(StopRamp::Clock::is_steady, "SI_STOP ramp duration must use a monotonic clock");

int main()
{
  SupervisionState s;
  bool request = false;

  // Never latched: no stop, a stray request is left alone.
  assert(!s.stopThisTick(request, true));
  assert(s.fault_id == 0);

  // A fault latches with a new id and stops every tick until re-enabled.
  s.latch("trajectory");
  assert(s.latched && s.fault_id == 1 && s.reason == "trajectory");
  assert(s.stopThisTick(request, true));
  assert(s.stopThisTick(request, true));

  // A re-enable that meets a stale source keeps stopping and stays pending.
  request = true;
  assert(s.stopThisTick(request, false));
  assert(s.latched && request);

  // Once every source is fresh the request clears the latch, is consumed,
  // and the SAME tick continues NORMAL: no SI_STOP on the clearing tick
  // (the former one-cycle stop without an active fault).
  assert(!s.stopThisTick(request, true));
  assert(!s.latched && !request && s.reason.empty());
  assert(s.fault_id == 1);
  assert(!s.stopThisTick(request, true));

  // A later fault is a new event; an ongoing fault keeps its id.
  s.latch("vp command");
  assert(s.fault_id == 2);
  s.latch("odometry");
  assert(s.fault_id == 2 && s.reason == "odometry");
  assert(s.stopThisTick(request, true));  // no request: stays latched

  // ReenableRequest: pending until it is older than the window, then dropped;
  // a fresh press restarts the window; a press nobody acted on cannot resume
  // driving later (the latch only sees a pending request).
  ReenableRequest rq;
  assert(!rq.pending && !rq.expireIfOld(100.0, 5.0));
  rq.request(100.0);
  assert(rq.pending);
  assert(!rq.expireIfOld(104.9, 5.0) && rq.pending);   // inside the window
  assert(!rq.expireIfOld(105.0, 5.0) && rq.pending);   // boundary is inclusive
  assert(rq.expireIfOld(105.1, 5.0) && !rq.pending);   // expired on this call
  assert(!rq.expireIfOld(200.0, 5.0));                 // already gone: no second expiry
  rq.request(300.0);
  rq.request(303.0);                                   // a new press restarts the window
  assert(!rq.expireIfOld(307.0, 5.0) && rq.pending);
  rq.clear();
  assert(!rq.pending);
  // A fault that began after the press drops it, one from before does not.
  rq.request(400.0);
  rq.dropIfOlderThan(399.0);
  rq.dropIfOlderThan(400.0);
  assert(rq.pending);
  rq.dropIfOlderThan(400.1);
  assert(!rq.pending);
  rq.dropIfOlderThan(500.0);
  assert(!rq.pending);
  SourceWatch silent;
  silent.note(10.0);
  assert(silent.stale(11.5, 1.0) && silent.staleSince(1.0) == 11.0);
  // Through the latch: an expired press leaves the stop in place even when
  // every source is fresh later.
  SupervisionState late;
  late.latch("odometry");
  ReenableRequest stale_press;
  stale_press.request(10.0);
  (void)stale_press.expireIfOld(10.0 + 60.0, 5.0);
  assert(late.stopThisTick(stale_press.pending, true) && late.latched);

  // SI session identity: the epoch-millisecond value is out of uint32_t
  // range; the helper must still produce a defined, nonzero, boot-varying
  // session (a direct cast was undefined and collapsed to a constant on the
  // ARM targets' saturating conversion).
  const uint32_t si_a = siSessionFromClock(1790784948.001);
  const uint32_t si_b = siSessionFromClock(1790784948.002);
  assert(si_a != 0 && si_b != 0 && si_a != si_b);
  assert(siSessionFromClock(0.0) == 1);  // zero maps to the nonzero sentinel

  // Envelope: inside passes; each bound fails on its own; NaN and inf fail.
  const Envelope lim{0.6, 60.0, 6.0};
  const double nan = std::nan("");
  const double inf = std::numeric_limits<double>::infinity();
  assert(envelopeViolation(0.6, 60.0, 6.0, lim) == nullptr);      // bounds are inclusive
  assert(envelopeViolation(-0.6, -60.0, -6.0, lim) == nullptr);   // and symmetric
  assert(envelopeViolation(0.0, 0.0, 0.0, lim) == nullptr);
  // A healthy MPC saturates at the vehicle's steering limit (0.70 rad, float):
  // that must stay inside an envelope built from that limit, which the VP
  // request bound (0.6) would have rejected.
  const Envelope follower{0.70 + 1e-3, 60.0, 6.0};
  assert(envelopeViolation(static_cast<double>(0.70f), 5.0, -3.0, follower) == nullptr);
  assert(envelopeViolation(-static_cast<double>(0.70f), 5.0, -3.0, follower) == nullptr);
  assert(envelopeViolation(0.71, 5.0, -3.0, follower) != nullptr);
  assert(envelopeViolation(0.70, 5.0, -3.0, lim) != nullptr);  // the tighter VP bound
  assert(envelopeViolation(0.61, 10.0, 1.0, lim) != nullptr);
  assert(envelopeViolation(0.0, 61.0, 1.0, lim) != nullptr);
  assert(envelopeViolation(0.0, 1.0e6, 1.0, lim) != nullptr);      // a runaway speed horizon
  assert(envelopeViolation(0.0, 10.0, 6.5, lim) != nullptr);
  assert(envelopeViolation(0.0, 10.0, -6.5, lim) != nullptr);
  assert(envelopeViolation(nan, 10.0, 1.0, lim) != nullptr);
  assert(envelopeViolation(0.0, nan, 1.0, lim) != nullptr);
  assert(envelopeViolation(0.0, 10.0, nan, lim) != nullptr);
  assert(envelopeViolation(0.0, inf, 1.0, lim) != nullptr);

  // SourceWatch: a never-seen source is not stale and has no age.
  SourceWatch w;
  assert(!w.ever());
  assert(!w.stale(1.0e9, 0.5));
  assert(w.ageSec(1.0e9) == -1.0);

  // Seen: fresh inside the timeout, stale strictly past it, age is now - last.
  const double t0 = 1.7e9;  // any time base works; the watchdogs get Clock::monotonic()
  w.note(t0);
  assert(w.ever());
  assert(!w.stale(t0 + 0.5, 0.5));
  assert(w.stale(t0 + 0.5001, 0.5));
  assert(w.ageSec(t0 + 0.25) > 0.2499 && w.ageSec(t0 + 0.25) < 0.2501);

  // No age limit (the operation mode): never stale however old, but a source
  // that was never seen is still reported as unseen, so "seen once" applies.
  const double never = std::numeric_limits<double>::infinity();
  SourceWatch opmode;
  assert(!opmode.ever() && !opmode.stale(t0, never));
  opmode.note(t0);
  assert(opmode.ever() && !opmode.stale(t0 + 1.0e9, never));

  // A newer arrival refreshes it.
  w.note(t0 + 10.0);
  assert(!w.stale(t0 + 10.4, 0.5));

  // SI_STOP speed ramp: v0 - decel * t from the ego speed at the latch,
  // floored at 0; a negative or NaN ego speed never gives a negative target,
  // and an infinite or out-of-range one stops from 0.
  assert(stopRampVelocity(5.0, 3.0, 0.0, 60.0) == 5.0);
  assert(stopRampVelocity(5.0, 3.0, 1.0, 60.0) == 2.0);
  assert(stopRampVelocity(5.0, 3.0, 2.0, 60.0) == 0.0);
  assert(stopRampVelocity(5.0, 3.0, 60.0, 60.0) == 0.0);
  assert(stopRampVelocity(60.0, 3.0, 0.0, 60.0) == 60.0);
  assert(stopRampVelocity(-2.0, 3.0, 0.0, 60.0) == 0.0);
  assert(stopRampVelocity(nan, 3.0, 0.0, 60.0) == 0.0);
  assert(stopRampVelocity(inf, 3.0, 60.0, 60.0) == 0.0);
  assert(stopRampVelocity(-inf, 3.0, 0.0, 60.0) == 0.0);
  assert(stopRampVelocity(60.5, 3.0, 0.0, 60.0) == 0.0);

  // Unseen or stale odometry must not seed a positive SI_STOP speed target.
  const auto mono_t0 = StopRamp::Clock::time_point{} + std::chrono::seconds(100);
  SourceWatch odometry;
  StopRamp ramp;
  ramp.start(10.0, odometry, t0, 0.4, mono_t0);
  assert(ramp.velocity(3.0, 60.0, mono_t0) == 0.0);
  odometry.note(t0);
  ramp.start(10.0, odometry, t0 + 0.5, 0.4, mono_t0);
  assert(ramp.velocity(3.0, 60.0, mono_t0) == 0.0);
  assert(ramp.velocity(3.0, 60.0, mono_t0 + std::chrono::seconds(1)) == 0.0);
  // Recovery does not change the origin of an already latched stop.
  odometry.note(t0 + 0.6);
  assert(ramp.velocity(3.0, 60.0, mono_t0 + std::chrono::seconds(1)) == 0.0);

  // Fresh feedback preserves the normal ramp, including the timeout boundary.
  odometry.note(t0);
  ramp.start(5.0, odometry, t0 + 0.5, 0.5, mono_t0);
  assert(ramp.velocity(3.0, 60.0, mono_t0) == 5.0);
  assert(ramp.velocity(3.0, 60.0, mono_t0 + std::chrono::seconds(1)) == 2.0);
  // A wall-clock rollback changes arrival ages, but cannot rewind this ramp.
  assert(!odometry.stale(t0 - 10.0, 0.5));
  assert(ramp.velocity(3.0, 60.0, mono_t0 + std::chrono::milliseconds(1500)) == 0.5);
  assert(ramp.velocity(3.0, 60.0, mono_t0 + std::chrono::seconds(2)) == 0.0);
  assert(ramp.velocity(3.0, 60.0, mono_t0 + std::chrono::seconds(3)) == 0.0);
  ramp.start(inf, odometry, t0, 0.4, mono_t0);
  assert(ramp.velocity(3.0, 60.0, mono_t0) == 0.0);
  return 0;
}
