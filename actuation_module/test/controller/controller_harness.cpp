// Copyright (c) 2026, Open AD Kit contributors.
// SPDX-License-Identifier: Apache-2.0

#include "controller_harness.hpp"

#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>

#include "autoware/trajectory_follower_node/controller_node.hpp"

namespace
{
constexpr int kStepMs = 10;
int g_ms = -kStepMs;
const harness::Scenario * g_scenario = nullptr;
harness::Inputs g_in;
std::vector<harness::Output> g_outputs;
std::vector<TrajectoryPointMsg> g_points;
int g_failures = 0;

builtin_interfaces_msg_Time stamp()
{
  builtin_interfaces_msg_Time t{};
  t.sec = 1000 + g_ms / 1000;
  t.nanosec = static_cast<uint32_t>(g_ms % 1000) * 1000000u;
  return t;
}

template<typename T>
void deliver(const char * topic, const T & m) {harness::inbox[topic] = std::make_shared<T>(m);}

void sendFeedback()
{
  if (g_in.steering_on) {
    SteeringReportMsg m{};
    m.steering_tire_angle = static_cast<float>(g_in.steering);
    deliver("/vehicle/status/steering_status", m);
  }
  if (g_in.odometry_on) {
    OdometryMsg m{};
    m.header.stamp = stamp();
    m.pose.pose.orientation.w = 1.0;
    m.twist.twist.linear.x = g_in.speed;
    deliver("/localization/kinematic_state", m);
  }
  if (g_in.accel_on) {
    AccelWithCovarianceStampedMsg m{};
    m.accel.accel.linear.x = g_in.accel;
    deliver("/localization/acceleration", m);
  }
}

void sendPlan()
{
  g_points.assign(g_in.plan_x.size(), TrajectoryPointMsg{});
  for (std::size_t i = 0; i < g_points.size(); ++i) {
    g_points[i].pose.position.x = g_in.plan_x[i];
    g_points[i].pose.orientation.w = 1.0;
    g_points[i].longitudinal_velocity_mps =
      static_cast<float>(i + 1 == g_points.size() ? g_in.plan_end_speed : g_in.plan_speed);
  }
  TrajectoryMsg_Raw m{};
  m.header.stamp = stamp();
  m.points._length = m.points._maximum = static_cast<uint32_t>(g_points.size());
  m.points._buffer = g_points.data();
  deliver("/planning/trajectory", m);
}

int runChild(const harness::Scenario & s, const std::string & log)
{
  using autoware::motion::control::trajectory_follower_node::Controller;
  using autoware::motion::control::trajectory_follower_node::StartupConfig;
  if (!std::freopen(log.c_str(), "w", stdout)) {return 2;}
  std::setvbuf(stdout, nullptr, _IONBF, 0);  // a crash must not lose the last lines
  dup2(fileno(stdout), STDERR_FILENO);
  alarm(120);
  g_scenario = &s;
  auto * controller = new Controller(StartupConfig::fromValues("si", "autoware"));
  controller->spin();
  controller->wait_for_completion();
  return 2;  // nextStep() ends the process
}
}  // namespace

// The simulation's time in place of the computer's.
std::chrono::steady_clock::time_point std::chrono::steady_clock::now() noexcept
{
  return time_point(milliseconds(1000 + g_ms));
}
std::chrono::system_clock::time_point std::chrono::system_clock::now() noexcept
{
  return time_point(duration_cast<duration>(milliseconds(1700000000000LL + g_ms)));
}
extern "C" int usleep(useconds_t) {return 0;}

void harness::nextStep()
{
  g_ms += kStepMs;
  const double t = g_ms / 1000.0;
  if (t > g_scenario->end) {
    g_scenario->check();
    std::_Exit(g_failures == 0 ? 0 : 1);
  }
  const bool pressed = g_in.press;
  g_scenario->drive(t, g_in);
  inbox.clear();
  if (g_ms == 0) {
    OperationModeStateMsg m{};
    m.mode = OPERATION_MODE_STATE_AUTONOMOUS;
    m.is_autoware_control_enabled = true;
    deliver("/system/operation_mode/state", m);
  }
  if (g_ms % 30 == 0) {sendFeedback();}
  if (g_ms % 100 == 0 && g_in.plan_on) {sendPlan();}
  if (g_in.press != pressed) {
    BoolMsg m{};
    m.data = g_in.press;
    deliver("/control/safety_island/reenable", m);
  }
}

