#pragma once

#include <Engine.Graphics/vkinc.hpp>

#include "../Ibl/BrdfIblBlock.hpp"
#include "../Shape/SceneInputs.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics.RenderGraph;
import std;
#endif

namespace hg::engine::render::graph {
	/**
	 * Draws the imported `skyEnvironment` cube behind the scene into `sceneColor`, before the lighting slot.
	 * The import is declared with the caller's `SkyShape`, the same as `BrdfIblBlock` does, so both merge.
	 */
	class SkyBlock final :
		public EffectBlock {
	private:
		EffectRef _effect;
		SkyShape _sky;
		nmpt<const SceneInputs> _inputs;
		vk::Format _colorFormat;

	public:
		/** `effect_` is `makeSkyEffect`, `sky_` must have a defined format, edge and mips; `inputs_` is read at record time. */
		SkyBlock(EffectRef effect_, SkyShape sky_, nmpt<const SceneInputs> inputs_, vk::Format colorFormat_);

		[[nodiscard]] StringView name() const noexcept override;

		void declare(ref<BlockBuilder> builder_) const override;
	};
}
