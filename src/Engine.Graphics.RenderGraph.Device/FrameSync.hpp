#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Driver.Vulkan;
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
}
