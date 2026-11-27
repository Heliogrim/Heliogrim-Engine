#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Pipeline;
import Engine.Common;
import Engine.Graphics.RenderGraph;
import std;
#endif

namespace hg::engine::render::graph {
	/** The pipeline behind a ready effect; the renderer resolves it once per frame and hands it to the pass bodies. */
	class PipelineSource {
	public:
		virtual ~PipelineSource() = default;

		/** Null while the pipeline is not ready; never compiles. The pointer stays valid for the life of the source. */
		[[nodiscard]] virtual nmpt<const accel::AccelerationPipeline> pipeline(EffectRef effect_, ref<const Specialisation> specialisation_) = 0;
	};
}