void harness::published(const std::string & topic, const void * sample)
{
  if (topic != "/control/safety_island/approved_request") {return;}
  const auto & m = *static_cast<const ApprovedRequestMsg *>(sample);
  const auto & lat = m.control.lateral;
  const auto & lon = m.control.longitudinal;
  g_outputs.push_back(
    {g_ms / 1000.0, m.decision, m.fault_id, lat.steering_tire_angle,
      lat.steering_tire_rotation_rate, lon.velocity, lon.acceleration});
  static const char * const names[] = {"NORMAL", "SI_STOP", "HOLD"};
  std::printf(
    "t=%.2f %s fault %u steer %.4f speed %.2f accel %.2f\n", g_ms / 1000.0,
    m.decision < 3 ? names[m.decision] : "?", static_cast<unsigned>(m.fault_id),
    lat.steering_tire_angle, lon.velocity, lon.acceleration);
}

void harness::expect(bool condition, const std::string & what)
{
  if (!condition) {
    ++g_failures;
    std::printf("EXPECTED %s\n", what.c_str());
  }
}

std::vector<harness::Output> harness::outputs(double from, double to)
{
  std::vector<Output> found;
  for (const auto & o : g_outputs) {
    if (o.t >= from - 1e-6 && o.t <= to + 1e-6) {found.push_back(o);}
  }
  expect(!found.empty(), "an output from " + std::to_string(from) + " to " + std::to_string(to));
  return found;
}

void harness::expectDecision(Decision decision, double from, double to)
{
  static const char * const names[] = {"NORMAL", "SI_STOP", "HOLD"};
  for (const auto & o : outputs(from, to)) {
    expect(
      o.decision == decision,
      std::string(names[decision]) + " at t=" + std::to_string(o.t).substr(0, 5));
  }
}

void harness::expectFinite(double from, double to)
{
  for (const auto & o : outputs(from, to)) {
    expect(
      std::isfinite(o.steering) && std::isfinite(o.steering_rate) && std::isfinite(o.speed) &&
      std::isfinite(o.accel), "finite values at t=" + std::to_string(o.t).substr(0, 5));
  }
}

int harness::run(const std::vector<Scenario> & scenarios)
{
  int failed = 0;
  for (const auto & s : scenarios) {
    std::string log = "controller_test_" + std::string(s.name) + ".log";
    for (auto & c : log) {if (c == ' ' || c == '/') {c = '_';}}
    std::fflush(stdout);
    const pid_t child = fork();
    if (child == 0) {std::_Exit(runChild(s, log));}
    int status = 0;
    waitpid(child, &status, 0);
    if (WIFEXITED(status) && WEXITSTATUS(status) == 0) {
      std::printf("PASS  %s\n", s.name);
      continue;
    }
    ++failed;
    std::printf("FAIL  %s\n", s.name);
    std::vector<std::string> lines, expected;
    std::ifstream in(log);
    for (std::string line; std::getline(in, line); ) {
      (line.rfind("EXPECTED", 0) == 0 ? expected : lines).push_back(line);
    }
    if (expected.empty()) {
      std::printf(
        "      the controller ended the process: %s %d\n",
        WIFSIGNALED(status) ? "signal" : "exit status",
        WIFSIGNALED(status) ? WTERMSIG(status) : WEXITSTATUS(status));
      for (std::size_t i = lines.size() > 4 ? lines.size() - 4 : 0; i < lines.size(); ++i) {
        std::printf("      %s\n", lines[i].c_str());
      }
    }
    for (std::size_t i = 0; i < expected.size() && i < 4; ++i) {
      std::printf("      %s\n", expected[i].c_str());
    }
    std::printf("      %zu unmet, log: %s\n", expected.size(), log.c_str());
  }
  std::printf("%zu scenarios, %d failed\n", scenarios.size(), failed);
  return failed == 0 ? 0 : 1;
}
