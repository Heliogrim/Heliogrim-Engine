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
	 * @brief The one kind rule: no stage or only non-compute stages is eGraphics, one compute stage alone is eCompute.
	 * @returns None for a compute stage mixed with any other stage (or a repeated compute stage).
	 */
	[[nodiscard]] Opt<PipelineKind> pipelineKindOf(std::span<const StageFlagBits> flags_);

	/** @brief Delegates to the flag overload with the effect's stage flags. */
	[[nodiscard]] Opt<PipelineKind> pipelineKindOf(ref<const AccelerationEffect> effect_);

	/**
	 * @details No producer until W16.1; never keyed.
	 */
	struct MaterialFunctionSetRef {};
}
