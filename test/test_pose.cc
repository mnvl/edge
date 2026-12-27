// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

// Contract of poses as data (pose.h): a model's joints taken as translations, turns and scales, a clip read into them without moving
// the model, two blended (all joints or a masked part), and one put back on the model.

#include <cmath>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include <boost/test/unit_test.hpp>

#include "animated_model.h"
#include "animation.h"
#include "joint.h"
#include "null_renderer.h"
#include "pose.h"
#include "test_fixture.h"

using namespace edge;

namespace
{

using vec3 = rove::vec<3>;
float const PI = 3.14159265f;

rove::quaternion<> about_z(float angle)
{
	return rove::axis_angle(vec3(0, 0, 1), angle);
}

/// root -> spine -> hand, and a leg under the root; each one unit up (the hand: along x) from its parent.
std::shared_ptr<AnimatedModelPTBNJWT> skeleton()
{
	auto model = std::make_shared<AnimatedModelPTBNJWT>(std::make_shared<NullRenderer>(8, 8));
	char const *const names[4] = {"root", "spine", "hand", "leg"};
	int const parents[4] = {-1, 0, 1, 0};
	for (int i = 0; i < 4; ++i)
	{
		std::shared_ptr<Joint> const joint = model->add_joint();
		joint->name = names[i];
		joint->transforms.push_back({"t", rove::translation_matrix(i == 2 ? vec3(1, 0, 0) : vec3(0, 1, 0))});
		if (parents[i] >= 0)
		{
			joint->parent = model->joints()[parents[i]];
			model->joints()[parents[i]]->children.push_back(joint);
		}
	}
	model->rebuild_joints();
	return model;
}

/// A clip that over one second turns `joint` a quarter about z, one unit up from its parent.
Animation turn_of(std::shared_ptr<Joint> const &joint)
{
	Animation clip;
	Sampler sampler;
	sampler.set_target(joint, "t");
	sampler.add_sample({0, vec3(0, 1, 0), rove::quaternion<>(), vec3(1, 1, 1)});
	sampler.add_sample({1, vec3(0, 1, 0), about_z(PI / 2), vec3(1, 1, 1)});
	clip.samplers.push_back(sampler);
	return clip;
}

vec3 where(Model const &model, int joint)
{
	rove::matrix<4, 4> const &m = model.joints()[joint]->matrix;
	return vec3(m.ij[3][0], m.ij[3][1], m.ij[3][2]);
}

void check_at(vec3 const &got, vec3 const &expected)
{
	BOOST_CHECK_MESSAGE(length(got - expected) < 1e-5f, got.x << " " << got.y << " " << got.z << ", expected " << expected.x << " "
		<< expected.y << " " << expected.z);
}

}

BOOST_AUTO_TEST_SUITE(pose)

BOOST_AUTO_TEST_CASE(a_captured_pose_put_back_changes_nothing)
{
	auto const model = skeleton();
	Pose const rest = capture_pose(*model);
	BOOST_REQUIRE_EQUAL(rest.joints.size(), 4u);
	check_at(rest.joints[2].translation, vec3(1, 0, 0));
	apply_pose(*model, rest);
	check_at(where(*model, 2), vec3(1, 2, 0));
	check_at(where(*model, 3), vec3(0, 2, 0));
}

BOOST_AUTO_TEST_CASE(a_clip_is_read_without_moving_the_model_and_leaves_what_it_does_not_animate)
{
	auto const model = skeleton();
	Pose base = capture_pose(*model);
	base.joints[3].translation = vec3(7, 0, 0);
	Animation const clip = turn_of(model->joints()[1]);
	std::uint64_t const serial = model->pose_serial();
	Pose const end = clip_pose(*model, clip, 1, base);
	BOOST_CHECK_EQUAL(model->pose_serial(), serial);
	check_at(where(*model, 2), vec3(1, 2, 0));
	check_at(end.joints[3].translation, vec3(7, 0, 0));
	apply_pose(*model, end);
	BOOST_CHECK_GT(model->pose_serial(), serial);
	check_at(where(*model, 2), vec3(0, 3, 0));         // the hand swung up
	check_at(where(*model, 3), vec3(7, 1, 0));
}

