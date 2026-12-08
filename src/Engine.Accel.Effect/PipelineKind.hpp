#pragma once

#include "AccelerationEffect.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::accel {
	/**
	 * @details The ordinals are key bytes, never reorder or reuse them.
	 */
	enum class PipelineKind : u8 {
		eGraphics,
		eCompute,
		eMesh,
		eRaytracing,
		eWorkGraph
	};

	/**
	 * @brief Derives the kind from the stage flags: one compute stage is eCompute, none or non-compute is eGraphics.
	 * @returns None for a compute stage mixed with any other stage.
	 */
	[[nodiscard]] Opt<PipelineKind> pipelineKindOf(ref<const AccelerationEffect> effect_);

	/**
	 * @details No producer until W16.1; never keyed.
	 */
	struct MaterialFunctionSetRef {};
}
