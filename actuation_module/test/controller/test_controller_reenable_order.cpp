// Copyright (c) 2026, Open AD Kit contributors.
// SPDX-License-Identifier: Apache-2.0
//
// Which faults an operator's re-enable request answers: those that began
// before it, and none that began after it.

#include "controller_harness.hpp"

using namespace harness;

int main()
{
  return run({
      // Too short plans arrive at each 0.1 s from 2.0 to 2.7 s. The one at 2.5 s
      // comes after the press at 2.42 s and before the control cycle at 2.54 s.
      {"press before another fault with the same reason", 6.0,
        [](double t, Inputs & in) {
          static const auto good = in.plan_x;
          in.plan_x = t >= 2.0 && t < 2.75 ? std::vector<double>{0, 1} : good;
          in.press = (t >= 2.415 && t < 4.0) || t >= 5.0;
        },
        [] {
          expectDecision(NORMAL, 0.15, 1.95);
          expectDecision(SI_STOP, 2.1, 5.0);
          expectDecision(NORMAL, 5.2, 6.0);  // a press after the last fault
        }},
      // Odometry and steering reports stop together and come back one by one.
      {"press after two faults, sources recover in turn", 6.0,
        [](double t, Inputs & in) {
          in.odometry_on = t < 2.0 || t >= 3.5;
          in.steering_on = t < 2.0 || t >= 4.0;
          in.press = t >= 3.0;
        },
        [] {
          expectDecision(SI_STOP, 2.7, 4.0);
          expectDecision(NORMAL, 4.2, 6.0);
        }},
      // The steering reports stop after the press for the odometry.
      {"press between two faults", 7.0,
        [](double t, Inputs & in) {
          in.odometry_on = t < 2.0 || t >= 4.5;
          in.steering_on = t < 3.5 || t >= 4.3;
          in.press = t >= 3.0 && t < 6.0;
          if (t >= 6.0) {in.press = t >= 6.1;}
        },
        [] {
          expectDecision(SI_STOP, 2.5, 6.0);
          expectDecision(NORMAL, 6.3, 7.0);
        }},
      {"press while one source is stale", 5.0,
        [](double t, Inputs & in) {
          in.odometry_on = t < 2.0 || t >= 3.5;
          in.press = t >= 3.0;
        },
        [] {
          expectDecision(SI_STOP, 2.5, 3.5);
          expectDecision(NORMAL, 3.75, 5.0);
        }},
    });
}
