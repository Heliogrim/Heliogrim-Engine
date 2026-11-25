#pragma once

#include "CompileContext.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
import std;
#endif

namespace hg::engine::render::graph {
	struct ImageBarrier {
		ResourceView view;
		vk::PipelineStageFlags2 srcStage;
		vk::PipelineStageFlags2 dstStage;
		vk::AccessFlags2 srcAccess;
		vk::AccessFlags2 dstAccess;
		vk::ImageLayout oldLayout;
		vk::ImageLayout newLayout;
	};

	/** Buffers and acceleration structures; the view carries the handle, its ranges are unused. */
	struct BufferBarrier {
		ResourceView view;
		vk::PipelineStageFlags2 srcStage;
		vk::PipelineStageFlags2 dstStage;
		vk::AccessFlags2 srcAccess;
		vk::AccessFlags2 dstAccess;
	};

	struct BarrierSet {
		Vector<ImageBarrier> images;
		Vector<BufferBarrier> buffers;
	};

	struct FrameBarriers {
		/** Indexed by position in the ordered pass list. */
		Vector<BarrierSet> beforePass;
		/** Returns persistent, history and imported resources to their resting state. */
		BarrierSet frameEnd;
	};

	/** The layout an image access needs; the strongest access wins when several are combined. */
	[[nodiscard]] vk::ImageLayout layoutOf(AccessFlags access_) noexcept;

	/** Shader accesses in a graphics pass map to the fragment stage, a documented simplification. */
	[[nodiscard]] vk::PipelineStageFlags2 stageOf(PassKind kind_, AccessFlags access_) noexcept;

	/** Storage writes and atomics are read-write. */
	[[nodiscard]] vk::AccessFlags2 accessOf(AccessFlags access_) noexcept;

	/**
	 * Transients start each frame UNDEFINED; persistent, history and imported resources start in their resting state.
	 * Passes absent from `ordered_` (skipped this frame) leave the resting state as the next reader's source.
	 */
	[[nodiscard]] FrameBarriers deriveBarriers(ref<const Vector<PassHandle>> ordered_, ref<const ExpandedGraph> graph_);
}
