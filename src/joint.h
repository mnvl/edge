// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#pragma once

#include <string>
#include <vector>
#include <stdexcept>
#include <memory>
#include <rove/matrix.h>
#include "forward.h"

namespace edge {

/// A node of a model's skeleton: plain data (whoever builds the model fills it), and the walk that turns the joints' local matrices
/// into world ones.
struct Joint {
	using children_type = std::vector<std::weak_ptr<Joint>>;

	std::size_t index;
	std::string name;
	std::weak_ptr<Joint> parent;
	children_type children;
	/// Where the joint is in its parent (in the model, for a root): what a clip's sampler and apply_pose() write.
	rove::matrix<4,4> local;
	/// Where it is in the model: build_frame_transforms() makes it of `local` and the parent's.
	mutable rove::matrix<4,4> matrix;
	/// The mesh the joint places, if any.
	std::weak_ptr<Mesh> mesh;

	explicit Joint(std::size_t i):
		index(i)
	{
		local.identity();
	}

	/// The world matrix of this joint and those under it, from their local matrices and their parents'.
	void build_frame_transforms()
	{
		matrix = local;
		if (std::shared_ptr<Joint> p = parent.lock()) matrix = p->matrix * matrix;

		for (std::weak_ptr<Joint> const &child_ptr : children)
		{
			if (std::shared_ptr<Joint> child = child_ptr.lock()) child->build_frame_transforms();
		}
	}
};

}
