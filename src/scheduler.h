// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#pragma once

#include <cstdint>
#include <vector>
#include <memory>
#include "forward.h"

namespace edge
{

class Scheduler: public std::enable_shared_from_this<Scheduler> {
public:
	Scheduler(Scheduler const &) = delete;
	Scheduler &operator=(Scheduler const &) = delete;
	Scheduler(std::shared_ptr<Renderer> const &renderer);
	~Scheduler();

	/// The renderer this scheduler was made for; null once it is gone.
	std::shared_ptr<Renderer> renderer() const { return renderer_.lock(); }

	void add(std::shared_ptr<DrawCall> const &draw_call);

	/// Replace the camera on all queued draw calls and re-commit them
	/// (recomputes view-projection and frustum).  Use this to render the
	/// same geometry from a different viewpoint without resubmitting
	/// draw calls.
	void change_draw_calls_camera(std::shared_ptr<Camera> const &camera);

	/// Sort queued draw calls by priority, cull against each call's frustum,
	/// and execute the visible ones.
	/// @param clear  If true (the default), remove all draw calls from the
	///               queue after execution.  Pass false to keep them for a
	///               subsequent flush (e.g. rendering the same geometry to
	///               a second render target).
	void flush(bool clear = true);
	/// The same into @p list, a list of the renderer's pass (Renderer::draw_list()): a scheduler of the thread that draws the
	/// list, flushed on it.
	void flush(DrawList &list, bool clear = true);
	/// With @p sort, each flush draws a priority's opaque calls first, in the order they were added, then its blended ones (a material
	/// with alpha blending) farthest first by DrawCall::view_depth(), so that what is seen through glass is drawn before the glass.
	/// Off by default: a priority's calls are drawn in the order they were added.
	void set_sort_blended(bool sort) { sort_blended_ = sort; }
	bool sort_blended() const { return sort_blended_; }

	/// With @p drop, a mesh drawn into this scheduler makes no draw call for what its camera does not see now (an instance too): it is only
	/// counted, as the calls a flush culls are.  For a scheduler whose calls are flushed with the camera they were made for;
	/// change_draw_calls_camera() is std::logic_error, it cannot bring back what was dropped.  Off by default.
	void set_drop_unseen(bool drop) { drop_unseen_ = drop; }
	bool drop_unseen() const { return drop_unseen_; }
	/// What a mesh dropped: @p calls calls out of view and @p triangles triangles (each instance's), for the counts of the next flush.
	void count_dropped(size_t calls, uint64_t triangles);

	/// Remove all queued draw calls without executing them.
	void clear();

	size_t visible_calls_count() const { return visible_calls_count_; }
	size_t invisible_calls_count() const { return invisible_calls_count_; }

	/// Draw calls and triangles executed by every flush since this scheduler was made (the counts above are of the last
	/// flush only); an instanced call's triangles are counted for each instance drawn (offered: each given).  Read before and after a frame, the difference is what the frame pushed through all its passes.
	uint64_t executed_calls_count() const { return executed_calls_; }
	uint64_t executed_triangles_count() const { return executed_triangles_; }

	/// The same, for every call a flush was given, culled or not.  Executed / offered is what culling saved.
	uint64_t offered_calls_count() const { return offered_calls_; }
	uint64_t offered_triangles_count() const { return offered_triangles_; }

private:
	using draw_calls_type = std::vector<std::shared_ptr<DrawCall>>;

	std::weak_ptr<Renderer> renderer_;

	size_t visible_calls_count_, invisible_calls_count_;
	uint64_t executed_calls_ = 0, executed_triangles_ = 0, offered_calls_ = 0, offered_triangles_ = 0;

	draw_calls_type draw_calls_;
	/// flush(): sorted, culled, each visible call drawn into @p list, or into the renderer's (DrawCall::execute()) for none.
	void flush_into(DrawList *list, bool clear);
	bool sort_blended_ = false;
	bool drop_unseen_ = false;
	size_t dropped_calls_ = 0;                  // since the queue was last cleared
	uint64_t dropped_triangles_ = 0;
};

}
