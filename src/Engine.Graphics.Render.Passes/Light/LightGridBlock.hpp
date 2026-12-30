#pragma once

#include <Engine.Graphics/vkinc.hpp>

#include "LightGrid.hpp"
#include "../Shape/SceneInputs.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics.RenderGraph;
import std;
#endif

namespace hg::engine::render::graph {
	class LightGridBlock final :
		public EffectBlock {
	public:
		LightGridBlock(
			LightGridEffects effects_,
			const nmpt<const SceneInputs> inputs_,
			const vk::Format colorFormat_,
			const LightGridConfig config_
		);

	private:
		LightGridEffects _effects;
		nmpt<const SceneInputs> _inputs;
		vk::Format _colorFormat;
		LightGridConfig _config;

	public:
		[[nodiscard]] StringView name() const noexcept override;

		void declare(ref<BlockBuilder> builder_) const override;
	};
}
