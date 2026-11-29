#pragma once

#include <Engine.Graphics/vkinc.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics.RenderGraph;
import std;
#endif

namespace hg::engine::render::graph {
	/**
	 * Contributes `sceneColor` to the `present` slot, so pruning keeps every pass that reaches it. It has no pass: the
	 * target's resting state (sampled) is the transition the legacy end pass recorded.
	 */
	class EndBlock final :
		public EffectBlock {
	private:
		vk::Format _targetFormat;

	public:
		explicit EndBlock(vk::Format targetFormat_);

		[[nodiscard]] StringView name() const noexcept override;

		void declare(ref<BlockBuilder> builder_) const override;
	};
}
