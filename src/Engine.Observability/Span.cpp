module;
module Engine.Observability;

import std;
import Engine.Common;

import :Site;
import :Span;

using namespace hg::engine::obs;
using namespace hg;

std::atomic<u32> hg::engine::obs::captureEpoch { 0 };

StubEvent hg::engine::obs::stubEvents[stubCapacity] {};
std::atomic<u32> hg::engine::obs::stubCount { 0 };

namespace hg::engine::obs { namespace {
	std::atomic<u64> nextSpanId { 1 };
} }

u64 hg::engine::obs::traceBegin(ref<const SpanSite>) noexcept {
	const auto id = nextSpanId.fetch_add(1, std::memory_order_relaxed);
	const auto at = stubCount.fetch_add(1, std::memory_order_relaxed);
	if (at < stubCapacity) {
		stubEvents[at] = { true, id };
	}
	return id;
}

void hg::engine::obs::traceEnd(u64 spanId_) noexcept {
	const auto at = stubCount.fetch_add(1, std::memory_order_relaxed);
	if (at < stubCapacity) {
		stubEvents[at] = { false, spanId_ };
	}
}

void hg::engine::obs::stubReset() noexcept {
	stubCount.store(0, std::memory_order_relaxed);
}
