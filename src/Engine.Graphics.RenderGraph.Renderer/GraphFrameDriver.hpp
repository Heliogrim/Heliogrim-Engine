#pragma once

#include "GraphRenderer.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Render;
import Engine.Graphics.RenderGraph;
import Engine.Scheduler;
import std;
#endif

namespace hg::engine::render::graph {
	/** Drives one `GraphRenderer` for render targets, with fixed features and settings. */
	class GraphFrameDriver :
		public FrameDriver {
	public:
		using this_type = GraphFrameDriver;

	public:
		GraphFrameDriver(ref<GraphRenderer> renderer_, FeatureSet features_, Settings settings_);

	private:
		ref<GraphRenderer> _renderer;
		FeatureSet _features;
		Settings _settings;

	public:
		[[nodiscard]] bool frame(u64 targetKey_, math::uivec2 extent_, u64 frame_) override;

		void release(u64 targetKey_) override;
	};

	/**
	 * The graph renderers "Scene-Renderer" (game view) and "Editor-Viewport-Renderer" (editor viewports).
	 * The caller registers them above Engine.Graphics.Core, which must not link this bundle.
	 * `cacheDir_` holds the pipeline cache files; empty switches persistence off. The two-argument form uses the per-user default directory.
	 */
	[[nodiscard]] Vector<std::pair<StringView, smr<FrameDriver>>> makeGraphRenderers(sptr<graphics::Device> device_, ref<engine::Scheduler> scheduler_, std::filesystem::path cacheDir_);

	[[nodiscard]] Vector<std::pair<StringView, smr<FrameDriver>>> makeGraphRenderers(sptr<graphics::Device> device_, ref<engine::Scheduler> scheduler_);
}
