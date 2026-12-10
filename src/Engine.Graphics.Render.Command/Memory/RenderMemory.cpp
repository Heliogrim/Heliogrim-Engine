#include "RenderMemory.hpp"

import std;
import Engine.Common;
import Engine.Memory;

using namespace hg;
using namespace hg::engine::render;

RenderAllocator::RenderAllocator(ref<const engine::memory::RetentionSettings> settings_) :
	_pool(Domain::tag, settings_),
	_domain(_pool) {}

RenderAllocator::~RenderAllocator() {
	// arenas must reset into the pool before the pool dies
	_frames.clear();
}

ref<FrameArena> RenderAllocator::frame(const u32 slot_) {
	{
		concurrent::SpinLock guard { _mtx };
		if (const auto it = _frames.find(slot_); it != _frames.end()) {
			return *it->second;
		}
	}

	auto fresh = make_uptr<FrameArena>(_pool);

	concurrent::SpinLock guard { _mtx };
	// a racing creator wins; the loser's arena resets on destruction
	return *_frames.try_emplace(slot_, std::move(fresh)).first->second;
}

void RenderAllocator::release(const u32 slot_) noexcept {
	// the arena resets into the pool when `dropped` dies, after the lock is gone
	auto dropped = uptr<FrameArena> {};
	{
		concurrent::SpinLock guard { _mtx };
		const auto it = _frames.find(slot_);
		if (it == _frames.end()) {
			return;
		}

		dropped = std::move(it->second);
		_frames.erase(it);
	}
}

ptr<void> RenderAllocator::allocate(const std::size_t size_, const std::size_t align_) {
	return _domain.allocate(size_, align_);
}

void RenderAllocator::deallocate(ptr<void> mem_, const std::size_t size_, const std::size_t align_) noexcept {
	_domain.deallocate(mem_, size_, align_);
}

ref<engine::memory::PagePool> RenderAllocator::pool() noexcept {
	return _pool;
}

void RenderAllocator::endFrame() noexcept {
	_pool.endCycle();
}
