module;
module Engine.Observability;

import std;
import Engine.Common;
import Engine.Scheduler;

import :Capture;
import :Counter;
import :Frame;
import :MemoryCounters;
import :Record;

namespace {
	extern std::atomic_flag drainQueued;
}

void hg::engine::obs::markFrame(const u64 frameIndex_) noexcept {
	if (not captureRunning()) {
		return;
	}

	publishMemoryCounters();
	sampleGate(frameIndex_);
	traceEmit(RecordKind::eFrame, frameIndex_, 0uLL);
	for (const auto* metric = firstMetric(); metric != nullptr; metric = metric->next.load(std::memory_order_acquire)) {
		traceEmit(RecordKind::eCounter, metric->id(), metric->read(*metric));
	}
}

void hg::engine::obs::submitFrameDrain() noexcept {
	if (not captureRunning() || drainQueued.test_and_set(std::memory_order_acq_rel)) {
		return;
	}

	try {
		Scheduler::get()->exec(
			scheduler::task::make_task(
				[] {
					drainQueued.clear(std::memory_order_release);
					drainFrame();
				},
				scheduler::Lane::eBackground
			)
		);
	} catch (...) {
		drainQueued.clear(std::memory_order_release);
	}
}

/**/

namespace {
	/* At most one drain task is queued; a busy scheduler never piles them up. */
	std::atomic_flag drainQueued {};
}
