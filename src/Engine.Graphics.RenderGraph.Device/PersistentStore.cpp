#include "PersistentStore.hpp"

#include <Engine.Graphics/vkinc.hpp>

import std;

using namespace hg::engine::render::graph;
using namespace hg;

namespace {
	[[nodiscard]] u64 historyScope(const u64 targetKey_, const u64 slot_) noexcept {
		u64 scope = targetKey_;
		hash::hash_combine(scope, slot_);
		return scope;
	}

	void mix(ref<u64> seed_, ref<const SizeRule> rule_) noexcept {
		hash::hash_combine(seed_, static_cast<u64>(rule_.mode));
		hash::hash_combine(seed_, rule_.bytes);
		hash::hash_combine(seed_, rule_.stride);
		hash::hash_combine(seed_, std::hash<std::string_view> {}(rule_.countName));
		hash::hash_combine(seed_, rule_.capacity);
		hash::hash_combine(seed_, std::bit_cast<u32>(rule_.growth));
	}
}

u64 hg::engine::render::graph::descriptionHash(ref<const ResourceDesc> desc_) noexcept {
	u64 seed = desc_.index();
	if (const auto* image = std::get_if<ImageDesc>(&desc_)) {
		hash::hash_combine(seed, static_cast<u64>(image->format));
		hash::hash_combine(seed, static_cast<u64>(image->extent.mode));
		hash::hash_combine(seed, image->extent.fixed.x);
		hash::hash_combine(seed, image->extent.fixed.y);
		hash::hash_combine(seed, image->extent.fixed.z);
		hash::hash_combine(seed, std::bit_cast<u32>(image->extent.scale));
		hash::hash_combine(seed, image->layers);
		hash::hash_combine(seed, image->mips);
		hash::hash_combine(seed, static_cast<u64>(image->samples));
	} else if (const auto* buffer = std::get_if<BufferDesc>(&desc_)) {
		mix(seed, buffer->size);
	} else if (const auto* accel = std::get_if<AccelDesc>(&desc_)) {
		hash::hash_combine(seed, accel->topLevel ? 1uLL : 0uLL);
		mix(seed, accel->maxInstances);
	}
	return seed;
}

PersistentStore::PersistentStore(sptr<graphics::Device> device_, ref<ResourcePool> pool_, SceneCounts counts_) :
	_device(device_),
	_pool(pool_),
	_sizes(device_, std::move(counts_)) {}

PersistentStore::~PersistentStore() {
	for (auto& [key, entry] : _entries) {
		drop(*entry);
	}
	discard(takeReplaced());
}

Vector<uptr<PersistentResource>> PersistentStore::takeReplaced() {
	concurrent::SpinLock guard { _lock };
	return std::exchange(_replaced, {});
}

void PersistentStore::discard(Vector<uptr<PersistentResource>> resources_) {
	concurrent::SpinLock guard { _lock };
	for (const auto& entry : resources_) {
		drop(*entry);
	}
}

void PersistentStore::drop(ref<PersistentResource> entry_) {
	_sizes.destroy(entry_.resource);
	_pool.release(entry_.block);
	--_live;
}

bool PersistentStore::isTargetRelative(ref<const ResourceDesc> desc_) noexcept {
	if (const auto* image = std::get_if<ImageDesc>(&desc_)) {
		return image->extent.mode == ExtentRule::Mode::eTargetRelative;
	}
	if (const auto* buffer = std::get_if<BufferDesc>(&desc_)) {
		return buffer->size.mode == SizeRule::Mode::ePerTargetPixel;
	}
	if (const auto* accel = std::get_if<AccelDesc>(&desc_)) {
		return accel->maxInstances.mode == SizeRule::Mode::ePerTargetPixel;
	}
	return false;
}

ptr<const PersistentResource> PersistentStore::acquire(
	const StringView name_,
	const u64 scope_,
	ref<const ResourceDesc> desc_,
	ref<const TargetExtent> target_
) {
	// A device-shared resource would be replaced by whichever target resized last, thrashing the others.
	if (scope_ == deviceScope && isTargetRelative(desc_)) {
		throw std::logic_error("A target-relative persistent resource needs a target scope.");
	}
	concurrent::SpinLock guard { _lock };
	return slot(name_, scope_, desc_, target_);
}

