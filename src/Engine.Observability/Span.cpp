module;
module Engine.Observability;

import std;
import Engine.Common;

import :Capture;
import :Record;
import :Span;

using namespace hg::engine::obs;
using namespace hg;

std::atomic<hg::u32> hg::engine::obs::captureEpoch { 0 };

u64 hg::engine::obs::traceBegin(ref<const SpanSite> site_) noexcept {
	const auto ring = ringOfThread();
	if (ring == noRing) {
		return 0uLL;
	}
	const auto id = nextSpanId(ring);
	emitOnTrack(ring, RecordKind::eBegin, id, std::bit_cast<u64>(&site_));
	return id;
}

void hg::engine::obs::traceEnd(const u64 spanId_) noexcept {
	const auto ring = ringOfThread();
	if (ring == noRing) {
		return;
	}
	emitOnTrack(ring, RecordKind::eEnd, spanId_, 0uLL);
}
