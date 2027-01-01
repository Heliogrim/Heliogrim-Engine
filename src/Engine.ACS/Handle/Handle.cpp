module;

module Engine.ACS;

import Engine.Common;

using namespace hg::engine::acs;
using namespace hg;

Uid engine::acs::nextUid() noexcept {
	static std::atomic<u64> counter { 1uLL };
	return static_cast<Uid>(counter.fetch_add(1uLL, std::memory_order_relaxed));
}
