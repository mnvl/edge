// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>
#include <vector>
#include <rove/obb.h>
#include "tolerance.h"
#include "log.h"
#include "camera.h"
#include "uber_draw_call.h"
#include "model.h"
#include "animation.h"
#include "renderer.h"
#include "scheduler.h"
#include "triangle_iterator.h"
#include "animated_mesh.h"
#include "model_data.h"

namespace edge
{

template <skinned_vertex_layout V>
BasicAnimatedMesh<V>::BasicAnimatedMesh(Model *model_ptr):
    BasicStaticMesh<V>(model_ptr)
{
}

template <skinned_vertex_layout V>
BasicAnimatedMesh<V>::~BasicAnimatedMesh() = default;

template <skinned_vertex_layout V>
std::shared_ptr<Mesh> BasicAnimatedMesh<V>::shallow_copy() const
{
	std::shared_ptr<BasicAnimatedMesh<V>> copy(new BasicAnimatedMesh(*this));
	copy->palette_.clear();
	copy->palette_pose_ = 0;
	copy->pose_cache_ = pose_cache();      // (made now if this is the first copy: the prototype is never posed)
	return copy;
}

template <skinned_vertex_layout V>
void BasicAnimatedMesh<V>::check()
{
   	if (this->joint_index_transform().size() > MAX_JOINT_MATRICES)
	{
		EDGE_LOG_WARN("mesh '{}' has {} skin joints, but the maximum supported is {}; "
			"joints beyond this limit will not animate correctly",
			this->name(), this->joint_index_transform().size(), MAX_JOINT_MATRICES);
	}

	if (this->vertex_buffer_->size())
	{

		size_t vertices_with_zero_joins = 0;
		size_t vertices_with_zero_weights = 0;

		auto const vertices = std::as_const(*this->vertex_buffer_).read();
		for (V const &vertex : vertices.template as<V const>())
		{
			if (vertex.joints.is_zero())
			{
				vertices_with_zero_joins++;
			}

			if (vertex.weights.is_zero())
			{
				vertices_with_zero_weights++;
			}
		}

		if (vertices_with_zero_joins > 0 || vertices_with_zero_weights > 0) {
			EDGE_LOG_WARN("mesh {}: vertices with zero joints = {}, zero weights = {}, total = {}",
				this->name(),
				vertices_with_zero_joins, vertices_with_zero_weights,
				this->vertex_count());
		}
	}
}

template <skinned_vertex_layout V>
MeshType BasicAnimatedMesh<V>::type() const
{
	return class_type();
}

template <skinned_vertex_layout V>
MeshType BasicAnimatedMesh<V>::class_type()
{
	return MeshType{true, V::FORMAT};
}

template <skinned_vertex_layout V>
void BasicAnimatedMesh<V>::vertices_changed()
{
	BasicStaticMesh<V>::vertices_changed();
	clip_bounds_.reset();
	hand_bounds_.reset();
	worked_out_pose_ = 0;
	pose_cache_.reset();
}

template <skinned_vertex_layout V>
void BasicAnimatedMesh<V>::set_pose_bounds(rove::aabb<3> const &bounds)
{
	clip_bounds_ = bounds;
	hand_bounds_ = bounds;
}

template <skinned_vertex_layout V>
void BasicAnimatedMesh<V>::set_hand_pose_bounds(rove::aabb<3> const &bounds)
{
	hand_bounds_ = bounds;
}

template <skinned_vertex_layout V>
rove::aabb<3> const &BasicAnimatedMesh<V>::pose_bounds() const
{
	if (!clip_bounds_)
	{
		throw std::logic_error("mesh '" + this->name() + "' has no pose box: Model::compute_pose_bounds() was not called");
	}
	return *clip_bounds_;
}

template <skinned_vertex_layout V>
void BasicAnimatedMesh<V>::save_geometry(MeshData &serialized) const
{
	BasicStaticMesh<V>::save_geometry(serialized);
	serialized.pose_bounds = pose_bounds();
}

template <skinned_vertex_layout V>
void BasicAnimatedMesh<V>::load_geometry(MeshData const &serialized, bool pose_box_given)
{
	if (pose_box_given && !serialized.pose_bounds)
	{
		throw std::runtime_error("the file gives no pose box to skinned mesh '" + this->name() + "'");
	}
	if (!pose_box_given && serialized.pose_bounds)
	{
		throw std::runtime_error("skinned mesh '" + this->name() + "' comes with a pose box where its box is to be worked out");
	}
	this->load_vertices(serialized);
	clip_bounds_ = serialized.pose_bounds;
}

template <skinned_vertex_layout V>
rove::obb<3> BasicAnimatedMesh<V>::placed_pose_bounds(rove::matrix<4,4> const &world_matrix) const
{
	Model const *model = Mesh::model();
	if (model && model->cached_pose())
	{
		rove::obb<3> bounds(posed_bounds());
		bounds.transform(world_matrix);
		return bounds;
	}
	if (model && model->posed_by_hand())          // (a pose no clip makes, perhaps: the box given for such, or that of this one, worked out once per pose)
	{
		if (!hand_bounds_ && worked_out_pose_ != model->pose_serial())
		{
			worked_out_bounds_ = pose_cache()->bounds_in(skin_matrices());
			worked_out_pose_ = model->pose_serial();
		}
		rove::obb<3> bounds(hand_bounds_ ? *hand_bounds_ : worked_out_bounds_);
		bounds.transform(world_matrix);
		return bounds;
	}
	rove::obb<3> bounds(pose_bounds());
	bounds.transform(world_matrix);
	return bounds;
}

template <skinned_vertex_layout V>
rove::obb<3> BasicAnimatedMesh<V>::conservative_bounds(std::vector<std::shared_ptr<Joint>> const &, Joint const &,
	rove::matrix<4,4> const &world_matrix) const
{
	return placed_pose_bounds(world_matrix);
}

template <skinned_vertex_layout V>
rove::aabb<3> const &BasicAnimatedMesh<V>::posed_bounds() const
{
	Model const *model = Mesh::model();
	if (!model)
		throw std::logic_error("BasicAnimatedMesh::posed_bounds: a mesh with no model");
	if (!model->cached_pose())
		throw std::logic_error("BasicAnimatedMesh::posed_bounds: the model of mesh '" + this->name() + "' has no cached pose");
	return cached_pose().bounds;
}

template <skinned_vertex_layout V>
std::vector<rove::matrix<4,4>> BasicAnimatedMesh<V>::skin_matrices(std::vector<std::shared_ptr<Joint>> const &joints) const
{
	// (what skins on the CPU reads the joints: a model in a cached pose builds them now)
	if (Model const *model = Mesh::model())
		model->ensure_joints();
	std::vector<rove::matrix<4,4>> result;
	result.reserve(this->joint_index_transform().size());
	for (std::size_t const joint_index : this->joint_index_transform())
	{
		result.push_back(joints[joint_index]->matrix * this->inverted_bind_matrices()[joint_index]);
	}
	return result;
}

template <skinned_vertex_layout V>
std::vector<rove::matrix<4,4>> const &BasicAnimatedMesh<V>::skin_matrices() const
{
	Model const *model = Mesh::model();
	if (!model)
		throw std::logic_error("BasicAnimatedMesh::skin_matrices: a mesh with no model");
	if (model->cached_pose())
		return cached_pose().palette;
	if (palette_pose_ != model->pose_serial())
	{
		palette_ = skin_matrices(model->joints());
		palette_pose_ = model->pose_serial();
	}
	return palette_;
}

namespace
{

/// Calls @p f(skin joint, weight) for every skin joint that pulls @p vertex, as vertex_skin.glsl weighs them.  Throws
/// std::runtime_error for a joint the skin does not have (@p joints_count of them).
template<class V, class F>
void for_each_influence(V const &vertex, std::size_t joints_count, std::string const &mesh_name, F &&f)
{
	for (std::size_t j = 0; j < 8; ++j)
	{
		rove::scalar const weight = vertex.weights.i[j];
		if (weight == 0.0f)
		{
			continue;
		}
		std::size_t const joint = vertex.joints.i[j];
		if (joint >= joints_count)
		{
			throw std::runtime_error("mesh '" + mesh_name + "' has vertices weighted to skin joint " + std::to_string(joint) +
				" but the skin has only " + std::to_string(joints_count) + " joints");
		}
		f(joint, weight);
	}
}

/// A blended direction, unit length again (a zero one stays zero: the shader's sanitising treats it the same way).
void renormalize(rove::vec<3> &v)
{
	rove::scalar const length = v.length();
	if (length > 1e-5f)
	{
		v = v / length;
	}
}

}

template <skinned_vertex_layout V>
std::shared_ptr<AnimatedMeshCache> const &BasicAnimatedMesh<V>::pose_cache() const
{
	if (!pose_cache_)
	{
		rove::aabb<3> null_box;
		null_box.null();
		std::vector<rove::aabb<3>> boxes(this->joint_index_transform().size(), null_box);
		for (V const &vertex : this->vertices())
			for_each_influence(vertex, boxes.size(), this->name(), [&](std::size_t joint, rove::scalar) {
				boxes[joint].extend(vertex.position);
			});
		pose_cache_ = std::make_shared<AnimatedMeshCache>(std::move(boxes));
	}
	return pose_cache_;
}

template <skinned_vertex_layout V>
CachedPose const &BasicAnimatedMesh<V>::cached_pose() const
{
	Model const *model = Mesh::model();
	if (!model)
		throw std::logic_error("BasicAnimatedMesh: a mesh with no model has no cached pose");
	std::optional<PoseKey> const key = model->cached_pose();
	if (!key)
		throw std::logic_error("BasicAnimatedMesh: the model of mesh '" + this->name() + "' has no cached pose");
	AnimatedMeshCache &cache = *pose_cache();
	if (CachedPose const *found = cache.find(*key))
		return *found;
	model->ensure_joints();
	CachedPose pose;
	pose.palette = skin_matrices(model->joints());
	pose.bounds = cache.bounds_in(pose.palette);
	return cache.insert(*key, std::move(pose));
}

template <skinned_vertex_layout V>
std::vector<typename BasicAnimatedMesh<V>::SkinnedVertex> BasicAnimatedMesh<V>::skin(
	std::vector<std::shared_ptr<Joint>> const &joints) const
{
	std::vector<rove::matrix<4,4>> const skin_matrices = this->skin_matrices(joints);

	std::vector<SkinnedVertex> result;
	result.reserve(this->vertices().size());
	for (typename BasicAnimatedMesh<V>::vertex_type const &vertex : this->vertices())
	{
		// vertex_skin.glsl: the weighted sum of the joints' images of the
		// position; a vertex with no weight at all lands on the origin.
		SkinnedVertex skinned{rove::vec<3>(0, 0, 0)};
		for_each_influence(vertex, skin_matrices.size(), this->name(), [&](std::size_t joint, rove::scalar weight) {
			rove::matrix<4,4> const &m = skin_matrices[joint];
			skinned.position += rove::transform_point(m, vertex.position) * weight;
		});
		result.push_back(skinned);
	}
	return result;
}

template <skinned_vertex_layout V>
V BasicAnimatedMesh<V>::skinned_vertex(V const &vertex, std::span<rove::matrix<4,4> const> skin_matrices) const
{
	// the bones' matrices are summed once, as edge_skin.glsl does, for the point and the directions
	rove::scalar sum[4][4] = {};
	for_each_influence(vertex, skin_matrices.size(), this->name(), [&](std::size_t joint, rove::scalar weight) {
		rove::matrix<4,4> const &m = skin_matrices[joint];
		for (int c = 0; c < 4; ++c)
			for (int r = 0; r < 4; ++r)
				sum[c][r] += m.ij[c][r] * weight;
	});
	auto const turned = [&sum](rove::vec<3> const &d) {
		return rove::vec<3>(sum[0][0] * d.x + sum[1][0] * d.y + sum[2][0] * d.z, sum[0][1] * d.x + sum[1][1] * d.y + sum[2][1] * d.z,
			sum[0][2] * d.x + sum[1][2] * d.y + sum[2][2] * d.z);
	};
	V out = vertex;
	out.position = turned(vertex.position) + rove::vec<3>(sum[3][0], sum[3][1], sum[3][2]);
	out.normal = turned(vertex.normal);
	if constexpr ((V::FORMAT & GenericVertex::FORMAT_TANGENT) != 0)
	{
		out.tangent = turned(vertex.tangent);
		out.binormal = turned(vertex.binormal);
	}
	renormalize(out.normal);
	if constexpr ((V::FORMAT & GenericVertex::FORMAT_TANGENT) != 0)
	{
		renormalize(out.tangent);
		renormalize(out.binormal);
	}
	return out;
}

template <skinned_vertex_layout V>
std::vector<V> BasicAnimatedMesh<V>::skinned_vertices(std::vector<std::shared_ptr<Joint>> const &joints) const
{
	std::vector<rove::matrix<4,4>> const skin_matrices = this->skin_matrices(joints);

	std::vector<V> result;
	result.reserve(this->vertices().size());
	for (V const &vertex : this->vertices())
	{
		result.push_back(skinned_vertex(vertex, skin_matrices));
	}
	return result;
}

template <skinned_vertex_layout V>
rove::aabb<3> BasicAnimatedMesh<V>::exact_bounds(std::vector<std::shared_ptr<Joint>> const &joints, Joint const &,
	rove::matrix<4,4> const &world_matrix) const
{
	if (this->vertices().empty())
	{
		throw std::runtime_error("failed to compute bounds: no vertices in mesh '" + this->name() + "'");
	}

	rove::aabb<3> bounds;
	bounds.null();
	for (SkinnedVertex const &vertex : skin(joints))
	{
		bounds.extend(rove::transform_point(world_matrix, vertex.position));
	}
	return bounds;
}

template <skinned_vertex_layout V>
void BasicAnimatedMesh<V>::for_each_triangle(std::vector<std::shared_ptr<Joint>> const &joints, Joint const &,
	rove::matrix<4,4> const &world_matrix, unsigned lod, Mesh::triangle_visitor const &visit) const
{
	std::vector<SkinnedVertex> const vertices = skin(joints);
	TriangleIterator<SkinnedVertex, typename BasicAnimatedMesh<V>::index_type, Mesh::Triangles>
		tris(vertices, this->indices(), this->triangles_of_lod(lod), world_matrix);
	for (auto const &tri : tris)
	{
		visit(tri);
	}
}

template <skinned_vertex_layout V>
void BasicAnimatedMesh<V>::draw(Scheduler &scheduler, Joint *joint_ptr, std::shared_ptr<Camera> const &camera,
	rove::matrix<4,4> const &world_matrix, unsigned lod)
{
	// Cull against the box that holds the mesh in every pose, not the bind pose: a walking foot swings well outside it.
	rove::obb<3> const bounds = placed_pose_bounds(world_matrix);

	if (scheduler.drop_unseen() && !this->always_visible_ && camera && !camera->frustum().test_intersection(bounds))
	{
		typename Mesh::triangles_list_type const &level = this->triangles_of_lod(lod);
		uint64_t triangles_dropped = 0;
		for (auto const &triangles : level)
			triangles_dropped += triangles.triangles_count;
		scheduler.count_dropped(level.size(), triangles_dropped);
		return;
	}
	// one palette for the calls (shared, not copied for each)
	SharedMatrices const joint_matrix_array = std::make_shared<std::vector<rove::matrix<4,4>> const>(skin_matrices());
	this->add_draw_calls(scheduler, camera, world_matrix, bounds, lod, nullptr, joint_matrix_array, this->always_visible_);
}

template <skinned_vertex_layout V>
void BasicAnimatedMesh<V>::draw_instances(Scheduler &scheduler, Joint *joint_ptr, std::shared_ptr<Camera> const &camera,
	std::vector<rove::matrix<4,4>> const &world_matrices, unsigned lod)
{
	if (world_matrices.empty())
		return;
	// one palette and one list of instances for the calls (shared, not copied for each)
	SharedMatrices const joint_matrix_array = std::make_shared<std::vector<rove::matrix<4,4>> const>(skin_matrices());
	SharedMatrices const instances = std::make_shared<std::vector<rove::matrix<4,4>> const>(world_matrices);
	// the pose's box in the model's own space, each instance placing it by its world
	rove::obb<3> const bounds = placed_pose_bounds(rove::matrix<4,4>());

	this->add_draw_calls(scheduler, camera, rove::matrix<4,4>(), bounds, lod, instances, joint_matrix_array, this->always_visible_);
}

template <skinned_vertex_layout V>
void BasicAnimatedMesh<V>::compute_pose_bounds(Model &model, float margin)
{
	std::vector<BasicAnimatedMesh<V> *> skinned;
	for (std::shared_ptr<Mesh> const &mesh : model.meshes())
	{
		if (auto *animated = dynamic_cast<BasicAnimatedMesh<V> *>(mesh.get()))
		{
			skinned.push_back(animated);
		}
	}
	if (skinned.empty())
	{
		return;
	}

	// The joints go back where they are when this is done.
	std::vector<rove::matrix<4,4>> bind;
	for (std::shared_ptr<Joint> const &joint : model.joints())
	{
		bind.push_back(joint->local);
	}

	struct Walk
	{
		rove::aabb<3> box;
		std::vector<rove::vec<3>> previous;
		rove::scalar step = 0;           // the farthest a vertex has moved between two successive samples of a clip
	};
	std::vector<Walk> walks(skinned.size());
	for (Walk &walk : walks)
	{
		walk.box.null();
	}

	auto sample = [&](bool first_of_clip) {
		model.rebuild_joints();
		for (size_t m = 0; m < skinned.size(); ++m)
		{
			auto const positions = skinned[m]->skin(model.joints());
			Walk &walk = walks[m];
			for (size_t i = 0; i < positions.size(); ++i)
			{
				walk.box.extend(positions[i].position);
				if (!first_of_clip)
				{
					walk.step = std::max(walk.step, (positions[i].position - walk.previous[i]).length());
				}
			}
			walk.previous.resize(positions.size());
			for (size_t i = 0; i < positions.size(); ++i)
			{
				walk.previous[i] = positions[i].position;
			}
		}
	};

	sample(true);
	for (std::shared_ptr<Animation> const &clip : model.animations())
	{
		// from time 0 (before its first key a clip holds that key's pose) to its last key
		rove::scalar const end = clip->duration();
		int const steps = std::max(1, int(std::ceil(end * POSE_SAMPLES_PER_SECOND)));
		for (int i = 0; i <= steps; ++i)
		{
			rove::scalar const t = i == steps ? end : end * rove::scalar(i) / rove::scalar(steps);
			for (Sampler const &sampler : clip->samplers)
			{
				sampler.apply(t);
			}
			sample(i == 0);
		}
	}

	for (size_t j = 0; j < model.joints().size(); ++j)
	{
		model.joints()[j]->local = bind[j];
	}
	model.rebuild_joints();

	for (size_t m = 0; m < skinned.size(); ++m)
	{
		rove::aabb<3> box = walks[m].box;
		if (box.lo.x > box.hi.x)
		{
			throw std::runtime_error("failed to compute bounds: no vertices in mesh '" + skinned[m]->name() + "'");
		}
		// a vertex on its way from one sample to the next is at most half the way from one of them, and the way is the step
		rove::scalar const half_step = walks[m].step / 2;
		rove::vec<3> const pad(half_step, half_step, half_step);
		box.lo -= pad;
		box.hi += pad;
		rove::vec<3> const room = (box.hi - box.lo) * margin;
		skinned[m]->clip_bounds_ = rove::aabb<3>(box.lo - room, box.hi + room);
	}
}

template class BasicAnimatedMesh<VERTEX_PNJWT>;
template class BasicAnimatedMesh<VERTEX_PTBNJWT>;
template class BasicAnimatedMesh<VERTEX_PTBNJWTC>;

}
