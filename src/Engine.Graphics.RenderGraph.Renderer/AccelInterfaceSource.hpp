#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Effect;
import Engine.Accel.Pipeline;
import Engine.Accel.Lang;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import std;
#endif

namespace hg::engine::render::graph {
	/** Interface lookup from the lowered stages of an effect, plus the pipeline readiness the renderer gates its passes on. */
	class AccelInterfaceSource :
		public InterfaceSource,
		public PipelineGate,
		public PipelineSource {
	public:
		using this_type = AccelInterfaceSource;

	private:
		struct Entry {
			ptr<const accel::AccelerationEffect> effect = nullptr;
			FeatureSet features {};
			// shortcut: stays null until `prepare` can compile one; see `prepare`
			smr<const accel::AccelerationPipeline> pipeline {};
		};

	private:
		concurrent::SpinMutex _lock;
		// shortcut: readiness only, no pipeline object, and a linear scan; W13.1 replaces it with the pipeline cache.
		Vector<Entry> _ready;

	public:
		[[nodiscard]] Result<Vector<accel::lang::ir::InterfaceDesc>, diag::Diagnostic> interfacesOf(
			EffectRef effect_,
			ref<const Specialisation> specialisation_
		) override;

		[[nodiscard]] Vector<String> materialBindingIds(EffectRef effect_) override;

		[[nodiscard]] bool ready(EffectRef effect_, ref<const Specialisation> specialisation_) override;

		void prepare(EffectRef effect_, ref<const Specialisation> specialisation_) override;

		[[nodiscard]] nmpt<const accel::AccelerationPipeline> pipeline(EffectRef effect_, ref<const Specialisation> specialisation_) override;
	};
}
