#include "HandleTable.hpp"

import Engine.Common;

using namespace hg::engine::acs;
using namespace hg;

namespace {
	std::mutex registryMtx {};
	std::bitset<1uLL << Handle::domainBits> registry {};

	// Highest generation ever handed out per domain id; a reused id seeds new tables above it.
	std::atomic<u32> highWater[1uLL << Handle::domainBits] {};

	void raiseHighWater(const DomainId domain_, const u32 generation_) noexcept {
		auto& mark = highWater[static_cast<size_t>(domain_) & Handle::domainMask];
		auto seen = mark.load(std::memory_order_relaxed);
		while (seen < generation_ && not mark.compare_exchange_weak(seen, generation_, std::memory_order_relaxed)) {}
	}
}

DomainId engine::acs::acquireDomain() {
	const auto guard = std::scoped_lock { registryMtx };
	for (size_t id = 1uLL; id < registry.size(); ++id) {
		// A saturated id would seed every new table at the mask, making each index single-use, so it is never reissued.
		if (not registry.test(id) && highWater[id].load(std::memory_order_relaxed) < Handle::generationMask) {
			registry.set(id);
			return static_cast<DomainId>(id);
		}
	}
	return volatileDomain;
}

void engine::acs::releaseDomain(const DomainId domain_) {
	if (domain_ == volatileDomain) {
		return;
	}
	const auto guard = std::scoped_lock { registryMtx };
	registry.reset(static_cast<size_t>(domain_));
}

HandleTable::HandleTable(const DomainId domain_) :
	_domain(static_cast<DomainId>(static_cast<u64>(domain_) & Handle::domainMask)),
	// Clamped, not wrapped: a seed past the mask would restart at 0 and alias handles of the previous table.
	_seed(
		static_cast<u32>(
			std::min<u64>(highWater[static_cast<size_t>(_domain)].load(std::memory_order_relaxed) + 1uLL, Handle::generationMask)
		)
	) {}

DomainId HandleTable::domain() const noexcept {
	return _domain;
}

Handle HandleTable::acquire(const ptr<void> address_) {
	u32 index;
	if (not _free.empty()) {
		index = _free.back();
		_free.pop_back();
	} else {
		index = _size++;
		if (index / pageSize >= _pages.size()) {
			auto page = std::make_unique<Page>();
			for (auto& seeded : page->entries) {
				seeded.generation = _seed;
			}
			_pages.emplace_back(::hg::move(page));
		}
	}

	auto& entry = _pages[index / pageSize]->entries[index % pageSize];
	entry.address = address_;
	entry.live = true;
	raiseHighWater(_domain, entry.generation);
	return Handle::make(_domain, HandleGeneration { entry.generation }, SlotIndex { index });
}

void* HandleTable::resolve(const Handle handle_) const noexcept {
	const auto* const entry = find(handle_);
	return (entry != nullptr && entry->generation == handle_.generation()) ? entry->address : nullptr;
}

void HandleTable::rebind(const Handle handle_, const ptr<void> address_) {
	auto* const entry = find(handle_);
	if (entry != nullptr && entry->generation == handle_.generation()) {
		entry->address = address_;
	}
}

void HandleTable::release(const Handle handle_) {
	auto* const entry = find(handle_);
	if (entry == nullptr || entry->generation != handle_.generation()) {
		return;
	}
	if (retireOrBump(*entry)) {
		_free.emplace_back(handle_.slot());
	}
}

void HandleTable::releaseAll() {
	_free.clear();
	for (u32 index = 0u; index < _size; ++index) {
		auto& entry = _pages[index / pageSize]->entries[index % pageSize];
		if (entry.live) {
			std::ignore = retireOrBump(entry);
		}
		if (not entry.retired) {
			_free.emplace_back(index);
		}
	}
}

HandleTable::Entry* HandleTable::find(const Handle handle_) const noexcept {
	if (handle_.domain() != _domain || handle_.slot() >= _size) {
		return nullptr;
	}
	const auto index = handle_.slot();
	auto* const entry = &_pages[index / pageSize]->entries[index % pageSize];
	return entry->live ? entry : nullptr;
}

bool HandleTable::retireOrBump(ref<Entry> entry_) noexcept {
	entry_.address = nullptr;
	entry_.live = false;
	// A wrapped generation would make old handles of this index resolve again, so the index is never reused.
	if (entry_.generation >= Handle::generationMask) {
		entry_.retired = true;
		return false;
	}
	++entry_.generation;
	return true;
}
