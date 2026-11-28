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
			accel::FixedState state {};
			// shortcut: stays null until the pipeline cache compiles it
			smr<const accel::AccelerationPipeline> pipeline {};
		};

	private:
		mutable concurrent::SpinMutex _lock;
		// shortcut: requests only, no pipeline object, and a linear scan; the pipeline cache replaces it.
		Vector<Entry> _entries;

	public:
		[[nodiscard]] Result<Vector<accel::lang::ir::InterfaceDesc>, diag::Diagnostic> interfacesOf(
			EffectRef effect_,
			ref<const Specialisation> specialisation_
		) override;

		[[nodiscard]] Vector<String> materialBindingIds(EffectRef effect_) override;

		[[nodiscard]] PipelineHandle prepare(ref<const PassPipelineDesc> desc_, Urgency urgency_) override;

		[[nodiscard]] u64 driverCreates() const noexcept override;

		[[nodiscard]] nmpt<const accel::AccelerationPipeline> resolve(PipelineHandle handle_) const noexcept override;
	};
}
