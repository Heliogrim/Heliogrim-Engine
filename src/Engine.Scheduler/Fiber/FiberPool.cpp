#include "FiberPool.hpp"

#include <Engine.Common/__macro.hpp>

#include "FiberLaunchPad.hpp"
#include "../Thread/Thread.hpp"

import Engine.Asserts;
import Engine.Common;
import Engine.Logging;
import std;

using namespace hg::engine::scheduler::fiber;
using namespace hg;

FiberPool::Local::Local(ref<FiberPool> pool_) noexcept :
	_pool(std::addressof(pool_)),
	_count(0),
	_fibers() {}

FiberPool::Local::~Local() {
	_pool->spill({ _fibers.data(), _count });
}

ptr<Fiber> FiberPool::Local::acquire() {

	if (_count == 0) {
		_count = _pool->refill({ _fibers.data(), batch });
	}

	if (_count == 0) {
		auto* const fiber = _pool->acquireNew();
		if (fiber == nullptr) {
			::hg::panic("Could not acquire fiber. Failed to reuse and failed to acquire new.");
		}

		return fiber;
	}

	// LIFO keeps the hottest stack
	return _fibers[--_count];
}

void FiberPool::Local::release(mref<ptr<Fiber>> fiber_) {
#if not defined(NDEBUG) || defined(HG_ALLOC_GATE)
	::hg::assertd(fiber_->watchDepth == 0uL);
#endif

	if (_count == localCap) {
		// spill the oldest half, the newest stacks stay hot
		_pool->spill({ _fibers.data(), localCap / 2 });
		::hg::CopyTo(_fibers.begin() + localCap / 2, _fibers.end(), _fibers.begin());
		_count -= localCap / 2;
	}

	_fibers[_count++] = fiber_;
}

void FiberPool::Local::idle() noexcept {

	if (_count <= reserve) {
		return;
	}

	const auto surplus = _count - reserve;
	_pool->spill({ _fibers.data(), surplus });
	::hg::CopyTo(_fibers.begin() + surplus, _fibers.begin() + _count, _fibers.begin());
	_count = reserve;
}

FiberPool::FiberPool(size_t globalCap_) :
	_mtx(),
	_free(),
	_cap(globalCap_ > 0 ? globalCap_ : thread::getNativeThreadCount() * localCap),
	_created(0) {
	_free.reserve(_cap);
}

FiberPool::~FiberPool() {
	tidy();
}

void FiberPool::tidy() {

	// Warning: for simplicity, we assume that we don't tidy call from fiber

	for (auto* const entry : _free) {
		entry->destroy();
		delete entry;
	}

	_free.clear();
}

u64 FiberPool::created() const noexcept {
	return _created.load();
}

// Pooled fibers keep their track on reuse; only a newly created fiber gets a new id.
static std::atomic<u32> nextTrack { 1 };

ptr<Fiber> FiberPool::acquireNew() noexcept {

	auto* fiber = new Fiber {};
	Fiber::create(fiber, &FiberLaunchPad::launch);
	fiber->traceTrack = nextTrack.fetch_add(1, std::memory_order::relaxed);

	/**
	 *
	 */
	if (fiber->handle == nullptr) [[unlikely]] {
		IM_CORE_ERROR("Failed to create a new fiber using the platform factory function.");
		fiber->destroy();
		delete fiber;
		fiber = nullptr;
		return nullptr;
	}

	_created.fetch_add(1);
	return fiber;
}

u32 FiberPool::refill(std::span<ptr<Fiber>> out_) noexcept {

	concurrent::SpinLock lck { _mtx };

	const auto count = std::min(out_.size(), _free.size());
	::hg::CopyTo(std::span(_free).last(count), out_.begin());
	_free.resize(_free.size() - count);

	return static_cast<u32>(count);
}

void FiberPool::spill(std::span<const ptr<Fiber>> in_) noexcept {

	auto kept = size_t { 0 };
	{
		concurrent::SpinLock lck { _mtx };

		kept = std::min(in_.size(), _cap - _free.size());
		const auto keep = in_.first(kept);
		_free.insert(_free.end(), keep.begin(), keep.end());
	}

	// destroy outside the lock; the stack teardown is slow
	for (const auto entry : in_.subspan(kept)) {
		entry->destroy();
		delete entry;
	}
}
