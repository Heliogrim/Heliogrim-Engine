#pragma once

#include "CompileContext.hpp"
#include "PipelineDesc.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Lang;
import Engine.Common;
import Engine.Diagnostics;
import std;
#endif

namespace hg::engine::render::graph {
	/** Injected shader interface lookup, so the graph never depends on the shader compiler. */
	class InterfaceSource {
	public:
		virtual ~InterfaceSource();

	public:
		[[nodiscard]] virtual Result<Vector<accel::lang::ir::InterfaceDesc>, diag::Diagnostic> interfacesOf(
			EffectRef effect_,
			ref<const Specialisation> specialisation_
		) = 0;

		[[nodiscard]] virtual Vector<String> materialBindingIds(EffectRef effect_) = 0;
	};

	/** Pipeline requests of the effects a compiled graph uses; `prepare` is the background step and never runs on the frame. */
	class PipelineGate {
	public:
		virtual ~PipelineGate() = default;

		/** Called from a scheduler worker after a compile; the handle resolves to null until the pipeline is ready. */
		[[nodiscard]] virtual PipelineHandle prepare(ref<const PassPipelineDesc> desc_, Urgency urgency_) = 0;

		[[nodiscard]] virtual u64 driverCreates() const noexcept = 0;

		/** Driver pipeline creates running right now; a frame that overlaps one may hitch (design 9). */
		[[nodiscard]] virtual u32 inflight() const noexcept = 0;
	};
}
