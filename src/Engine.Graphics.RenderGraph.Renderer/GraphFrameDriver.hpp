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
		std::function<void(RenderTargetKey)> release;
		/*
		 * a frame of the target key threw or did not render, so the owner takes back what the frame consumed (uploads); empty: nothing to
		 * take back
		 */
		std::function<void(RenderTargetKey)> failed {};
		/*
		 * a frame of the target key rendered, so the owner drops what it kept to take back after a failure; empty: nothing to drop.
		 * Copy wanted `readbacks` entries inside the hook.
		 * Their span dies with the next frame of the target and slot, or with the key's release.
		 * Await them later on a fiber, not inside the hook.
		 * Release each slot once, only after its `value` is reached.
		 * Drop a key's outstanding entries in the `release` hook.
		 * The driver's destructor does not call `release` for keys that are still live.
		 * Keep none beyond the driver: an entry holds the ring and its device buffers.
		 * Without a consumer the ring fills and later copies are skipped.
		 * The hook must not throw.
		 */
		std::function<void(RenderTargetKey, ref<const FrameResult>)> rendered {};
	};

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
			std::function<void(RenderTargetKey)> release_ = {},
			std::function<void(RenderTargetKey)> failed_ = {},
			std::function<void(RenderTargetKey, ref<const FrameResult>)> rendered_ = {}
		);

	private:
		sptr<graphics::Device> _device;
		ref<GraphRenderer> _renderer;
		FeatureSet _features;
		Settings _settings;
		InputsFn _inputs;
		/* release() only queues the key; frame() and the destructor drain it on the tick, so ~RenderTarget may run on any thread */
		std::function<void(RenderTargetKey)> _release;
		std::function<void(RenderTargetKey)> _failed;
		std::function<void(RenderTargetKey, ref<const FrameResult>)> _rendered;
		/* views of the imported `target`, per target key and target identity; one frame per driver at a time, so no lock */
		DenseMap<RenderTargetKey, DenseMap<u64, uptr<ViewCache>>> _views;
		/* frames issued per target key; the slot is the count modulo `frameSlots` */
		DenseMap<RenderTargetKey, u64> _slots;
		concurrent::ApplyQueue<RenderTargetKey> _pending;

	private:
		void releaseTarget(const RenderTargetKey key_);

	public:
		/** Imports the request's image as `target` (resting in `targetLayout`), runs the inputs, then records the frame. */
		[[nodiscard]] bool frame(ref<FrameRequest> request_) override;

		void release(const RenderTargetKey targetKey_) override;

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
