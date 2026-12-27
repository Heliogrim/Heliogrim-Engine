#pragma once

#include <Engine.Graphics/vkinc.hpp>

#include "../Shape/SceneTableUpload.hpp"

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

		/** Also declares the scene table upload over `tables_`, unless it is null. */
		DepthBlock(
			const vk::Format colorFormat_,
			EffectRef scatter_,
			EffectRef blockBounds_,
			const nmpt<SceneTableInputs> tables_
		);

	private:
		vk::Format _colorFormat;
		EffectRef _scatter {};
		EffectRef _blockBounds {};
		nmpt<SceneTableInputs> _tables {};

	public:
		[[nodiscard]] StringView name() const noexcept override;

		void declare(ref<BlockBuilder> builder_) const override;
	};
}
