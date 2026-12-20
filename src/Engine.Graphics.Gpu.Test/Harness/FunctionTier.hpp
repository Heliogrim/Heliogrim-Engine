#pragma once

#include "Contract.hpp"
#include "Report.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
#endif

namespace hg::test::gpu {
	/**
	 * @details One shading function drawn over a float target, one fragment per texel.
	 *
	 * `fragmentAsl` writes `@output (mode = forward, id = "color") f32vec4 color;` and reads its texel from the builtin
	 * `frag_coord`: `frag_coord.xy` is the texel centre (`x + 0.5`, `y + 0.5`, row 0 on top). Inputs derive from the
	 * texel, for example `roughness = frag_coord.x / width`. Includes resolve below `HG_TEST_SHADER_ROOT`.
	 */
	struct FunctionTestDesc {
		StringView name;
		StringView fragmentAsl;
		math::uivec2 extent { 32uL, 32uL };
		std::function<math::fvec4(u32 x_, u32 y_)> expected;
		InputsAt inputs;
		Contract contract { { absEpsilon(defaultAbsEpsilon) } };
		// Compile against attachment formats and draw inside `beginRendering`, with no render pass.
		bool dynamicRendering = false;
		// Multiview with `dynamicRendering`: bit i renders array layer i, and every layer must match `expected`.
		// The mask must be contiguous from bit 0 and requires `dynamicRendering`.
		u32 viewMask = 0uL;
		// One 1x1 `R32G32B32A32_SFLOAT` texture per entry, cleared to that colour; empty binds no texture. Requires `dynamicRendering`.
		// Fixed ids: textures bind to "gpu-test.textures" (single `texture2d`, or an array filled from every entry,
		// chosen by the pipeline's binding count), the sampler to "gpu-test.sampler" (nearest, clamp-to-edge).
		Vector<math::fvec4> textures {};
	};

	/**
	 * @details Clears to `sentinel`, draws, reads back and reports; the YAML report is always written, the raster stored on pass.
	 */
	[[nodiscard]] Report runFunction(ref<const sptr<engine::graphics::Device>> device_, ref<const FunctionTestDesc> desc_);
}
