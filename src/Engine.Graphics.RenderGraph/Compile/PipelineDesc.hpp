#pragma once

#include "CompileContext.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Effect;
import Engine.Common;
#endif

namespace hg::engine::render::graph {
	/** Names one pipeline in the source behind the gate; the default value is invalid and resolves to nothing. */
	struct PipelineHandle {
		u32 index = ~0uL;

		[[nodiscard]] bool operator==(const PipelineHandle&) const noexcept = default;
	};

	enum class Urgency : u8 {
		ePrewarm,
		eVisible
	};

	/** What a pass asks the pipeline source for: its effect, specialisation and the state the graph derived. */
	struct PassPipelineDesc {
		EffectRef effect;
		Specialisation specialisation;
		accel::FixedState state;

		/** None for engine passes (Q13.3). */
		Opt<PipelineHandle> fallback = None;

		/** derived, never authored */
		accel::PipelineKind kind = accel::PipelineKind::eGraphics;
		/** The finished material functions, merged into the stages that use them; None without a material. */
		Opt<accel::MaterialFunctionSetRef> material = None;
	};
}
