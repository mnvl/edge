// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#include "pose.h"

#include <cmath>
#include <memory>
#include <stdexcept>

#include "animation.h"
#include "joint.h"
#include "model.h"

namespace edge
{

namespace
{

void check_size(Pose const &pose, std::size_t joints)
{
	if (pose.joints.size() != joints)
		throw std::invalid_argument("a pose of " + std::to_string(pose.joints.size()) + " joints for " + std::to_string(joints));
}

void check_weight(float weight)
{
	if (!(weight >= 0.0f && weight <= 1.0f))
		throw std::invalid_argument("a blend weight of " + std::to_string(weight) + ", not 0 to 1");
}

}

Pose capture_pose(Model const &model)
{
	model.ensure_joints();
	Pose pose;
	pose.joints.reserve(model.joints().size());
	for (auto const &joint : model.joints())
	{
		rove::matrix<4, 4> local;
		local.identity();
		for (Joint::Transform const &transform : joint->transforms)
			local *= transform.matrix;
		pose.joints.push_back(rove::to_trs(local));
	}
	return pose;
}

Pose clip_pose(Model const &model, Animation const &clip, float time, Pose const &base)
{
	check_size(base, model.joints().size());
	if (!std::isfinite(time))
		throw std::invalid_argument("clip_pose: a time that is not finite");
	Pose pose = base;
	for (Sampler const &sampler : clip.samplers)
	{
		std::shared_ptr<Joint> const joint = sampler.joint();
		if (!joint || joint->index >= model.joints().size() || model.joints()[joint->index] != joint)
			throw std::invalid_argument("clip_pose: clip '" + clip.name + "' is not on this model's joints");
		Sampler::Key const key = sampler.key_at(time);
		pose.joints[joint->index] = rove::trs<float>(key.translation, key.rotation, key.scale);
	}
	return pose;
}

Pose blend_poses(Pose const &a, Pose const &b, float weight)
{
	check_size(b, a.joints.size());
	check_weight(weight);
	Pose pose;
	pose.joints.reserve(a.joints.size());
	for (std::size_t i = 0; i < a.joints.size(); ++i)
		pose.joints.push_back(rove::lerp(a.joints[i], b.joints[i], weight));
	return pose;
}

Pose blend_poses(Pose const &a, Pose const &b, float weight, std::span<float const> mask)
{
	check_size(b, a.joints.size());
	check_weight(weight);
	if (mask.size() != a.joints.size())
		throw std::invalid_argument("a mask of " + std::to_string(mask.size()) + " joints for " + std::to_string(a.joints.size()));
	Pose pose;
	pose.joints.reserve(a.joints.size());
	for (std::size_t i = 0; i < a.joints.size(); ++i)
	{
		check_weight(mask[i]);
		pose.joints.push_back(rove::lerp(a.joints[i], b.joints[i], weight * mask[i]));
	}
	return pose;
}

std::vector<float> joint_mask(Model const &model, std::string const &root)
{
	std::vector<float> mask(model.joints().size(), 0.0f);
	bool found = false;
	for (auto const &joint : model.joints())
		for (std::shared_ptr<Joint> up = joint; up; up = up->parent.lock())
			if (up->name == root)
			{
				mask[joint->index] = 1.0f;
				found = true;
				break;
			}
	if (!found)
		throw std::invalid_argument("joint_mask: no joint '" + root + "'");
	return mask;
}

void apply_pose(Model &model, Pose const &pose)
{
	check_size(pose, model.joints().size());
	model.ensure_joints();
	for (auto const &joint : model.joints())
		if (joint->transforms.size() != 1)
			throw std::logic_error("apply_pose: joint '" + joint->name + "' has " + std::to_string(joint->transforms.size()) +
				" transforms, not one");
	for (std::size_t i = 0; i < pose.joints.size(); ++i)
		model.joints()[i]->transforms.front().matrix = pose.joints[i].to_matrix();
	model.rebuild_joints();
}

}
