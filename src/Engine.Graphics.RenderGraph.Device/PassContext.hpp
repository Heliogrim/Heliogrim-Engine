#pragma once

#include "FrameState.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Pipeline;
import Engine.Common;
import Engine.Graphics.Render.Command;
import std;
#endif

namespace hg::engine::render::graph {
	/** What a pass body sees while recording: its resources, its command buffer and the frame number. */
	class PassContext {
	public:
		using this_type = PassContext;
		using ValidFn = std::function<bool(ResourceHandle)>;

	public:
		PassContext(
			ref<const FrameState> state_,
			ref<cmd::RenderCommandBuffer> commands_,
			nmpt<const accel::AccelerationPipeline> pipeline_,
			ref<const accel::FixedState> fixed_,
			const u32 maxViews_,
			u64 frame_,
			ValidFn valid_ = {}
		) noexcept;

	private:
		ref<const FrameState> _state;
		ref<cmd::RenderCommandBuffer> _commands;
		nmpt<const accel::AccelerationPipeline> _pipeline;
		ref<const accel::FixedState> _fixed;
		u32 _maxViews;
		u64 _frame;
		ValidFn _valid;

	public:
		/** A persistent resource whose contents a frame wrote since its allocation; transients are always `true`. */
		[[nodiscard]] bool valid(ResourceHandle handle_) const;

		[[nodiscard]] ref<cmd::RenderCommandBuffer> commands() const noexcept;

		[[nodiscard]] nmpt<const accel::AccelerationPipeline> pipeline() const noexcept;

		/**
		 * Records `vkCmdBeginRendering` after checking `info_` against the pass declaration: a fixed view mask fills or must
		 * equal `info_.viewMask`, a record-time mask (`maxViews`) must be non-zero and within `maxViews`, and the colour
		 * attachments must match the pass's colour formats in count.
		 */
		void beginRendering(cmd::RenderingInfo info_) const;

		[[nodiscard]] u64 frame() const noexcept;
	};
}
