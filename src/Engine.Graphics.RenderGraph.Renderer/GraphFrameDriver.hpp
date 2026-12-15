#pragma once

#include "GraphRenderer.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Render;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import Engine.Scheduler;
import std;
#endif

namespace hg::engine::render::graph {
	/** Per-frame inputs a renderer's owner fills before the frame records; may append waits and signals. */
	using InputsFn = std::function<void(ref<render::FrameRequest>, ref<ImportMap>, ref<Settings>, ref<FrameSync>)>;

	struct GraphRendererSpec {
		StringView name;
		Shape shape;
		/* adds blocks; the registry freezes after */
		std::function<void(ref<BlockRegistry>)> blocks;
		FeatureSet features;
		/* empty: only `target` is imported */
		InputsFn inputs;
		/* runs after the renderer released a target, so the owner frees what it keeps per target key; empty: nothing to free */
		std::function<void(u64)> release;
		/*
		 * a frame of the target key threw or did not render, so the owner takes back what the frame consumed (uploads); empty: nothing to
		 * take back
		 */
		std::function<void(u64)> failed {};
		/* a frame of the target key rendered, so the owner drops what it kept to take back after a failure; empty: nothing to drop */
		std::function<void(u64)> rendered {};
	};

	/** Frame slots per target; the CPU records frame f+1 while the GPU runs frame f. */
	constexpr u32 frameSlots = 2uL;

	/** Drives one `GraphRenderer` for render targets, with fixed features and settings. */
	class GraphFrameDriver :
		public FrameDriver {
	public:
		using this_type = GraphFrameDriver;

	public:
		GraphFrameDriver(
			sptr<graphics::Device> device_,
			ref<GraphRenderer> renderer_,
			const FeatureSet features_,
			Settings settings_,
			InputsFn inputs_ = {},
			std::function<void(u64)> release_ = {},
			std::function<void(u64)> failed_ = {},
			std::function<void(u64)> rendered_ = {}
		);

	private:
		sptr<graphics::Device> _device;
		ref<GraphRenderer> _renderer;
		FeatureSet _features;
		Settings _settings;
		InputsFn _inputs;
		/* release() only queues the key; frame() and the destructor drain it on the tick, so ~RenderTarget may run on any thread */
		std::function<void(u64)> _release;
		std::function<void(u64)> _failed;
		std::function<void(u64)> _rendered;
		/* views of the imported `target`, per target key and target identity; one frame per key at a time, so no lock */
		DenseMap<u64, DenseMap<u64, uptr<ViewCache>>> _views;
		/* frames issued per target key; the slot is the count modulo `frameSlots` */
		DenseMap<u64, u64> _slots;
		concurrent::SpinMutex _pendingLock;
		Vector<u64> _pending;

		void drainReleases();

	public:
		/** Imports the request's image as `target` (resting in `targetLayout`), runs the inputs, then records the frame. */
		[[nodiscard]] bool frame(ref<FrameRequest> request_) override;

		void release(const u64 targetKey_) override;

		~GraphFrameDriver() override;
	};

	/** "Scene-Renderer" (game view) and "Editor-Viewport-Renderer" (editor viewports), without blocks. */
	[[nodiscard]] Vector<GraphRendererSpec> defaultGraphRendererSpecs();

	/**
	 * One graph renderer per spec, sharing one pipeline cache. The caller registers them above Engine.Graphics.Core, which must not link this bundle.
	 * `cacheDir_` holds the pipeline cache files; empty switches persistence off. The three-argument form uses the per-user default directory.
	 */
	[[nodiscard]] Vector<std::pair<StringView, smr<FrameDriver>>> makeGraphRenderers(
		sptr<graphics::Device> device_,
		ref<engine::Scheduler> scheduler_,
		Vector<GraphRendererSpec> specs_,
		std::filesystem::path cacheDir_
	);

	[[nodiscard]] Vector<std::pair<StringView, smr<FrameDriver>>> makeGraphRenderers(
		sptr<graphics::Device> device_,
		ref<engine::Scheduler> scheduler_,
		Vector<GraphRendererSpec> specs_
	);
}