ptr<PersistentResource> PersistentStore::slot(
	const StringView name_,
	const u64 scope_,
	ref<const ResourceDesc> desc_,
	ref<const TargetExtent> target_
) {
	// The resolved size joins the key, so a target-relative resource is reallocated on resize.
	auto hash = descriptionHash(desc_);
	if (const auto* image = std::get_if<ImageDesc>(&desc_)) {
		const auto extent = resolve(image->extent, target_);
		hash::hash_combine(hash, extent.x);
		hash::hash_combine(hash, extent.y);
		hash::hash_combine(hash, extent.z);
	} else if (const auto* buffer = std::get_if<BufferDesc>(&desc_)) {
		hash::hash_combine(hash, resolve(buffer->size, _sizes.countOf(buffer->size, target_)));
	}
	const auto key = std::tuple { String { name_ }, scope_, hash };
	if (const auto found = _entries.find(key); found != _entries.end()) {
		return found->second.get();
	}

	// Same name and scope under another description: replaced, not kept beside.
	std::erase_if(_entries, [&](auto& item_) {
		if (std::get<0>(item_.first) == std::get<0>(key) && std::get<1>(item_.first) == scope_) {
			// a device-scoped resource is shared, so the caller frees it once every target's frames are done with it
			if (scope_ == deviceScope) {
				_replaced.push_back(std::move(item_.second));
			} else {
				drop(*item_.second);
			}
			return true;
		}
		return false;
	});

	const auto need = _sizes.of(desc_, target_);
	if (need.size == 0uLL) {
		return nullptr;
	}
	auto block = _pool.acquireBlock(need.size, need.alignment, need.memoryTypeBits);
	if (not block.has_value()) {
		return nullptr;
	}

	const u64 bindOffset = block->block.offset;
	DeviceResource resource {};
	try {
		resource = _sizes.create(desc_, target_);
		if (resource.image) {
			_device->vkDevice().bindImageMemory(resource.image, block->block.memory, bindOffset);
		} else if (resource.buffer) {
			_device->vkDevice().bindBufferMemory(resource.buffer, block->block.memory, bindOffset);
		}
	} catch (...) {
		_sizes.destroy(resource);
		_pool.release(*block);
		throw;
	}

	auto& created = _entries.emplace(key, make_uptr<PersistentResource>(_serial++, resource, *block)).first->second;
	created->boundOffset = bindOffset;
	++_live;
	return created.get();
}

void PersistentStore::releaseTarget(const u64 targetKey_) {
	concurrent::SpinLock guard { _lock };
	const std::array scopes { targetScope(targetKey_), historyScope(targetKey_, 0uLL), historyScope(targetKey_, 1uLL) };
	std::erase_if(_entries, [&](auto& item_) {
		if (std::ranges::contains(scopes, std::get<1>(item_.first))) {
			drop(*item_.second);
			return true;
		}
		return false;
	});
}

void PersistentStore::markWritten(const ptr<const PersistentResource> resource_) {
	concurrent::SpinLock guard { _lock };
	for (auto& [key, entry] : _entries) {
		if (entry.get() == resource_) {
			entry->written = true;
			return;
		}
	}
}

PersistentStore::History PersistentStore::history(
	const StringView name_,
	const u64 targetKey_,
	ref<const ResourceDesc> desc_,
	ref<const TargetExtent> target_,
	const u64 frame_
) {
	concurrent::SpinLock guard { _lock };
	const auto scopeOf = [&](const u64 slot_) { return historyScope(targetKey_, slot_); };
	const auto write = slot(name_, scopeOf(frame_ & 1uLL), desc_, target_);
	const auto read = slot(name_, scopeOf((frame_ + 1uLL) & 1uLL), desc_, target_);
	const bool valid = read != nullptr && read->written;
	return History { write, read, valid };
}
