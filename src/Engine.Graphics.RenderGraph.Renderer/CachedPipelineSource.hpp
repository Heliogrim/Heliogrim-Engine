#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Effect;
import Engine.Accel.Pipeline;
import Engine.Accel.Storage;
import Engine.Accel.Lang;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import std;
#endif

namespace hg::engine::render::graph {
	/** Interface lookup from the lowered stages of an effect; pipelines are requested from and resolved by the pipeline cache. */
	class CachedPipelineSource final :
		public InterfaceSource,
		public PipelineGate,
		public PipelineSource {
	public:
		using this_type = CachedPipelineSource;

	public:
		explicit CachedPipelineSource(ref<accel::PipelineCache> cache_);

	private:
		ref<accel::PipelineCache> _cache;

	public:
		[[nodiscard]] Result<Vector<accel::lang::ir::InterfaceDesc>, diag::Diagnostic> interfacesOf(
			EffectRef effect_,
			ref<const Specialisation> specialisation_
		) override;

		[[nodiscard]] Vector<String> materialBindingIds(EffectRef effect_) override;

		[[nodiscard]] PipelineHandle prepare(ref<const PassPipelineDesc> desc_, const Urgency urgency_) override;

		[[nodiscard]] u64 driverCreates() const noexcept override;

		[[nodiscard]] u32 inflight() const noexcept override;

		[[nodiscard]] nmpt<const accel::AccelerationPipeline> resolve(const PipelineHandle handle_) const noexcept override;
	};
}
