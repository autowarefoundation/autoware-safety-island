// Copyright (c) 2026, Open AD Kit contributors.
// SPDX-License-Identifier: Apache-2.0
//
// The usual behaviour of the controller, which the other controller tests
// build on: it drives, a source that stops latches SI_STOP, the operator resumes.

#include "controller_harness.hpp"

using namespace harness;

int main()
{
  return run({
      {"drives with healthy inputs", 5.0, [](double, Inputs &) {},
        [] {expectDecision(NORMAL, 0.15, 5.0); expectFinite(0.0, 5.0);}},
      {"stops without steering reports and resumes", 6.0,
        [](double t, Inputs & in) {
          in.steering_on = t < 2.0 || t >= 3.0;
          in.press = t >= 4.0;
        },
        [] {
          expectDecision(NORMAL, 0.15, 2.4);
          expectDecision(SI_STOP, 2.7, 4.0);  // latched, also after the reports are back
          expectDecision(NORMAL, 4.2, 6.0);
        }},
    });
}
