#pragma once

#include <Engine.Graphics/vkinc.hpp>

#include "ForwardMaterialPass.hpp"
#include "../Light/LightGridConfig.hpp"
#include "../Shape/SceneInputs.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics.RenderGraph;
import std;
#endif

namespace hg::engine::render::graph {
	// shortcut: forward material path kept until W15; Q15.4 moves opaque work to the visibility buffer
	/**
	 * Draws every scene draw lit by `brdf-*`, `shadow-dir`, the light grid and the shadows into `sceneColor` and `sceneDepth`, in the lighting slot.
	 * Its write of `sceneColor` orders it after `sky` and `directionalShadow`.
	 */
	class ForwardMaterialBlock final :
		public EffectBlock {
	public:
		/**
		 * `effect_` is the interface the pass is validated against (`makeBrdfMaterialEffect`), the materials of the draws share it.
		 * `lightGrid_` equals the config of the `LightGridBlock`, which has to be registered as well.
		 */
		ForwardMaterialBlock(
			EffectRef effect_,
			const nmpt<const SceneInputs> inputs_,
			const vk::Format colorFormat_,
			const nmpt<const MaterialTextures> textures_,
			const LightGridConfig lightGrid_
		);

	private:
		EffectRef _effect;
		nmpt<const SceneInputs> _inputs;
		vk::Format _colorFormat;
		nmpt<const MaterialTextures> _textures;
		LightGridConfig _lightGrid;

	public:
		[[nodiscard]] StringView name() const noexcept override;

		void declare(ref<BlockBuilder> builder_) const override;
	};
}
