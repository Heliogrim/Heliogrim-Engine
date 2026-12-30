#pragma once

#include "LightGridConfig.hpp"
#include "LightGridState.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import Engine.Graphics.RenderGraph.Renderer;
#endif

namespace hg::engine::render::graph {
	class LightGridMonitor {
	private:
		struct Target {
			math::uivec2 extent {};
			math::uivec2 loggedExtent {};
			LightGridState peaks {};
			Vector<ReadbackResult> pending;
		};

	public:
		LightGridMonitor(sptr<graphics::Device> device_, const LightGridConfig config_);

	private:
		sptr<graphics::Device> _device;
		LightGridConfig _config;
		DenseMap<RenderTargetKey, Target> _targets;

	public:
		/** Takes over all readbacks of `result_`. */
		void rendered(const RenderTargetKey targetKey_, ref<const FrameResult> result_);

		void release(const RenderTargetKey targetKey_);

	private:
		void logMemory(const RenderTargetKey targetKey_, ref<Target> target_, const math::uivec2 extent_) const;

		void readCounters(const RenderTargetKey targetKey_, ref<Target> target_) const;
	};

	/** Raises `peaks_` once a drop counter of `state_` reached twice its peak, so a lasting overflow is not reported every frame. */
	[[nodiscard]] bool raiseDropPeaks(ref<LightGridState> peaks_, ref<const LightGridState> state_) noexcept;
}
