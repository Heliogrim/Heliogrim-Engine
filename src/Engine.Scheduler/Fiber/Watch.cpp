#include "Watch.hpp"

#if not defined(NDEBUG) || defined(HG_ALLOC_GATE)

#include "Fiber.hpp"

using namespace hg::engine::scheduler::fiber;
using namespace hg;

namespace {
	thread_local u32 threadDepth = 0uL;

	[[nodiscard]] ref<u32> depth() noexcept {
		const auto fiber = self::current();
		return fiber != nullptr ? fiber->watchDepth : threadDepth;
	}
}

self::WatchScope::WatchScope() noexcept :
	_depth(&depth()) {
	++*_depth;
}

self::WatchScope::~WatchScope() noexcept {
	--*_depth;
}

bool self::watching() noexcept {
	return depth() > 0uL;
}

#endif
