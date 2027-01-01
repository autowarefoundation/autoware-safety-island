// Copyright (c) 2026, Open AD Kit contributors.
// SPDX-License-Identifier: Apache-2.0
//
// Runs the real Controller (SI_CONTROL with the Autoware trajectory, real MPC
// and PID) on the host in simulated time. Only DDS is replaced.
//
// A scenario sets the inputs as a function of the time and checks what was
// published. Each one runs in a process of its own, so a controller that ends
// the process (std::exit, abort, a crash) fails its scenario.

#ifndef CONTROLLER_HARNESS_HPP_
#define CONTROLLER_HARNESS_HPP_

#include <functional>
#include <string>
#include <vector>

namespace harness
{

/// What the vehicle and Autoware send: feedback every 30 ms, a plan every 100 ms.
/// The defaults drive straight on at 5 m/s with every input healthy.
struct Inputs
{
  bool steering_on = true, odometry_on = true, accel_on = true, plan_on = true;
  double steering = 0.0, speed = 5.0, accel = 0.0;  // rad, m/s, m/s^2
  std::vector<double> plan_x = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};  // m
  double plan_speed = 5.0, plan_end_speed = 5.0;    // m/s, the latter of the last point
  bool press = false;                               // the operator's re-enable, sent at a change
};

enum Decision {NORMAL = 0, SI_STOP = 1, HOLD = 2};

/// One /control/safety_island/approved_request.
struct Output
{
  double t;
  int decision;
  unsigned fault;
  double steering, steering_rate, speed, accel;
};

struct Scenario
{
  const char * name;
  double end;                                     // s
  std::function<void(double t, Inputs &)> drive;  // before each step of 10 ms
  std::function<void()> check;                    // afterwards
};

/// The outputs published from `from` to `to`. Fails the scenario when there are none.
std::vector<Output> outputs(double from, double to);
void expectDecision(Decision decision, double from, double to);
void expectFinite(double from, double to);
void expect(bool condition, const std::string & what);

/// Runs the scenarios; the exit status for main().
int run(const std::vector<Scenario> & scenarios);

}  // namespace harness

#endif  // CONTROLLER_HARNESS_HPP_
