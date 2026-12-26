#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Diagnostics;
import Engine.Graphics.Types;
import std;
#endif

namespace hg::engine::graphics::material {
	struct ParameterLayout {
		/** Bytes from the start of the block, one per instance input, in declaration order. */
		Vector<u32> offsets;
		/** Multiple of 16. */
		u32 size {};
	};

	[[nodiscard]] Result<ParameterLayout, diag::Diagnostics> layoutOf(const std::span<const MaterialInput> inputs_);

	/**
	 * ASL text behind `#include <material/inputs.asl>`. Instance input: `fn input_<label>() -> <type>` over `materialWord`, a
	 * texture gives its `TextureRef` as `u32`. Static bool: a toggle named like the label with the values `Off` and `On`.
	 * Static number: a `const` `input_<label>` with the value from `statics_`, else the fallback.
	 *
	 * Requires inputs that `layoutOf` accepted, `layout_` from the same list, and values in `statics_` that have the type of
	 * their input and are finite. Nothing of this is checked again.
	 */
	[[nodiscard]] String inputSource(
		const std::span<const MaterialInput> inputs_,
		ref<const ParameterLayout> layout_,
		const std::span<const MaterialNamedValue> statics_
	);
}
