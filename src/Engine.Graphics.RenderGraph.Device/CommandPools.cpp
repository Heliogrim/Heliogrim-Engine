#include "CommandPools.hpp"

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

	/* A key is only ever used by its own worker, so the returned reference needs no lock. */
	{
		concurrent::SpinLock guard { _lock };
		if (const auto found = _pools.find(key); found != _pools.end()) {
			return *found->second;
		}
	}

	/* created outside the spin lock: `setup` is a driver call, and no other worker creates this key */
	auto pool = make_uptr<graphics::CommandPool>(_device->graphicsQueue());
	pool->setup();

	concurrent::SpinLock guard { _lock };
	return *_pools.emplace(key, std::move(pool)).first->second;
}

void CommandPools::reset(const u32 slot_, ref<driver::vk::VkTimeline> timeline_, const u64 value_) {
	if (value_ != 0uLL) {
		// shortcut: no deadline, a GPU hang that never reports device lost parks the caller; add a timeout if hangs without TDR show up
		timeline_.waitable(value_)->wait();
	}

	auto selected = Vector<ptr<graphics::CommandPool>> {}; {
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
