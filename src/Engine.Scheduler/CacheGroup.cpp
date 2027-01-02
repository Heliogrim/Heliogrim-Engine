#include "CacheGroup.hpp"

#include "Fiber/Fiber.hpp"
#include "Task/Task.hpp"

using namespace hg::engine::scheduler;
using namespace hg;

CacheGroup hg::engine::scheduler::resolveCacheGroup(const CacheGroup requested_) noexcept {

	if (requested_ != CacheGroup::eInherit) {
		return requested_;
	}

	const auto* const running = fiber::self::current();
	if (running == nullptr || running->task == nullptr || running->task->cacheGroup == CacheGroup::eInherit) {
		return CacheGroup::eFirst;
	}

	return running->task->cacheGroup;
}
