#pragma once

#include <Engine.Graphics/vkinc.hpp>

#include "../Shape/SceneInputs.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics.RenderGraph;
import std;
#endif

namespace hg::engine::render::graph {
	inline inline constexpr u32 directionalShadowEdge = 2048uL;

	/**
	 * Declares `shadowDir` (transient and cleared each frame, 2048 x 2048, one D32 layer per cascade, resting sampled).
	 * Every block touching it calls this, so the declarations merge exactly.
	 */
	[[nodiscard]] ResourceHandle declareShadowMap(ref<BlockBuilder> builder_);

	/** Imports `sceneShadows`, the `GlslDirectionalShadow` the shadow shader reads as `view`. */
	[[nodiscard]] ResourceHandle importSceneShadows(ref<BlockBuilder> builder_);

	/** Renders every scene draw into each cascade layer of `shadowDir`, before the lighting slot. */
	class DirectionalShadowBlock final :
		public EffectBlock {
	public:
		/** `effect_` is `makeDirectionalShadowEffect`. */
		DirectionalShadowBlock(EffectRef effect_, const nmpt<const SceneInputs> inputs_);

	private:
		EffectRef _effect;
		nmpt<const SceneInputs> _inputs;

	public:
		[[nodiscard]] StringView name() const noexcept override;

		void declare(ref<BlockBuilder> builder_) const override;
	};
}
