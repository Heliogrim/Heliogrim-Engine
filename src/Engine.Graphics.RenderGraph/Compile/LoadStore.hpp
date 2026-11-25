#pragma once

#include "CompileContext.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
import std;
#endif

namespace hg::engine::render::graph {
	struct LoadStore {
		vk::AttachmentLoadOp load {};
		vk::AttachmentStoreOp store {};
		Opt<vk::ClearValue> clear;
	};

	/**
	 * Load and store ops of the attachment use of `view_` by the pass at `position_` in `ordered_`.
	 * Persistent, history and imported resources always load and store.
	 */
	[[nodiscard]] LoadStore deriveLoadStore(
		ref<const Vector<PassHandle>> ordered_,
		ref<const ExpandedGraph> graph_,
		const u32 position_,
		ref<const ResourceView> view_
	);
}
