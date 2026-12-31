// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#pragma once

#include <memory>
#include <span>
#include <vector>
#include <rove/aabb.h>
#include "vertex.h"
#include "vertex_buffer.h"
#include "index.h"
#include "index_buffer.h"
#include "draw_call.h"
#include "mesh.h"

namespace edge
{

template<vertex_layout V> class BasicStaticModel;

template<vertex_layout V = VERTEX_PNT>
class BasicStaticMesh: public Mesh {
public:
	using vertex_type = V;
	using index_type = INDEX_U32;

	BasicStaticMesh(Model *model_ptr);
	~BasicStaticMesh() override;

	rove::aabb<3> exact_bounds(std::vector<std::shared_ptr<Joint>> const &joints, Joint const &owner,
		rove::matrix<4,4> const &world_matrix) const override;
	rove::obb<3> conservative_bounds(std::vector<std::shared_ptr<Joint>> const &joints, Joint const &owner,
		rove::matrix<4,4> const &world_matrix) const override;
	void for_each_triangle(std::vector<std::shared_ptr<Joint>> const &joints, Joint const &owner,
		rove::matrix<4,4> const &world_matrix, unsigned lod, Mesh::triangle_visitor const &visit) const override;
	std::shared_ptr<Mesh> shallow_copy() const override;

	BasicStaticModel<V> *model();

	void check() override;

	void draw(Scheduler &scheduler, Joint *joint_ptr, std::shared_ptr<Camera> const &camera, rove::matrix<4,4> const &world_matrix, unsigned lod = 0) override;
	void draw_instances(Scheduler &scheduler, Joint *joint_ptr, std::shared_ptr<Camera> const &camera, std::vector<rove::matrix<4,4>> const &world_matrices,
		unsigned lod = 0) override;

	void set_vertices(std::span<GenericVertex const> vertices, GenericVertex::format_type format) override;
	/// The mesh's vertices, every component of them, in its own layout: set_vertices() without the way through GenericVertex, for vertices
	/// worked out on the CPU every frame.  Not a part of vertices(), which this ends.  Throws std::invalid_argument for none.
	void set_own_vertices(std::span<vertex_type const> vertices);
	void set_indices(std::span<unsigned const> indices) override;
	void set_always_visible(bool flag) override;
	std::size_t morph_targets_count() const override;
	MeshType type() const override;
	/// What type() says of every mesh of this class.
	static MeshType class_type();
	void save_geometry(MeshData &serialized) const override;
	void load_geometry(MeshData const &serialized, bool pose_box_given) override;

	/// The vertices on the CPU: the vertex buffer's own copy.  None before set_vertices(); good until the mesh's geometry is next set or
	/// the mesh goes.
	std::span<vertex_type const> vertices() const;

	/// The triangle-list indices on the CPU: the index buffer's own copy, for as long as vertices() is good.
	std::span<index_type const> indices() const;

	/// The morph targets' offsets from the vertices, a vector of them a target (glTF's `targets`): data for the application, shared by
	/// the mesh's copies.  Edge does not play them.
	///
	/// It did, to November 2026, on the CPU: set_morph_weights() added every target to every vertex and sent the whole vertex buffer
	/// again.  It was taken out because
	///   - a mesh had two sets of vertices, its base and the morphed ones in its buffer, and each reader had to know which it wanted:
	///     the buffer was drawn morphed, while the bounds, the triangles walked, the skinning and the file read the base, so that
	///     what was hit was not what was drawn;
	///   - the weights were the buffer's, so every instance had a buffer of its own, and the vertices on the CPU again in it (and an
	///     instance whose buffer was not its own moved all of them);
	///   - the states between went wrong: a buffer left morphed when its targets were taken away, a component set on a morphed mesh
	///     that took the others morphed for its base;
	///   - it was written twice, here and in the MeshBuilder there was then, and nothing used it: of our projects none set a weight, and the one whose
	///     models have targets reads them as data.
	///
	/// To play them again, do it in the vertex shader, as skinning is done, and leave the vertices alone:
	///   - the deltas (position, normal, tangent) once a mesh, in a storage buffer, or a texture read with texelFetch where there is
	///     none (OpenGL ES 3.0), indexed by gl_VertexIndex and the target, and shared by every instance;
	///   - the weights a draw call's, in the frame's own memory beside the joint matrices: the few largest, chosen on the CPU, with
	///     their targets' numbers (glTF asks for at least eight morphed attributes);
	///   - position += sum of weight * delta before the skinning, the normal and tangent too and made unit length again after;
	///   - the weights the instance's, set by a clip as a joint's transform is and part of what a cached pose is keyed by (PoseKey);
	///   - the bounds grown by each target's reach times its weight, and whoever collides with or saves the morphed shape given it
	///     when asked, as skinned_vertices() gives the skinned one, never kept beside the base;
	///   - levels of detail need nothing: they draw the same vertices.
	/// A test compares pixels with vertices morphed by hand, on every backend, for two instances with weights of their own.
	std::vector<std::vector<vertex_type>> const &morph_target_deltas() const { return *morph_target_deltas_; }

