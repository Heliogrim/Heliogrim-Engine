#include "CommandPools.hpp"

#include <Engine.Graphics/vkinc.hpp>

import Engine.Scheduler;

using namespace hg::engine::render::graph;
using namespace hg::engine;
using namespace hg;

CommandPools::CommandPools(sptr<graphics::Device> device_) :
	_device(std::move(device_)) {}

CommandPools::~CommandPools() {
	for (auto& [key, pool] : _pools) {
		pool->destroy();
	}
}

ref<graphics::CommandPool> CommandPools::acquire(const u32 slot_) {
	const auto key = std::make_pair(slot_, engine::scheduler::thread::self::getIdx());

	/* The pool is created under the lock; a key is only ever used by its own worker, so the returned reference needs none. */
	concurrent::SpinLock guard { _lock };
	auto& pool = _pools[key];
	if (pool == nullptr) {
		pool = make_uptr<graphics::CommandPool>(_device->graphicsQueue());
		pool->setup();
	}
	return *pool;
}

void CommandPools::reset(const u32 slot_, ref<driver::vk::VkTimeline> timeline_, const u64 value_) {
	if (value_ != 0uLL) {
		timeline_.waitable(value_)->wait();
	}

	Vector<ptr<graphics::CommandPool>> selected {};
	{
		concurrent::SpinLock guard { _lock };
		for (auto& [key, pool] : _pools) {
			if (key.first == slot_) {
				selected.push_back(pool.get());
			}
		}
	}
	for (const auto pool : selected) {
		pool->reset();
	}
	_resets.fetch_add(1uLL, std::memory_order_release);
}

u64 CommandPools::resets() const noexcept {
	return _resets.load(std::memory_order_acquire);
}
