#pragma once

#include <Engine.Graphics/vkinc.hpp>

#include "ExecutorGpu.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Compile;
import Engine.Accel.Pipeline;
import Engine.Accel.Storage;
import Engine.Common;
import Engine.Graphics.Render.Passes;
import Engine.Graphics.RenderGraph;
import std;
#endif

namespace hg::test::gpu {
	/** The pipelines of the upload block; a caller that keeps one compiles once. It outlives its submissions. */
	class ScatterPipeline final {
	public:
		ScatterPipeline() = default;

		ScatterPipeline(ref<const ScatterPipeline>) = delete;

		ScatterPipeline(mref<ScatterPipeline>) = delete;

		~ScatterPipeline() {
			cache.reset();
			backend.release();
		}

	public:
		ref<ScatterPipeline> operator=(ref<const ScatterPipeline>) = delete;

		ref<ScatterPipeline> operator=(mref<ScatterPipeline>) = delete;

	public:
		rg::EffectRef effect = rg::makeSceneScatterEffect();
		rg::EffectRef boundsEffect = rg::makeSceneBlockBoundsEffect();
		engine::accel::VkPipelineBackend backend;
		engine::accel::ArtifactStore artifacts;
		uptr<engine::accel::PipelineCache> cache;
		nmpt<const engine::accel::AccelerationPipeline> pipeline = nullptr;
		nmpt<const engine::accel::AccelerationPipeline> boundsPipeline = nullptr;
	};
}
