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
	 * The import is declared with the caller's `SkyShape`, the same as `BrdfIblBlock` does, so both merge. A shape read
	 * through a pointer is read at declare time, so the owner changes it before a recompile.
	 */
	class SkyBlock final :
		public EffectBlock {
	public:
		/** `effect_` is `makeSkyEffect`, `sky_` must have a defined format, edge and mips; `inputs_` is read at record time. */
		SkyBlock(EffectRef effect_, const SkyShape sky_, const nmpt<const SceneInputs> inputs_, const vk::Format colorFormat_);

		/** As above with the shape owned by `sky_`; it is validated when declared. */
		SkyBlock(EffectRef effect_, const nmpt<const SkyShape> sky_, const nmpt<const SceneInputs> inputs_, const vk::Format colorFormat_);

	private:
		EffectRef _effect;
		SkyShape _sky;
		nmpt<const SkyShape> _skySource = nullptr;
		nmpt<const SceneInputs> _inputs;
		vk::Format _colorFormat;

	public:
		[[nodiscard]] StringView name() const noexcept override;

		void declare(ref<BlockBuilder> builder_) const override;
	};
}
