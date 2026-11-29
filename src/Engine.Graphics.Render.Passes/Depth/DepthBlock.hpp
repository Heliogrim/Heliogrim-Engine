#pragma once

#include <Engine.Graphics/vkinc.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics.RenderGraph;
import std;
#endif

namespace hg::engine::render::graph {
	/** Clears `sceneDepth` to 1 in the `depth` slot; nothing is drawn yet. */
	class DepthBlock final :
		public EffectBlock {
	public:
		explicit DepthBlock(const vk::Format colorFormat_);

	private:
		vk::Format _colorFormat;

	public:
		[[nodiscard]] StringView name() const noexcept override;

		void declare(ref<BlockBuilder> builder_) const override;
	};
}
