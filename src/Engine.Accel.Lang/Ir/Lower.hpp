#pragma once

#include "Diagnostic.hpp"
#include "Layout.hpp"
#include "Module.hpp"
#include "Tier.hpp"
#include "../Intermediate.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::accel::lang::ir {
	/**
	 * Maps an IR type to its legacy `Type`; every numeric vector (int/uint/float of each width) and float matrix has
	 * one, bool vectors and aggregates map to an unknown object.
	 */
	[[nodiscard]] Type legacyType(ref<const Vector<TypeDesc>> types_, const TypeRef ref_);

	/**
	 * Builds a fresh intermediate from a resolved (and sliced) module and its layout; nothing is shared with an
	 * earlier lowering except the immutable `ir` copy of the module.
	 * - `spirv`: the module `spirv::emit` builds at `tier_`; `interface`: `describeInterface` of `resolved_`.
	 * - `vertexOffsets_` only validates: every forward vertex input needs an offset by id.
	 * Errors: every emitter error, a vertex input without offset. Emitter warnings land in `warnings`.
	 */
	[[nodiscard]] std::expected<Intermediate, Diagnostics> lowerToIntermediate(
		ref<const Module> resolved_,
		ref<const Layout> layout_,
		Tier tier_,
		ref<const DenseMap<String, u32>> vertexOffsets_ = {}
	);
}
