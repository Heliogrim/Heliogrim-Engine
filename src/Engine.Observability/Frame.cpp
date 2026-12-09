module;
module Engine.Observability;

import std;
import Engine.Common;

import :Capture;
import :Counter;
import :Frame;
import :Record;

void hg::engine::obs::markFrame(const u64 frameIndex_) noexcept {
	if (not captureRunning()) {
		return;
	}
	sampleGate(frameIndex_);
	traceEmit(RecordKind::eFrame, frameIndex_, 0uLL);
	for (const auto* metric = firstMetric(); metric != nullptr; metric = metric->next.load(std::memory_order_acquire)) {
		traceEmit(RecordKind::eCounter, metric->id(), metric->read(*metric));
	}
}
