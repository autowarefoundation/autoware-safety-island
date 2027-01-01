// Copyright (c) 2026, Open AD Kit contributors.
// SPDX-License-Identifier: Apache-2.0
//
// Vehicle feedback that is not finite: a single sample changes nothing, a
// lasting failure latches SI_STOP, and the operator can resume afterwards.

#include "controller_harness.hpp"

#include <cmath>

using namespace harness;

namespace
{
const double kNaN = std::nan("");

Scenario oneSample(const char * name, double Inputs::* value)
{
  return {name, 4.0,
    [value](double t, Inputs & in) {
      static const double good = in.*value;
      // The report at 2.07 s, the last one before the control cycle at 2.09 s.
      in.*value = t > 2.065 && t < 2.085 ? kNaN : good;
    },
    [] {expectDecision(NORMAL, 0.15, 4.0); expectFinite(0.0, 4.0);}};
}

Scenario lastingFailure(const char * name, double Inputs::* value)
{
  return {name, 7.0,
    [value](double t, Inputs & in) {
      static const double good = in.*value;
      in.*value = t >= 2.0 && t < 4.0 ? kNaN : good;
      in.press = t >= 5.0;
    },
    [] {
      expectDecision(NORMAL, 0.15, 1.95);
      expectDecision(SI_STOP, 2.7, 5.0);  // the longest feedback timeout is 0.5 s
      expectDecision(NORMAL, 5.2, 7.0);
      expectFinite(0.0, 7.0);
    }};
}

}  // namespace

int main()
{
  return run({
      oneSample("one NaN steering report", &Inputs::steering),
      oneSample("one NaN speed", &Inputs::speed),
      oneSample("one NaN acceleration", &Inputs::accel),
      lastingFailure("lasting NaN steering reports", &Inputs::steering),
      lastingFailure("lasting NaN speed", &Inputs::speed),
      lastingFailure("lasting NaN acceleration", &Inputs::accel),
      // HOLD and SI_STOP hold the reported steering until a command was approved.
      {"HOLD with NaN steering reports", 2.0,
        [](double, Inputs & in) {in.steering = kNaN; in.plan_on = false;},
        [] {expectDecision(HOLD, 0.0, 2.0); expectFinite(0.0, 2.0);}},
      {"SI_STOP with NaN steering reports", 2.0,
        [](double t, Inputs & in) {
          in.steering = kNaN;
          in.plan_on = false;
          in.odometry_on = t < 0.5;
        },
        [] {expectDecision(SI_STOP, 1.1, 2.0); expectFinite(0.0, 2.0);}},
    });
}
