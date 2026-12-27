// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#pragma once

// A skeleton's pose as data: each joint's transform from its parent, to read clips into, mix and put on a model.  A cross-fade is
// blend_poses() with a weight that grows; a layer (an arm that waves over a walk) is it with joint_mask().
//
//   Pose const rest = capture_pose(model);                            // once, as loaded
//   Pose walk = clip_pose(model, *model.animations()[0], t, rest);
//   Pose wave = clip_pose(model, *model.animations()[1], u, rest);
//   apply_pose(model, blend_poses(walk, wave, 1.0f, joint_mask(model, "right_shoulder")));

#include <span>
#include <string>
#include <vector>

#include <rove/transform.h>

#include "forward.h"

namespace edge
{

class Model;
struct Animation;

struct Pose
{
	std::vector<rove::trs<float>> joints;       // local, in Model::joints()'s order
};

/// The model's joints as they are.  std::invalid_argument for a joint whose transform is sheared or of no scale.
Pose capture_pose(Model const &model);

/// `base` with what `clip` animates as it is at `time` (seconds; held at its ends).  The model is not moved.  std::invalid_argument
/// for a clip on joints that are not this model's, a base of another number of joints, or a time that is not finite.
Pose clip_pose(Model const &model, Animation const &clip, float time, Pose const &base);

/// From `a` (weight 0) to `b` (weight 1): translations and scales lerped, rotations slerped by the shorter arc.  With `mask`, joint
/// i's weight is weight * mask[i].  std::invalid_argument for poses or a mask of different sizes, a weight or mask value not 0 to 1.
Pose blend_poses(Pose const &a, Pose const &b, float weight);
Pose blend_poses(Pose const &a, Pose const &b, float weight, std::span<float const> mask);

/// 1 for the joint of this name and all under it, 0 for the rest.  std::invalid_argument for no such joint.
std::vector<float> joint_mask(Model const &model, std::string const &root);

/// The joints set to the pose and rebuilt (Model::rebuild_joints(): the model is posed by hand).  std::invalid_argument for a pose
/// of another number of joints, std::logic_error for a joint that has not one transform; the model is then as it was.
void apply_pose(Model &model, Pose const &pose);

}
