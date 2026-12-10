#pragma once

#include "CommandPools.hpp"
#include "FrameState.hpp"
#include "PassBody.hpp"
#include "PersistentStore.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Command;
import Engine.Accel.Pipeline;
import Engine.Common;
import Engine.Driver.Vulkan;
import Engine.Graphics;
import Engine.Scheduler;
import std;
#endif

namespace hg::engine::render::graph {
	/** Binary semaphores of one frame submit (swapchain acquire and present); never on the prologue submit. */
	struct FrameSync {
		Vector<vk::Semaphore> waits;
		/* parallel to `waits`; empty means `eColorAttachmentOutput` for each */
		Vector<vk::PipelineStageFlags2> waitStages;
		Vector<vk::Semaphore> signals;

		/** Clears `out_`, then fills it. */
		void waitInfos(ref<Vector<vk::SemaphoreSubmitInfo>> out_) const;

		/** Clears `out_`, then fills it with `head_` (the timeline signal) and the binary signals. */
		void signalInfos(ref<Vector<vk::SemaphoreSubmitInfo>> out_, Opt<vk::SemaphoreSubmitInfo> head_ = None) const;

		/** Submits the waits and signals alone, without a timeline value; the caller holds the queue's submit lock. */
		void submit(ref<const vk::Queue> queue_) const;
	};

	inline const FrameSync noSync {};

	/**
	 * Records every active pass of a compiled graph on its own fiber task, into one primary command buffer per pass from the pool
	 * of the recording worker, and submits them in compiled order with one timeline signal per frame.
	 *
	 * Pool and buffer ownership: buffers are reused per (slot, worker) after `retire`; nothing is freed per frame.
	 */
	class Executor {
	public:
		using this_type = Executor;
		using ResolveFn = std::function<Opt<DeviceResource>(ResourceHandle)>;

		/** A persistent backing and the handle it resolves from; a history's read slot uses the pseudo handle `index + resources.size()`. */
		struct Backing {
			ptr<const PersistentResource> resource;
			ResourceHandle handle;
		};

	public:
		/** `store_` may be null when the graph writes no persistent resource. */
		Executor(
			sptr<graphics::Device> device_,
			ref<engine::Scheduler> scheduler_,
			ref<CommandPools> pools_,
			ptr<PersistentStore> store_,
			uptr<render::cmd::RenderCommandTranslator> translator_
		);

		Executor(ref<const this_type>) = delete;

		/** Requires an idle device. */
		~Executor();

	private:
		struct BufferList {
			std::deque<engine::accel::AccelCommandBuffer> all;
			u32 used = 0uL;
			uptr<driver::vk::VkDescriptorArena> desc;
			uptr<driver::vk::VkUploadArena> upload;
			/* scratch retained across flushes; touched only by this (slot, worker) while recording */
			driver::vk::VkDescriptorWriter writer;
			driver::vk::VkRCmdTranslator::VkState::BindingList bindings;
		};

		struct SlotState {
			u64 last = 0uLL;
			bool pending = false;
			/* a prologue is in flight without a timeline value: `retire` must drain the queue before it resets the pool */
			bool orphaned = false;

			/* per-frame scratch, cleared per frame so the capacity stays; never holds pointers into bump memory */
			Vector<bool> active, reachable;
			Vector<Vector<ptr<const BarrierSet>>> before, after;
			Vector<Vector<u32>> children;
			Vector<u32> roots, order;
			Vector<ptr<engine::accel::AccelCommandBuffer>> buffers;
			Vector<std::pair<ptr<const PersistentResource>, ptr<engine::accel::AccelCommandBuffer>>> fresh;
			Vector<vk::CommandBufferSubmitInfo> infos, prologue;
			Vector<ptr<const PersistentResource>> transitioned;
			Vector<vk::SemaphoreSubmitInfo> waits, signals;
			/* request storage per pass, so `pipelineFor` copies into retained capacity */
			Vector<PassPipelineDesc> descs;
			Specialisation specialisation;
		};

	private:
		sptr<graphics::Device> _device;
		ref<engine::Scheduler> _scheduler;
		ref<CommandPools> _pools;
		/* before `_slots`: per-slot frame arenas outlive the slot state */
		render::RenderAllocator _memory;
		ptr<PersistentStore> _store;
		uptr<render::cmd::RenderCommandTranslator> _translator;

		mutable concurrent::SpinMutex _lock;
		/* boxed: `record` and `take` keep the pointer after the lock drops, while other workers insert */
		DenseMap<std::pair<u32, u64>, uptr<BufferList>> _buffers;
		DenseMap<u32, uptr<SlotState>> _slots;

	private:
		void recordInto(
			ref<const engine::render::cmd::RenderCommandBuffer> commands_,
			ref<engine::accel::AccelCommandBuffer> cmd_,
			const u32 slot_,
			const u64 thread_,
			ref<const driver::vk::VkGraphResolver> resolver_,
			const StringView passName_ = {}
		);

		[[nodiscard]] ref<engine::accel::AccelCommandBuffer> take(const u32 slot_, const u64 thread_, ref<graphics::CommandPool> pool_);

	public:
		/**
		 * Must run on a fiber (it parks while the passes record). The slot has been `retire`d since its last frame.
		 *
		 * @param selection_ selected branch per entry of `compiled_.switchTables()`.
		 * @param bodies_ per position in `compiled_.passes()`; a null body (also a pass skipped under design 16.4) records the pass barriers only.
		 * @param pipelines_ parallel to `bodies_`, handed to `PassContext::pipeline`; empty means none.
		 * @param request_ answers `PassContext::pipelineFor`; empty means none.
		 * @param sync_ binary semaphores the frame submit waits and signals.
		 * @param valid_ answers `PassContext::valid`; empty means every resource is valid.
		 * @param written_ persistent resources this frame wrote; marked written after the submit.
		 * @returns the timeline value the submit signals.
		 */
		[[nodiscard]] u64 execute(
			ref<const CompiledGraph> compiled_,
			ref<FrameState> state_,
			const u32 slot_,
			std::span<const u32> selection_,
			std::span<const ptr<PassBody>> bodies_,
			ref<driver::vk::VkTimeline> timeline_,
			const u64 frame_,
			std::span<const ptr<const PersistentResource>> written_ = {},
			ResolveFn external_ = {},
			std::span<const Backing> backings_ = {},
			PassContext::ValidFn valid_ = {},
			std::span<const nmpt<const accel::AccelerationPipeline>> pipelines_ = {},
			PassContext::RequestFn request_ = {},
			ref<const FrameSync> sync_ = noSync
		);

		/** Waits for the slot's last value, resets its pools and recycles its buffers; call before `activate/remap/grow`. */
		void retire(const u32 slot_, ref<driver::vk::VkTimeline> timeline_);

		/** Retires the slot, then forgets its state; the slot id must not be reused. */
		void release(const u32 slot_, ref<driver::vk::VkTimeline> timeline_);

		/** Command buffers created so far; for tests. */
		[[nodiscard]] u64 bufferCount() const;

	public:
		/** Data pointers of the slot's `order`, first filled `before` entry and `infos` scratch; for tests. */
		[[nodiscard]] std::array<ptr<const void>, 3uz> scratchFingerprint(const u32 slot_) const;
	};
}
