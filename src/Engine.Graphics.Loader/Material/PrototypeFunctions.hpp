#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Assets.Type;
import Engine.Common;
#endif

namespace hg::engine::graphics::loader {
	enum class MaterialFunction : u8 {
		eSurface,
		eCoverage
	};

	/** `includes_` resolves the prototype's module and its includes, except `material/inputs.asl`, which is generated here. Writing `normal` or `tangent` of a local copy refuses `coverage` like a read. Slice warnings are in `module().warnings` of the result. */
	[[nodiscard]] Result<smr<const accel::MaterialFunctionSet>, accel::lang::ir::Diagnostics> functionsOf(
		ref<const assets::GraphicsMaterialPrototype> prototype_,
		StringView staticSet_,
		MaterialFunction function_,
		accel::lang::ir::ModuleResolver includes_
	);
}
