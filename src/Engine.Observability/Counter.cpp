module;
module Engine.Observability;

import std;
import Engine.Common;

import :Counter;

namespace hg::engine::obs {
	namespace {
		/* Constant-initialised, so it is valid before any dynamic initialiser runs. */
		constinit std::atomic<ptr<const Metric>> head { nullptr };
	}
}

hg::ptr<const hg::engine::obs::Metric> hg::engine::obs::firstMetric() noexcept {
	return head.load(std::memory_order_acquire);
}

void hg::engine::obs::registerMetric(ref<Metric> metric_) noexcept {
	if (metric_.registered.exchange(true, std::memory_order_acq_rel)) {
		return;
	}

	auto* expected = head.load(std::memory_order_relaxed);
	do {
		metric_.next.store(expected, std::memory_order_relaxed);
	} while (not head.compare_exchange_weak(expected, &metric_, std::memory_order_release, std::memory_order_relaxed));
}
