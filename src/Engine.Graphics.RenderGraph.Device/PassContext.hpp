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
		using RequestFn = std::function<nmpt<const accel::AccelerationPipeline>(ref<const PassPipelineDesc>)>;

	public:
		PassContext(
			ref<const FrameState> state_,
			ref<cmd::RenderCommandBuffer> commands_,
			nmpt<const accel::AccelerationPipeline> pipeline_,
			ref<const accel::FixedState> fixed_,
			const u32 maxViews_,
			const u64 frame_,
			ValidFn valid_ = {},
			EffectRef effect_ = {},
			Specialisation specialisation_ = {},
			RequestFn request_ = {},
			ptr<const Vector<AttachmentOps>> attachments_ = nullptr
		) noexcept;

	private:
		ref<const FrameState> _state;
		ref<cmd::RenderCommandBuffer> _commands;
		nmpt<const accel::AccelerationPipeline> _pipeline;
		ref<const accel::FixedState> _fixed;
		u32 _maxViews;
		u64 _frame;
		ValidFn _valid;
		EffectRef _effect;
		Specialisation _specialisation;
		RequestFn _request;
		ptr<const Vector<AttachmentOps>> _attachments;

		/** The mask of the last `pipelineFor`; `beginRendering` must record with the pipeline it asked for. */
		mutable u32 _lastMask = ~0u;

	public:
		/** A persistent resource whose contents a frame wrote since its allocation; transients are always `true`. */
		[[nodiscard]] bool valid(const ResourceHandle handle_) const;

		[[nodiscard]] ref<cmd::RenderCommandBuffer> commands() const noexcept;

		[[nodiscard]] nmpt<const accel::AccelerationPipeline> pipeline() const noexcept;

		/**
		 * The pipeline of this pass for a record-time view mask (`maxViews`), requested at visible urgency.
		 * Null while it is not ready: the body skips drawing this frame and asks again next frame.
		 */
		[[nodiscard]] nmpt<const accel::AccelerationPipeline> pipelineFor(const u32 viewMask_) const;

		/**
		 * The pipeline of `effect_` under this pass's fixed state, for a body that draws with several effects (per-material).
		 * Null while it is not ready: the body skips those draws this frame and asks again next frame.
		 */
		[[nodiscard]] nmpt<const accel::AccelerationPipeline> pipelineFor(EffectRef effect_) const;

		/**
		 * Records `vkCmdBeginRendering` after checking `info_` against the pass declaration: a fixed view mask fills or must
		 * equal `info_.viewMask`, a record-time mask (`maxViews`) must be non-zero and within `maxViews`, and the colour
		 * attachments must match the pass's colour formats in count.
		 */
		void beginRendering(cmd::RenderingInfo info_) const;

		/**
		 * The attachment of `view_` with the load, store and clear the compiler derived for this pass.
		 * `view_` must overlap an attachment use the pass declared.
		 */
		[[nodiscard]] cmd::RenderingAttachment attachment(const ResourceView view_, const vk::ImageLayout layout_) const;

		/** The resolved extent of the image `handle_` for the frame's target. */
		[[nodiscard]] math::uivec3 extent(const ResourceHandle handle_) const;

		/** The device buffer and size of a resource in the frame's resource map (pass declaration is not checked), for `dispatchIndirect`. */
		[[nodiscard]] DeviceResource buffer(const ResourceHandle handle_) const;

		[[nodiscard]] u64 frame() const noexcept;
	};
}
