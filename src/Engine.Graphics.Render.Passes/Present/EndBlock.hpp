#pragma once

#include <Engine.Graphics/vkinc.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics.RenderGraph;
import std;
#endif

namespace hg::engine::render::graph {
	/** The imported `target` the present pass blits into: its format and the layout it rests in between frames. */
	struct PresentTarget {
		vk::Format format = vk::Format::eUndefined;
		vk::ImageLayout layout = vk::ImageLayout::eShaderReadOnlyOptimal;
	};

	/**
	 * Contributes `sceneColor` to the `present` slot, so pruning keeps every pass that reaches it. With a target it adds the
	 * transfer pass `present`, which blits `sceneColor` into the imported `target`.
	 */
	class EndBlock final :
		public EffectBlock {
	public:
		explicit EndBlock(const vk::Format sceneColorFormat_, const Opt<PresentTarget> target_ = None);

	private:
		vk::Format _sceneColorFormat;
		Opt<PresentTarget> _target;

	public:
		[[nodiscard]] StringView name() const noexcept override;

		void declare(ref<BlockBuilder> builder_) const override;
	};
}
