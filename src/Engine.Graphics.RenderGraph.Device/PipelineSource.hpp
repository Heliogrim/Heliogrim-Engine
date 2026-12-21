#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Pipeline;
import Engine.Common;
import Engine.Graphics.RenderGraph;
import std;
#endif

namespace hg::engine::render::graph {
	/** The pipeline behind a ready handle; the renderer resolves it once per frame and hands it to the pass bodies. It is a gate that resolves its own handles. */
	class PipelineSource :
		public PipelineGate {
	public:
		~PipelineSource() override = default;

		/** Null for an invalid handle or while the pipeline is not ready; never compiles. The pointer stays valid for the life of the source. */
		[[nodiscard]] virtual nmpt<const accel::AccelerationPipeline> resolve(PipelineHandle handle_) const noexcept = 0;
	};
}
