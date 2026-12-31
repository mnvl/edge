// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <optional>
#include <utility>
#include <vector>
#include <rove/aabb.h>
#include "animated_mesh_cache.h"
#include "static_mesh.h"

namespace edge
{


template<skinned_vertex_layout V = VERTEX_PNJWT>
class BasicAnimatedMesh: public BasicStaticMesh<V> {
public:
    BasicAnimatedMesh(Model *model_ptr);
	~BasicAnimatedMesh() override;

	std::shared_ptr<Mesh> shallow_copy() const override;

	void check() override;
	MeshType type() const override;
	/// What type() says of every mesh of this class.
	static MeshType class_type();

    void draw(Scheduler &scheduler, Joint *joint_ptr, std::shared_ptr<Camera> const &camera, rove::matrix<4,4> const &world_matrix, unsigned lod = 0) override;
	/// One instanced draw for each triangle group: every instance in the pose the model is in (a crowd in step, as a cached pose
	/// shared by the instances of one prototype is).
	void draw_instances(Scheduler &scheduler, Joint *joint_ptr, std::shared_ptr<Camera> const &camera, std::vector<rove::matrix<4,4>> const &world_matrices,
		unsigned lod = 0) override;

	/// Every vertex skinned on the CPU as vertex_skin.glsl skins it, under
	/// world_matrix; the owner joint does not move a skinned mesh.
	rove::aabb<3> exact_bounds(std::vector<std::shared_ptr<Joint>> const &joints, Joint const &owner,
		rove::matrix<4,4> const &world_matrix) const override;

	/// The box that holds the mesh in the pose its model was set to with Model::set_cached_pose() (posed_bounds());
	/// in the pose its model was posed in by hand (joints set and rebuilt, a clip's time set: Model::posed_by_hand()), the box given for
	/// such poses (set_hand_pose_bounds()), if one was, or else AnimatedMeshCache::bounds_in its palette (skin_matrices()), worked out once
	/// per pose; and otherwise in the bind pose and in every pose of its model's clips (see
	/// pose_bounds()); through @p world_matrix.  For culling.
	rove::obb<3> conservative_bounds(std::vector<std::shared_ptr<Joint>> const &joints, Joint const &owner,
		rove::matrix<4,4> const &world_matrix) const override;

	/// The model-space box that holds the mesh in the bind pose and in every pose of its model's clips (any time from 0 to the last key):
	/// the union of its vertices over them, grown by half the farthest any vertex moves between two successive samples of a clip (so that
	/// the motion between samples is inside) and by the pose margin.  Worked out by Model::compute_pose_bounds(), read from the file
	/// or set with set_pose_bounds(), and what save_geometry() saves.  Throws std::logic_error before it was.
	rove::aabb<3> const &pose_bounds() const;

	/// The box that holds the mesh in the pose Model::set_cached_pose() set (model space), from the cache of the mesh's poses: worked out
	/// by the first instance to ask, for all of them.  Throws std::logic_error for a mesh with no model or a model with no cached pose.
	rove::aabb<3> const &posed_bounds() const;

	/// The poses of this mesh and of every copy of it (shallow_copy(), so every instance of a ModelCache's model): shared by them, made
	/// when first asked or first copied.  A mesh that is not a copy of another has its own.  Throws std::runtime_error for vertices
	/// weighted to a joint the skin does not have.  New vertices drop it.
	std::shared_ptr<AnimatedMeshCache> const &pose_cache() const;

	/// The box that holds the mesh in the poses made by hand (Model::posed_by_hand()), from a caller that knows it: it culls the mesh in
	/// every such pose until it is set again, and nothing is worked out of the vertices for it.  pose_bounds(), the clips' box, stays as it
	/// is.  New vertices forget it.
	void set_hand_pose_bounds(rove::aabb<3> const &bounds);
	/// The box that holds the mesh in every pose, its clips' and those made by hand: pose_bounds() and set_hand_pose_bounds() both, for a
	/// model posed by something other than its clips.  Model::compute_pose_bounds() after it sets pose_bounds() alone.
	/// New vertices forget it.
	void set_pose_bounds(rove::aabb<3> const &bounds);

