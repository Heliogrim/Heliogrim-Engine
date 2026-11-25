#pragma once

#include "CompileContext.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
import std;
#endif

namespace hg::engine::render::graph {
	/** Whether the access writes its resource. */
	[[nodiscard]] bool isWriteAccess(AccessFlags access_) noexcept;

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

	/** What the next barrier on one subresource (or a whole buffer) waits for and transitions from. */
	struct SubresourceState {
		vk::ImageLayout layout;
		vk::PipelineStageFlags2 writeStage;
		vk::AccessFlags2 writeAccess;
		vk::PipelineStageFlags2 readStage;
		vk::AccessFlags2 readAccess;

		[[nodiscard]] bool operator==(const SubresourceState&) const noexcept = default;
	};

	struct ResourceState {
		bool image;
		u32 mips;
		u32 layers;
		/** The aspects the format has. */
		vk::ImageAspectFlags aspect;
		/** Mip-major per subresource for images, a single entry otherwise. */
		Vector<SubresourceState> states;
	};

	/** Indexed by resource handle; None for descriptor sets. */
	using ResourceStates = Vector<Opt<ResourceState>>;

	struct RangeBarriers {
		/** One set per pass of the range. */
		Vector<BarrierSet> beforePass;
		ResourceStates end;
	};

	/** The layout an image access needs; the strongest access wins when several are combined. */
	[[nodiscard]] vk::ImageLayout layoutOf(AccessFlags access_) noexcept;

	/** Shader accesses in a graphics pass map to the fragment stage, a documented simplification. */
	[[nodiscard]] vk::PipelineStageFlags2 stageOf(PassKind kind_, AccessFlags access_) noexcept;

	/** Storage writes and atomics are read-write; acceleration-build inputs map to shader read, the buffer case. */
	[[nodiscard]] vk::AccessFlags2 accessOf(AccessFlags access_) noexcept;

	/**
	 * Transients start each frame UNDEFINED; persistent, history and imported resources start in their resting state.
	 * Passes absent from `ordered_` (skipped this frame) leave the resting state as the next reader's source.
	 */
	/** The frame-start state: transients UNDEFINED, everything else resting. */
	[[nodiscard]] ResourceStates initialStates(ref<const ExpandedGraph> graph_);

	/** Barriers for `passes_` run in order from `start_`, and the state they leave. */
	[[nodiscard]] RangeBarriers deriveRange(ResourceStates start_, std::span<const PassHandle> passes_, ref<const ExpandedGraph> graph_);

	/** Brings every subresource of `view_` into one read state; returns no barrier for those already in it. */
	[[nodiscard]] BarrierSet settle(
		ref<ResourceStates> states_,
		ref<const ResourceView> view_,
		vk::ImageLayout layout_,
		vk::PipelineStageFlags2 stage_,
		vk::AccessFlags2 access_
	);

	[[nodiscard]] FrameBarriers deriveBarriers(ref<const Vector<PassHandle>> ordered_, ref<const ExpandedGraph> graph_);
}