	/// The GPU buffers draw() binds; shallow copies share them.
	std::shared_ptr<VertexBuffer> const &vertex_buffer() const { return vertex_buffer_; }
	std::shared_ptr<IndexBuffer> const &index_buffer() const { return index_buffer_; }

protected:
	/// draw() and draw_instances(): the triangle groups' draw calls at @p world_matrix, drawn once for each of @p instances if any
	void submit(Scheduler &scheduler, Joint *joint_ptr, std::shared_ptr<Camera> const &camera, rove::matrix<4,4> const &world_matrix, unsigned lod,
		std::vector<rove::matrix<4,4>> const *instances);
	/// A draw call for each triangle group of level @p lod, given to @p scheduler: every draw of a mesh, static or skinned, is made
	/// here.  @p instances: none for one not instanced; @p joint_matrices: none for one not skinned; @p always_visible: the scheduler does
	/// not ask whether the camera sees it (the mesh is always drawn, or was asked about already).
	void add_draw_calls(Scheduler &scheduler, std::shared_ptr<Camera> const &camera, rove::matrix<4,4> const &world_matrix, rove::obb<3> const &bounds,
		unsigned lod, SharedMatrices const &instances, SharedMatrices const &joint_matrices, bool always_visible);
	/// The mesh has other vertices than it had (set_vertices(), set_own_vertices(), load_geometry()): whatever was worked out of the old
	/// ones, or given for them, is forgotten.
	virtual void vertices_changed() {}

	// AABB over positions of all vertices before applyed transform
	rove::aabb<3> bounds_;

	/// What load_geometry() loads but the pose box.  Throws std::runtime_error for morph weights of another count than the targets.
	void load_vertices(MeshData const &serialized);

	/// The base vertices' positions under `transform`, exactly.
	rove::aabb<3> transformed_bounds(rove::matrix<4,4> const &transform) const;

	GenericVertex::format_type initialized_vertex_components_;
	std::shared_ptr<VertexBuffer> vertex_buffer_;
	// held by this mesh and the copies that share vertex_buffer_ (shallow_copy()), and by nothing else: a count of 1 is a buffer that is
	// this mesh's alone to write (the buffer itself is also held by the draw calls made of it)
	std::shared_ptr<void const> vertex_buffer_sharers_;
	std::size_t vertex_count() const { return vertex_buffer_->size() / sizeof(vertex_type); }
	std::shared_ptr<IndexBuffer> index_buffer_;
	bool always_visible_;
	// never null; the mesh's copies (shallow_copy()) share it
	std::shared_ptr<std::vector<std::vector<vertex_type>> const> morph_target_deltas_ =
		std::make_shared<std::vector<std::vector<vertex_type>> const>();

	/// A vertex array of @p count vertices that no copy of the mesh shares, holding those the mesh had (the rest zero).
	void own_vertex_buffer(std::size_t count);

	/// Model::ensure_joints() of the mesh's model, if it has one.
	void build_model_joints() const;
};

using StaticMeshPNT = BasicStaticMesh<VERTEX_PNT>;
using StaticMeshPTBNT = BasicStaticMesh<VERTEX_PTBNT>;
using StaticMeshPTBNTC = BasicStaticMesh<VERTEX_PTBNTC>;
using StaticMeshPNJWT = BasicStaticMesh<VERTEX_PNJWT>;
using StaticMeshPTBNJWT = BasicStaticMesh<VERTEX_PTBNJWT>;
using StaticMeshPTBNJWTC = BasicStaticMesh<VERTEX_PTBNJWTC>;

}
