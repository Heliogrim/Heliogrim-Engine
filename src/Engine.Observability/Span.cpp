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
	return emitSpan(RecordKind::eBegin, 0uLL, std::bit_cast<u64>(&site_));
}

void hg::engine::obs::traceEnd(const u64 spanId_) noexcept {
	emitSpan(RecordKind::eEnd, spanId_, 0uLL);
}
