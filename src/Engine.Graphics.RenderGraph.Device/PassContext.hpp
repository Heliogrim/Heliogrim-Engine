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
			u64 frame_,
			ValidFn valid_ = {},
			ptr<const std::function<Opt<DeviceResource>(ResourceHandle)>> external_ = nullptr
		) noexcept;

	private:
		ref<const FrameState> _state;
		ref<cmd::RenderCommandBuffer> _commands;
		nmpt<const accel::AccelerationPipeline> _pipeline;
		u64 _frame;
		ValidFn _valid;
		/* not owned: the executor keeps the resolver alive for the whole execute call */
		ptr<const std::function<Opt<DeviceResource>(ResourceHandle)>> _external;

	public:
		/** Whole-resource image of the view; sub-ranges are expressed through the view descriptors of the pass. */
		[[nodiscard]] vk::Image image(ref<const ResourceView> view_) const;

		/** A view of the image resolved like `image`; created on first use and alive until the frame retires. Null for an import without views. */
		[[nodiscard]] vk::ImageView view(ref<const ResourceView> view_) const;

		[[nodiscard]] vk::Buffer buffer(ResourceHandle handle_) const;

		/** A persistent resource whose contents a frame wrote since its allocation; transients are always `true`. */
		[[nodiscard]] bool valid(ResourceHandle handle_) const;

		[[nodiscard]] ref<cmd::RenderCommandBuffer> commands() const noexcept;

		[[nodiscard]] nmpt<const accel::AccelerationPipeline> pipeline() const noexcept;

		[[nodiscard]] u64 frame() const noexcept;
	};
}
