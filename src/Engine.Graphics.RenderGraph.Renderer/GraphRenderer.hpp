#pragma once

#include "FrameTimes.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Driver.Vulkan;
import Engine.Graphics;
import Engine.Graphics.Render;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import Engine.Scheduler;
import std;
#endif

namespace hg::engine::render::graph {
	/** One render target and frame slot the renderer draws into. */
	struct FrameTarget {
		/* names the target to the persistent store and the per-target state */
		RenderTargetKey key;

		TargetExtent extent {};

		/* the slot has been idle since its last frame, or `frame` retires it */
		u32 slot = 0uL;
	};

	/** A resource the caller owns and supplies per frame. */
	struct ImportedResource {
		DeviceResource resource {};

		/* a content serial (asset or texture serial), never a pointer; 0 is not a valid identity */
		u64 identity = 0uLL;
	};

	/** Imported resources by declared name. */
	using ImportMap = DenseMap<String, ImportedResource>;

	struct FrameResult {
		/* false while no compiled graph exists yet for the target: nothing was recorded */
		bool rendered = false;

		/* the graph that rendered, empty values when `rendered` is false */
		GraphKey key {};

		u64 value = 0uLL;

		/* the extent the graph rendered at; differs from the requested one after a failed remap */
		TargetExtent extent {};

		/* passes whose effect has no ready pipeline this frame (design 16.4) */
		u32 skipped = 0uL;

		/* one entry per readback whose copy ran this frame; empty for graphs without readbacks; valid until the next `frame` call for the same target and slot, or `release` of the key */
		std::span<const ReadbackResult> readbacks {};
	};

	/** Frame slots per target; the CPU records frame f+1 while the GPU runs frame f. */
	constexpr u32 frameSlots = 2uL;

	/** Cumulative since construction. Command buffers are not counted. */
	struct GraphCounters {
		u64 compiles = 0uLL;
		u64 pipelineCreations = 0uLL;
		u64 allocations = 0uLL;
		/* per target render call: frames that rendered with at least one pass skipped for a missing pipeline */
		u64 framesWithSkip = 0uLL;
		/* per target render call, judged against that target's own frame times */
		u64 hitchFrames = 0uLL;
		u64 hitchMicros = 0uLL;
		/* readback rings created; steady frames add none */
		u64 ringAllocations = 0uLL;
		/* a compile that returned diagnostics or threw */
		u64 compileFailures = 0uLL;
	};

	/**
	 * Drives render targets from compiled graphs. A key without a compiled graph is compiled by a scheduler task while the
	 * target keeps rendering its old graph; the swap happens at the start of a later frame (design 5.3).
	 */
	class GraphRenderer {
	public:
		using this_type = GraphRenderer;

	public:
		/**
		 * @param registry_ must be frozen and outlive the renderer.
		 * @param counts_ answers `SizeRule::countName` from scene threads and workers; empty counts every item as 0.
		 * @param gate_ must also be the `PipelineSource` that resolves the handles it hands out; otherwise no pass is skipped for a missing pipeline.
		 * @param source_ is called from scheduler workers during compiles and must outlive the renderer.
		 */
		GraphRenderer(
			Shape shape_,
			ref<BlockRegistry> registry_,
			const GraphPolicy policy_,
			sptr<graphics::Device> device_,
			ref<engine::Scheduler> scheduler_,
			ref<InterfaceSource> source_,
			ptr<PipelineGate> gate_ = nullptr,
			SceneCounts counts_ = {}
		);

		GraphRenderer(ref<const this_type>) = delete;

		/** Waits for in-flight compiles and an idle device; destroy it off the scheduler workers, or the wait can starve them. */
		~GraphRenderer();

	private:
		struct TargetState {
			Arci<const CompiledGraph> active;
			uptr<FrameState> state;
			TargetExtent extent;
			u32 execSlot = 0uL;
			/* frame times of this target alone, so a cheap and a heavy viewport never share a median; guarded by `_lock` */
			FrameTimes times;
			/* per position in `active->passes()`; null where the pass declares no body */
			Vector<ErasedBody> bodies;
			/* per position in `active->passes()`; invalid where the pass has no effect or no prewarm request */
			Vector<PipelineHandle> handles;
			/* per `active->readbacks()` entry: the ring bytes its installed copy body was built for, 0 before; reset on activation */
			Vector<u64> readbackBytes;
			/* scratch: ring bytes derived from the current extent this frame; capacity kept across frames */
			Vector<u64> readbackWanted;
			/* this frame's rings, one per `active->readbacks()` entry, copied from `_rings` */
			Vector<sptr<ReadbackRing>> rings;
			/* delivered through `FrameResult::readbacks`; capacity kept across frames */
			Vector<ReadbackResult> readbacks;
		};

		/** The rings of one target key, shared by both frame slots: one per readback of the graph `graph`. */
		struct KeyRings {
			GraphKey graph {};
			Vector<sptr<ReadbackRing>> rings;
		};

	private:
		Shape _shape;
		ref<BlockRegistry> _registry;
		ref<engine::Scheduler> _scheduler;
		ref<InterfaceSource> _source;
		ptr<PipelineGate> _gate;
		SceneCounts _counts;
		sptr<graphics::Device> _device;

