#include "ResourcePool.hpp"

import Engine.Asserts;
import Engine.Async;
import std;

using namespace hg::engine::render::graph;
using namespace hg::engine::graphics;
using namespace hg;

namespace {
	/* unlocked on purpose: a spin lock would be held across allocator and driver calls */
	struct Exclusive {
		ref<std::atomic_flag> busy;

		explicit Exclusive(ref<std::atomic_flag> busy_) :
			busy(busy_) {
			[[maybe_unused]] const auto taken = busy.test_and_set(std::memory_order::acquire);
			::hg::assertd(not taken && "ResourcePool used from two threads at once");
		}

		~Exclusive() {
			busy.clear(std::memory_order::release);
		}
	};
}

DeviceBlockSource::DeviceBlockSource(sptr<Device> device_) :
	_device(std::move(device_)) {}

DeviceBlockSource::~DeviceBlockSource() {
	for (auto& [token, memory] : _live) {
		_device->allocator()->free(std::move(memory));
	}
}

Opt<DeviceBlock> DeviceBlockSource::allocate(const u64 size_, const u64 alignment_, const u32 memoryTypeBits_) {
	auto memory = uptr<memory::AllocatedMemory> {};
	const auto result = _device->allocator()->allocate(
		memory::MemoryLayout { alignment_, MemoryProperty::eDeviceLocal, memoryTypeBits_ },
		size_,
		memory
	);
	if (result != memory::AllocationResult::eSuccess) {
		return None;
	}

	const auto block = DeviceBlock { _next++, memory->vkMemory, size_, memory->offset };
	_live.emplace(block.token, std::move(memory));
	++_allocations;
	return SomeVal<DeviceBlock>(block);
}

void DeviceBlockSource::free(const DeviceBlock block_) {
	const auto found = _live.find(block_.token);
	if (found == _live.end()) {
		return;
	}

	auto memory = std::move(found->second);
	_live.erase(found);
	_device->allocator()->free(std::move(memory));
}

ResourcePool::ResourcePool(ref<BlockSource> source_, GraphPolicy policy_) :
	_source(source_),
	_policy(policy_) {}

ResourcePool::~ResourcePool() {
	takeReturned();
	::hg::assertd(std::ranges::none_of(_entries, [](const auto& entry_) { return entry_.inUse; }) && "block still in use");
	while (not _entries.empty()) {
		drop(_entries.size() - 1uz);
	}
}

Opt<HeapBlockRef> ResourcePool::acquireBlock(const u64 size_, const u64 alignment_, const u32 memoryTypeBits_) {
	const auto exclusive = Exclusive { _busy };
	takeReturned();

	const u64 sizeClass = std::bit_ceil(std::max<u64>(size_, 1uLL));

	for (auto& entry : _entries) {
		if (not entry.inUse && entry.sizeClass == sizeClass && entry.memoryTypeBits == memoryTypeBits_ &&
			entry.alignment >= alignment_) {
			entry.inUse = true;
			entry.switchedOff = false;
			return SomeVal<HeapBlockRef>(entry.id, entry.block);
		}
	}

	auto block = _source.allocate(sizeClass, alignment_, memoryTypeBits_);
	if (not block.has_value()) {
		evict(sizeClass);
		block = _source.allocate(sizeClass, alignment_, memoryTypeBits_);
	}

	if (not block.has_value()) {
		return None;
	}

	_entries.push_back(Entry { _nextId++, *block, sizeClass, alignment_, memoryTypeBits_, true, false, _frame });
	return SomeVal<HeapBlockRef>(_entries.back().id, *block);
}

void ResourcePool::release(ref<const HeapBlockRef> block_, const bool switchedOff_) {
	const auto guard = concurrent::SpinLock { _returnLock };
	_returned.emplace_back(block_.id, switchedOff_);
}

void ResourcePool::tick(const u64 frame_) {
	const auto exclusive = Exclusive { _busy };
	takeReturned();

	_frame = frame_;
	for (auto idx = _entries.size(); idx > 0uz; --idx) {
		const auto& entry = _entries[idx - 1uz];
		if (not entry.inUse && frame_ >= entry.lastUsed && frame_ - entry.lastUsed >= _policy.transientReleaseDelayFrames) {
			drop(idx - 1uz);
		}
	}
}

u64 ResourcePool::evict(const u64 bytes_) {
	takeReturned();

	auto freed = 0uLL;
	while (freed < bytes_) {
		auto pick = Opt<std::size_t> { None };
		for (auto idx = 0uz; idx < _entries.size(); ++idx) {
			const auto& entry = _entries[idx];
			if (entry.inUse) {
				continue;
			}

			if (not pick.has_value()) {
				pick = idx;
				continue;
			}

			const auto& best = _entries[*pick];
			if (std::tie(entry.switchedOff, best.lastUsed) > std::tie(best.switchedOff, entry.lastUsed)) {
				pick = idx;
			}
		}

		if (not pick.has_value()) {
			break;
		}

		freed += _entries[*pick].block.size;
		drop(*pick);
	}

	return freed;
}

std::size_t ResourcePool::blockCount() const noexcept {
	return _entries.size();
}

void ResourcePool::takeReturned() {
	withLock(_returnLock, [&] { _folding.swap(_returned); });

	for (const auto& [id, switchedOff] : _folding) {
		for (auto& entry : _entries) {
			if (entry.id == id) {
				entry.inUse = false;
				entry.switchedOff = switchedOff;
				entry.lastUsed = _frame;
				break;
			}
		}
	}
	_folding.clear();
}

void ResourcePool::drop(const std::size_t index_) {
	_source.free(_entries[index_].block);
	_entries.erase(_entries.begin() + static_cast<std::ptrdiff_t>(index_));
}