	void save_geometry(MeshData &serialized) const override;
	void load_geometry(MeshData const &serialized, bool pose_box_given) override;

	/// The base vertices in the pose the joints have now, in model space: the
	/// position, normal, tangent and binormal as vertex_skin.glsl blends them
	/// (the normal-like ones renormalised); texcoords, joints and weights as
	/// they are.  A vertex with no joint weight lands on the origin, as there.
	std::vector<V> skinned_vertices(std::vector<std::shared_ptr<Joint>> const &joints) const;
	/// One vertex of this mesh so, by the palette of a pose (skin_matrices(), or a copy of it kept from a pose the model has left): for a
	/// caller that skins later, or only some of the vertices.  Throws std::runtime_error for a joint the palette does not have.
	V skinned_vertex(V const &vertex, std::span<rove::matrix<4,4> const> skin_matrices) const;

	/// The triangles of level @p lod over the skinned vertices: the pose draw() shows.
	void for_each_triangle(std::vector<std::shared_ptr<Joint>> const &joints, Joint const &owner,
		rove::matrix<4,4> const &world_matrix, unsigned lod, Mesh::triangle_visitor const &visit) const override;

	/// The matrices draw() hands vertex_skin.glsl, one per skin joint.  For a model set to a cached pose (Model::set_cached_pose()) the
	/// palette in the mesh's pose cache, worked out by the first instance to stand in that pose.  Otherwise for the pose the model's joints
	/// were last built into (Model::rebuild_joints): worked out once per pose (Model::pose_serial), however many passes draw the mesh; a
	/// joint's matrix written without a rebuild is not seen.  Throws std::logic_error for a mesh with no model.
	std::vector<rove::matrix<4,4>> const &skin_matrices() const;

	/// Model::compute_pose_bounds() of @p model, whose meshes are these: the pose box of each (pose_bounds()), over the bind pose and
	/// every clip sampled POSE_SAMPLES_PER_SECOND times a second.
	static void compute_pose_bounds(Model &model, float margin);

private:
	static constexpr int POSE_SAMPLES_PER_SECOND = 60;

	mutable std::vector<rove::matrix<4,4>> palette_;
	mutable std::uint64_t palette_pose_ = 0;      // the pose palette_ is of; 0, no pose has that number: none yet
	mutable rove::aabb<3> worked_out_bounds_;     // the box of the pose the model was posed in by hand (model space), where none was given ...
	mutable std::uint64_t worked_out_pose_ = 0;   // ... that pose's number; 0: none yet

	std::optional<rove::aabb<3>> clip_bounds_;    // pose_bounds(): of the bind pose and the clips' poses
	std::optional<rove::aabb<3>> hand_bounds_;    // the caller's, of the poses made by hand (set_hand_pose_bounds())

	void vertices_changed() override;

	mutable std::shared_ptr<AnimatedMeshCache> pose_cache_;

	/// The mesh's entry in pose_cache() for the model's cached pose, worked out (from the joints, which it builds) if nobody has.
	CachedPose const &cached_pose() const;

	rove::obb<3> placed_pose_bounds(rove::matrix<4,4> const &world_matrix) const;

	/// The matrices draw() hands vertex_skin.glsl, one per skin joint:
	/// joints[j]->matrix * inverted_bind_matrices[j] for every j in joint_index_transform.
	std::vector<rove::matrix<4,4>> skin_matrices(std::vector<std::shared_ptr<Joint>> const &joints) const;

	struct SkinnedVertex
	{
		rove::vec<3> position;
	};

	/// The base vertices where vertex_skin.glsl puts them (model space); a
	/// vertex without any joint weight lands on the origin, as there.
	std::vector<SkinnedVertex> skin(std::vector<std::shared_ptr<Joint>> const &joints) const;
};

using AnimatedMeshPNJWT = BasicAnimatedMesh<VERTEX_PNJWT>;
using AnimatedMeshPTBNJWT = BasicAnimatedMesh<VERTEX_PTBNJWT>;
using AnimatedMeshPTBNJWTC = BasicAnimatedMesh<VERTEX_PTBNJWTC>;

}
