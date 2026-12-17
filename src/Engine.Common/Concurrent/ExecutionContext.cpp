#include "ExecutionContext.hpp"

using namespace hg::concurrent;
using namespace hg;

namespace {
	std::atomic<ptr<const ExecutionContextHooks>> activeHooks { nullptr };
}

void concurrent::installExecutionContextHooks(ref<const ExecutionContextHooks> hooks_) noexcept {
	activeHooks.store(&hooks_, std::memory_order_release);
}

u64 concurrent::threadExecutionContextId() noexcept {
	// Address of a thread-local is non-zero and unique among live threads; no scheduler dependency needed.
	thread_local constinit char anchor = 0;
	return reinterpret_cast<u64>(&anchor);
}

u64 concurrent::executionContextId() noexcept {

	const auto hooks = activeHooks.load(std::memory_order_acquire);
	if (hooks == nullptr || hooks->id == nullptr) {
		return threadExecutionContextId();
	}

	return hooks->id();
}

void concurrent::relax() {

	const auto hooks = activeHooks.load(std::memory_order_acquire);
	if (hooks == nullptr || hooks->relax == nullptr) {
		std::this_thread::yield();
		return;
	}

	hooks->relax();
}