BOOST_AUTO_TEST_CASE(halfway_between_two_poses_is_half_the_turn_by_the_short_way)
{
	auto const model = skeleton();
	Pose const rest = capture_pose(*model);
	Pose turned = clip_pose(*model, turn_of(model->joints()[1]), 1, rest);
	turned.joints[3].scale = vec3(3, 3, 3);
	for (bool negated : {false, true})
	{
		Pose other = turned;
		if (negated)
			other.joints[1].rotation = -other.joints[1].rotation;       // the same turn
		Pose const half = blend_poses(rest, other, 0.5f);
		check_at(half.joints[1].rotation * vec3(1, 0, 0), vec3(std::cos(PI / 4), std::sin(PI / 4), 0));
		check_at(half.joints[3].scale, vec3(2, 2, 2));
	}
	check_at(blend_poses(rest, turned, 0).joints[1].rotation * vec3(1, 0, 0), vec3(1, 0, 0));
	check_at(blend_poses(rest, turned, 1).joints[1].rotation * vec3(1, 0, 0), vec3(0, 1, 0));
}

BOOST_AUTO_TEST_CASE(a_mask_holds_the_joints_under_one_and_a_blend_goes_by_it)
{
	auto const model = skeleton();
	std::vector<float> const upper = joint_mask(*model, "spine");
	std::vector<float> const expected = {0, 1, 1, 0};
	BOOST_CHECK_EQUAL_COLLECTIONS(upper.begin(), upper.end(), expected.begin(), expected.end());
	BOOST_CHECK_THROW(joint_mask(*model, "tail"), std::invalid_argument);

	Pose const rest = capture_pose(*model);
	Pose other = rest;
	for (auto &joint : other.joints)
		joint.translation = vec3(10, 10, 10);
	Pose const mixed = blend_poses(rest, other, 0.5f, std::vector<float>{0, 1, 0.5f, 0});
	check_at(mixed.joints[0].translation, vec3(0, 1, 0));
	check_at(mixed.joints[1].translation, vec3(5, 5.5f, 5));
	check_at(mixed.joints[2].translation, vec3(3.25f, 2.5f, 2.5f));
	check_at(mixed.joints[3].translation, vec3(0, 1, 0));
}

BOOST_AUTO_TEST_CASE(what_does_not_fit_is_refused)
{
	auto const model = skeleton();
	auto const other = skeleton();
	Pose const rest = capture_pose(*model);
	Pose short_one = rest;
	short_one.joints.pop_back();
	float const nan = std::numeric_limits<float>::quiet_NaN();
	BOOST_CHECK_THROW(blend_poses(rest, short_one, 0.5f), std::invalid_argument);
	BOOST_CHECK_THROW(blend_poses(rest, rest, -0.1f), std::invalid_argument);
	BOOST_CHECK_THROW(blend_poses(rest, rest, 1.1f), std::invalid_argument);
	BOOST_CHECK_THROW(blend_poses(rest, rest, nan), std::invalid_argument);
	BOOST_CHECK_THROW(blend_poses(rest, rest, 0.5f, std::vector<float>{1, 1}), std::invalid_argument);
	BOOST_CHECK_THROW(blend_poses(rest, rest, 0.5f, std::vector<float>{1, 1, 2, 0}), std::invalid_argument);
	BOOST_CHECK_THROW(apply_pose(*model, short_one), std::invalid_argument);
	BOOST_CHECK_THROW(clip_pose(*model, turn_of(model->joints()[1]), 0, short_one), std::invalid_argument);
	BOOST_CHECK_THROW(clip_pose(*model, turn_of(other->joints()[1]), 0, rest), std::invalid_argument);       // another model's clip
	BOOST_CHECK_THROW(clip_pose(*model, turn_of(model->joints()[1]), nan, rest), std::invalid_argument);
}

/// A real skinned glTF: a clip read and applied gives the joints the matrices Animation::pose() gives them.
BOOST_AUTO_TEST_CASE(a_clip_applied_as_a_pose_is_the_clip)
{
	auto const renderer = std::make_shared<NullRenderer>(8, 8);
	std::string const path = TestFixture::graphic_sources_path() + "test/data/test_figure.glb";
	auto const played = std::make_shared<AnimatedModelPTBNJWT>(renderer), posed = std::make_shared<AnimatedModelPTBNJWT>(renderer);
	played->load_from_gltf(path);
	posed->load_from_gltf(path);
	played->bind_animations();
	BOOST_REQUIRE(!played->animations().empty());
	Animation &clip = *played->animations()[0];
	float const time = float(clip.duration()) * 0.37f;
	clip.pose(time);
	apply_pose(*posed, clip_pose(*posed, *posed->animations()[0], time, capture_pose(*posed)));
	for (size_t i = 0; i < played->joints().size(); ++i)
		for (int c = 0; c < 4; ++c)
			for (int r = 0; r < 4; ++r)
				BOOST_CHECK_SMALL(played->joints()[i]->matrix.ij[c][r] - posed->joints()[i]->matrix.ij[c][r], 1e-3f);
}

BOOST_AUTO_TEST_SUITE_END()
