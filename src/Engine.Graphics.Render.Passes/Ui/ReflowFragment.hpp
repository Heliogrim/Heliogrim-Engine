#pragma once

#include <Engine.Graphics/vkinc.hpp>

#include "UiInputs.hpp"
#include "../Ibl/BrdfLutPass.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Effect;
import Engine.Common;
import Engine.Graphics.RenderGraph;
import std;
#endif

namespace hg::engine::render::graph {
	/** The legacy `ui/ui.*.asl` stages as one effect, vertex layout `graphics::uivertex`. */
	[[nodiscard]] EffectRef makeUiEffect(const ShaderReaderRef reader_);

	/**
	 * Draws `UiInputs` into the imported `target` in the `ui` slot: `uiOpaque` clears and draws the opaque runs, `uiAlpha`
	 * blends the alpha runs over them. The target contributes to `present`.
	 */
	class ReflowFragment final :
		public EffectBlock {
	public:
		ReflowFragment(EffectRef effect_, const nmpt<const UiInputs> inputs_, const vk::Format format_ = vk::Format::eB8G8R8A8Unorm);

	private:
		EffectRef _effect;
		nmpt<const UiInputs> _inputs;
		vk::Format _format;

	public:
		[[nodiscard]] StringView name() const noexcept override;

		void declare(ref<BlockBuilder> builder_) const override;
	};
}
