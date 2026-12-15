#pragma once

#include <Engine.Graphics/vkinc.hpp>

#include "ForwardMaterialPass.hpp"
#include "../Shape/SceneInputs.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics.RenderGraph;
import std;
#endif

namespace hg::engine::render::graph {
	inline inline constexpr u32 sceneLightCapacity = 8uL;

	/** Imports `sceneLights`, `sceneLightCapacity` `GlslLight` the shaders read as `lights`. */
	[[nodiscard]] ResourceHandle importSceneLights(ref<BlockBuilder> builder_, const nmpt<const SceneInputs> inputs_);

	/** Imports `sceneLightInfo`, the light count (a u32) the shaders read as `light-info`. */
	[[nodiscard]] ResourceHandle importSceneLightInfo(ref<BlockBuilder> builder_);

	// shortcut: forward material path kept until W15; Q15.4 moves opaque work to the visibility buffer
	/**
	 * Draws every scene draw lit by `brdf-*`, `shadow-dir`, the lights and the shadows into `sceneColor` and `sceneDepth`, in the lighting slot.
	 * Its write of `sceneColor` orders it after `sky` and `directionalShadow`.
	 */
	class ForwardMaterialBlock final :
		public EffectBlock {
	public:
		/** `effect_` is the interface the pass is validated against (`makeBrdfMaterialEffect`), the materials of the draws share it. */
		ForwardMaterialBlock(
			EffectRef effect_,
			const nmpt<const SceneInputs> inputs_,
			const vk::Format colorFormat_,
			const nmpt<const MaterialTextures> textures_
		);

	private:
		EffectRef _effect;
		nmpt<const SceneInputs> _inputs;
		vk::Format _colorFormat;
		nmpt<const MaterialTextures> _textures;

	public:
		[[nodiscard]] StringView name() const noexcept override;

		void declare(ref<BlockBuilder> builder_) const override;
	};
}
