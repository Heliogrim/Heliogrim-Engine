#pragma once

#include "CompileContext.hpp"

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

	/** Pipeline readiness of the effects a compiled graph uses; `prepare` is the background step, `ready` never compiles. */
	class PipelineGate {
	public:
		virtual ~PipelineGate() = default;

		[[nodiscard]] virtual bool ready(EffectRef effect_, ref<const Specialisation> specialisation_) = 0;

		/** Called from a scheduler worker after a compile; makes the pipeline ready, now or later. */
		virtual void prepare(EffectRef effect_, ref<const Specialisation> specialisation_) = 0;
	};
}
