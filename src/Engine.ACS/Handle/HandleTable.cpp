#include "HandleTable.hpp"

#include <Engine.ACS/Actor/Actor.hpp>
#include <Engine.Common/__macro.hpp>

import Engine.Asserts;
import Engine.Common;
import Engine.Logging;

using namespace hg::engine::acs;
using namespace hg;

namespace {
	std::mutex registryMtx {};
	std::bitset<1uLL << Location::domainBits> registry {};
}

DomainId engine::acs::acquireDomain() {
	const auto guard = std::scoped_lock { registryMtx };
	for (size_t id = 1uLL; id < registry.size(); ++id) {
		if (not registry.test(id)) {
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
	_domain(static_cast<DomainId>(static_cast<u32>(domain_) & Location::domainMask)) {}

DomainId HandleTable::domain() const noexcept {
	return _domain;
}

Handle HandleTable::acquire(const ptr<Actor> address_, const Uid uid_) {
	::hg::assertd(uid_ != invalidUid);

	u32 index;
	if (not _free.empty()) {
		index = _free.back();
		_free.pop_back();
	} else {
		// The slot value slotMask is reserved as "no slot" and is never issued.
		if (_size >= Location::slotMask) {
			IM_CORE_ERROR("Handle table of domain is full.");
			::hg::assertd(false);
			return Handle {};
		}

		index = _size++;
		if (index / pageSize >= _pages.size()) {
			_pages.emplace_back(std::make_unique<Page>());
		}
	}

	auto& entry = _pages[index / pageSize]->entries[index % pageSize];
	entry.address = address_;
	entry.uid = uid_;
	return Handle::make(uid_, Location::make(_domain, SlotIndex { index }));
}

ptr<Actor> HandleTable::resolve(const Handle handle_) const noexcept {
	const auto* const entry = find(handle_);
	return entry != nullptr ? std::launder(entry->address) : nullptr;
}

void HandleTable::rebind(const Handle handle_, const ptr<Actor> address_) {
	if (auto* const entry = find(handle_); entry != nullptr) {
		entry->address = address_;
	}
}

void HandleTable::release(const Handle handle_) {
	auto* const entry = find(handle_);
	if (entry == nullptr) {
		return;
	}
	*entry = Entry {};
	_free.emplace_back(static_cast<u32>(handle_.slot()));
}

void HandleTable::releaseAll() {
	_free.clear();
	for (u32 index = 0u; index < _size; ++index) {
		_pages[index / pageSize]->entries[index % pageSize] = Entry {};
		_free.emplace_back(index);
	}
}

void HandleTable::forEachLive(const FnRef<void(Handle, ptr<Actor>)> fn_) const {
	for (u32 index = 0u; index < _size; ++index) {
		const auto& entry = _pages[index / pageSize]->entries[index % pageSize];
		if (entry.uid != invalidUid) {
			fn_(Handle::make(entry.uid, Location::make(_domain, SlotIndex { index })), std::launder(entry.address));
		}
	}
}

u32 HandleTable::liveCount() const noexcept {
	return _size - static_cast<u32>(_free.size());
}

HandleTable::Entry* HandleTable::find(const Handle handle_) const noexcept {
	const auto index = static_cast<u32>(handle_.slot());
	if (handle_.domain() != _domain || index >= _size) {
		return nullptr;
	}
	auto* const entry = &_pages[index / pageSize]->entries[index % pageSize];
	return (entry->uid != invalidUid && entry->uid == handle_.uid()) ? entry : nullptr;
}
