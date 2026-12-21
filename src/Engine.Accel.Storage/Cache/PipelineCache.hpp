#pragma once

#include "ArtifactStore.hpp"
#include "CacheCounters.hpp"
#include "PipelineStateKey.hpp"
#include "VariantPolicy.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Pipeline;
import Engine.Async;
import Engine.Common;
import Engine.Graphics.RenderGraph;
import Engine.Scheduler;
import std;
#endif

namespace hg::engine::accel {
	/**
	 * @details Deduplicates pipelines by `PipelineStateKey` and creates them off the frame lane, at most `inflight_` at a time.
	 *  `request` never compiles inline; `resolve` serves the fallback until the variant is ready. A failed create or
	 *  a desc that cannot be keyed is logged once and never retried. Compiles run on the lane the urgency asks for.
	 *  A visible request that misses the pre-key is keyed by its own task (the pass build must not run on the frame lane)
	 *  and forwards to the entry of an equal key. The cache must be destroyed before the scheduler stops; it may be destroyed
	 *  from a fiber, which parks until the started tasks finish. The destructor parks via `scheduler::Signal::wait`, so it must
	 *  not run on an affine thread (Signal asserts it); the only owner, GraphFrameDriver's SharedPipelines, dies on a fiber in
	 *  Graphics::destroy. The scheduler reports neither a stopped state nor a failed
	 *  push, so neither can be asserted or rolled back here.
	 */
	// shortcut: no eviction, entries live as long as the cache; add it with the budget described in design section 7
	class PipelineCache {
	public:
		using Handle = render::graph::PipelineHandle;
		using Result = nmpt<const AccelerationPipeline>;

	private:
		struct Entry;

		/** Identity of a request before the shader key is known: effect, fixed state and kind. */
		struct PreKey {
			smr<const AccelerationEffect> effect;
			FixedState state;
			/** A wrong kind must only fail its own entry. */
			PipelineKind kind = PipelineKind::eGraphics;
			[[nodiscard]] bool operator==(ref<const PreKey> other_) const noexcept {
				return effect.get() == other_.effect.get() && state == other_.state && kind == other_.kind;
			}
		};

		/** A `PreKey` looked up without copying its fixed state. */
		struct PreKeyView {
			ptr<const AccelerationEffect> effect;
			ref<const FixedState> state;
			PipelineKind kind;
		};

		struct PreKeyHash {
			using is_transparent = void;
			[[nodiscard]] size_t operator()(ref<const PreKey> key_) const noexcept;
			[[nodiscard]] size_t operator()(ref<const PreKeyView> key_) const noexcept;
		};

		struct PreKeyEqual {
			using is_transparent = void;
			[[nodiscard]] bool operator()(ref<const PreKey> l_, ref<const PreKey> r_) const noexcept { return l_ == r_; }

			[[nodiscard]] bool operator()(ref<const PreKey> l_, ref<const PreKeyView> r_) const noexcept {
				return l_.effect.get() == r_.effect && l_.state == r_.state && l_.kind == r_.kind;
			}

			[[nodiscard]] bool operator()(ref<const PreKeyView> l_, ref<const PreKey> r_) const noexcept { return (*this)(r_, l_); }
		};

	public:
		PipelineCache(ref<Scheduler> scheduler_, ref<PipelineBackend> backend_, ref<ArtifactStore> artifacts_, const ptr<VariantPolicy> policy_ = nullptr, const u32 inflight_ = 2uL);

		/** Parks via `scheduler::Signal::wait` (never on an affine thread; Signal asserts) until every started task has finished; queued ones are dropped and their waiters complete with Broken. */
		~PipelineCache();

		PipelineCache(const PipelineCache&) = delete;

	public:
		PipelineCache& operator=(const PipelineCache&) = delete;

	private:
		ref<Scheduler> _scheduler;
		ref<PipelineBackend> _backend;
		ref<ArtifactStore> _artifacts;
		ptr<VariantPolicy> _policy;
		u32 _inflight;

		mutable concurrent::SpinMutex _lock;
		DenseMap<PipelineStateKey, u32, PipelineStateKeyHash> _index;
		/** Lets a hit skip the pass build `shaderKeyOf` costs. */
		DenseMap<PreKey, u32, PreKeyHash, PreKeyEqual> _preIndex;
		Vector<uptr<Entry>> _entries;
		Deque<u32> _pendingVisible;
		Deque<u32> _pendingPrewarm;

		u32 _running = 0uL;
		/** Tasks inside `_backend.create`; unlike `_running` it excludes keying and waiting for the load. */
		std::atomic<u32> _creating { 0uL };
		bool _closing = false;

		CacheCounters _counters;
		// shortcut: percentiles cover the last 256 creates only, raise the ring if a longer window is needed
		std::array<u64, 256uz> _createMicros {};
		size_t _createTotal = 0uz;

		Opt<Future<void>> _load;
		std::atomic<bool> _loadAttached { false };
		std::atomic_flag _loadClaimed {};

		/** Set by the task that claimed `_load`; the others park on it. */
		scheduler::Signal _loaded;
		/** Started tasks that may still touch `this`; decremented under `_lock` as a task's last touch. */
		u32 _live = 0uL;
		/** Set once, by the destructor when idle or by the task that drops `_live` to 0 while closing. */
		scheduler::Signal _stopped;

	public:
		/** A desc that cannot be keyed yields a handle to a failed entry (no pipeline, only its fallback). */
		[[nodiscard]] Handle request(ref<const render::graph::PassPipelineDesc> desc_, const render::graph::Urgency urgency_);

		/** Makes every compile task wait for `loaded_` (T1a and driver cache load) before its first lookup; the frame never waits.
		 *  Call before the first `request`, once. A failed future is treated as loaded: the cache then starts cold. */
		void attachLoad(Future<void> loaded_);

		/** Completes with the pipeline, or with the fallback or null once the compile failed. Not callable on the frame lane.
		 *  Completes with Broken when the cache is destroyed while the entry is still queued or compiling. */
		[[nodiscard]] Future<Result> await(const Handle handle_);

		/** Lock-free on the entry state; a short spin lock only to read the entry pointer. Null while neither variant nor fallback is ready. */
		[[nodiscard]] Result resolve(const Handle handle_) const noexcept;

		[[nodiscard]] u64 driverCreates() const noexcept;

		[[nodiscard]] CacheCounters counters() const;

		/** Driver creates running now. */
		[[nodiscard]] u32 inflight() const noexcept;

		/** Entries queued (visible or prewarm; a prewarm entry is keyed once it is taken) plus driver creates running now. */
		[[nodiscard]] u32 outstanding() const;

	private:
		/** Parks the calling compile task until the attached load finished; an atomic check afterwards. */
		void awaitLoaded();

		/** Pops the next queued entry and counts it as running and live; null when closing, saturated or empty. Needs `_lock`. */
		[[nodiscard]] ptr<Entry> takeNextLocked();

		void start(ref<Entry> entry_);

		void run(ref<Entry> entry_);

		/** Keys a deferred entry and settles it (failed, forwarded or admitted); true when it must still be created. Waiters of a finished entry go to `waiters_`. */
		[[nodiscard]] bool key(ref<Entry> entry_, ref<Vector<Promise<Result>>> waiters_);
	};
}
