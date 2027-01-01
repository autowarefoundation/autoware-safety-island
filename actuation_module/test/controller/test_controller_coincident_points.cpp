// Copyright (c) 2026, Open AD Kit contributors.
// SPDX-License-Identifier: Apache-2.0
//
// Consecutive trajectory points at the same place must not end the process.

#include "controller_harness.hpp"

using namespace harness;

namespace
{
Scenario drives(const char * name, std::vector<double> plan_x)
{
  return {name, 3.0, [plan_x](double, Inputs & in) {in.plan_x = plan_x;},
    [] {expectDecision(NORMAL, 0.15, 3.0); expectFinite(0.0, 3.0);}};
}
}  // namespace

int main()
{
  return run({
      drives("first two points coincide", {0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10}),
      drives("two points in the middle coincide", {0, 1, 2, 3, 4, 5, 5, 6, 7, 8, 9, 10}),
      drives("last two points coincide", {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 10}),
      {"all points coincide while driving", 4.0,
        [](double t, Inputs & in) {
          if (t >= 2.0) {in.plan_x.assign(12, 3.0);}
        },
        [] {expectDecision(NORMAL, 0.15, 1.9); expectDecision(SI_STOP, 2.1, 4.0);}},
    });
}
