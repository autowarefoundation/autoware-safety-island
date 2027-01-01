// Copyright (c) 2026, Open AD Kit contributors.
// SPDX-License-Identifier: Apache-2.0
//
// What the trajectory ingress does to a trajectory before the follower gets
// it. Pure logic without message headers, tested on the host.

#ifndef AUTOWARE__TRAJECTORY_FOLLOWER_NODE__TRAJECTORY_INGRESS_HPP_
#define AUTOWARE__TRAJECTORY_FOLLOWER_NODE__TRAJECTORY_INGRESS_HPP_

#include <cmath>
#include <cstddef>
#include <vector>

namespace autoware::motion::control::trajectory_follower_node
{

/// Points closer than this to the one before them are the same place.
constexpr double kCoincidentPointsM = 1e-3;

/// Merges consecutive points at the same place. The MPC interpolates over the
/// arc length, which has to increase from point to point: the interpolation
/// ends the process (std::exit) when it does not. Of the merged points the
/// slowest is kept, so a stop point on top of a moving one remains a stop.
template<class PointT>
void mergeCoincidentPoints(std::vector<PointT> & points)
{
  std::size_t kept = 0;
  for (std::size_t i = 1; i < points.size(); ++i) {
    const auto & a = points[kept].pose.position;
    const auto & b = points[i].pose.position;
    if (std::hypot(b.x - a.x, b.y - a.y) >= kCoincidentPointsM) {
      points[++kept] = points[i];
    } else if (
      std::fabs(points[i].longitudinal_velocity_mps) <
      std::fabs(points[kept].longitudinal_velocity_mps))
    {
      // Keep the place: a run of tiny steps must not creep along unnoticed.
      const auto position = a;
      points[kept] = points[i];
      points[kept].pose.position = position;
    }
  }
  if (!points.empty()) {
    points.resize(kept + 1);
  }
}

}  // namespace autoware::motion::control::trajectory_follower_node

#endif  // AUTOWARE__TRAJECTORY_FOLLOWER_NODE__TRAJECTORY_INGRESS_HPP_