		GraphCompiler _compiler;
		CompileCache _cache;
		std::atomic<u64> _compiles { 0uLL };
		std::atomic<u32> _inflight { 0uL };
		std::atomic<u64> _compileFailures { 0uLL };
		std::atomic<u64> _framesWithSkip { 0uLL };
		std::atomic<u64> _ringAllocations { 0uLL };
		std::atomic<u64> _hitchFrames { 0uLL };
		std::atomic<u64> _hitchMicros { 0uLL };

		concurrent::SpinMutex _lock;

		/* written by the compile task before the graph is cached, read when a target activates it; shortcut: never erased, `_cache` has no eviction yet, erase with it */
		DenseMap<GraphKey, Vector<PipelineHandle>, GraphKeyHash> _handles;
		DenseSet<std::tuple<u64, u64, u64>> _requested;
		DenseMap<std::pair<RenderTargetKey, u32>, uptr<TargetState>> _targets;
		DenseMap<RenderTargetKey, KeyRings> _rings;

		/* log-once for a readback skipped because its imported buffer is too small */
		std::atomic<bool> _warnedSmallImport { false };

		u32 _nextSlot = 0uL;

		u64 _began = 0uLL;

		/* frames inside `frame` per target key; `release` refuses while one runs */
		DenseMap<RenderTargetKey, u32> _inUse;

		/* target keys inside `release`; `frame` refuses them so no frame re-creates state that is being freed */
		DenseSet<RenderTargetKey> _releasing;

		/* identity-scoped persistents unused for this many frames are released */
		u32 _identityDelay;

		DeviceBlockSource _blocks;
		ResourcePool _pool;
		CommandPools _pools;
		PersistentStore _store;
		Executor _executor;

	private:
		void request(ref<const GraphKey> key_, const FeatureSet features_, const Settings settings_);

		[[nodiscard]] FrameResult frameUntimed(
			const FrameTarget target_,
			ref<const FeatureSet> features_,
			ref<const Settings> settings_,
			const u64 frame_,
			ref<const SwitchState> switches_,
			ref<const ImportMap> imports_,
			ref<const FrameSync> sync_,
			ref<bool> submitted_
		);

	public:
		/**
		 * Must run on a fiber, one call per target key at a time (throws `std::logic_error` otherwise). Renders the target's active graph, or just the newly compiled one when it became ready.
		 * Requests the compile of the key for `features_` and `settings_` when it is neither cached nor requested.
		 * `switches_` picks each switch's branch by declared name; unknown names are ignored and a branch out of range renders branch 0.
		 * `imports_` supplies every `Lifetime::eImported` resource of the active graph; a missing one throws `std::invalid_argument` naming it, before anything is recorded.
		 * `eOnceUntilInvalidated` and `eOnChange` passes skip their body (barriers kept) while all their persistent outputs were written; an `eOnChange` pass scopes them by the identity of its trigger import.
		 * Passes run their declared bodies; a skipped pass (16.4) or one in an unselected branch records its barriers only.
		 * `sync_` goes on the frame submit; a frame that renders nothing still submits it empty, so acquire and present semaphores are consumed.
		 */
		[[nodiscard]] FrameResult frame(
			const FrameTarget target_,
			ref<const FeatureSet> features_,
			ref<const Settings> settings_,
			const u64 frame_,
			ref<const SwitchState> switches_,
			ref<const ImportMap> imports_,
			ref<const FrameSync> sync_ = noSync
		);

		/** Retires the target's slots, then frees its frame states and persistent resources. Throws `std::logic_error` while a frame of the target runs; `frame` throws for the target until it returns. */
		void release(const RenderTargetKey targetKey_);

		/** Whether the key's compiled graph is cached; for tests. */
		[[nodiscard]] bool ready(ref<const FeatureSet> features_, ref<const Settings> settings_);

		/** Starts the compile for a key without rendering. */
		void prewarm(ref<const FeatureSet> features_, ref<const Settings> settings_);

		/** Persistent resources allocated so far; a steady value means none was replaced. */
		[[nodiscard]] u64 persistentAllocations();

		/** Persistent resources not yet freed, deferred ones included; drops after `release` and once replaced ones drain. */
		[[nodiscard]] u64 persistentLive();

		/** Persistent resources some frame wrote since their allocation; a skipped writer leaves its resource out (design 16.4). */
		[[nodiscard]] u64 persistentWritten();

		/** Frames of the target inside `frame`; for tests. */
		[[nodiscard]] u32 running(const RenderTargetKey targetKey_);

		/** Compiles started so far; for tests and counters. */
		[[nodiscard]] u64 compiles() const noexcept;

		/** Compile tasks queued or running; zero means no compile can still publish a graph. */
		[[nodiscard]] u32 inflightCompiles() const noexcept;

		/** The timeline the frame submits signal; for tests. */
		[[nodiscard]] ref<driver::vk::VkTimeline> vkTimeline() const noexcept {
			return _device->graphicsQueue()->timeline();
		}

		[[nodiscard]] vk::Semaphore timeline() const noexcept {
			return vk::Semaphore { vkTimeline().semaphore() };
		}

		[[nodiscard]] GraphCounters counters() const noexcept;
	};
}
