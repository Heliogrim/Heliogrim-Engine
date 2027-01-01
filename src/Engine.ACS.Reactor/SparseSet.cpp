module;

module Engine.ACS.Reactor;

import Engine.ACS;
import Engine.Common;

using namespace hg::engine::acs;
using namespace hg;

namespace {
	constexpr auto emptyPosition = ~0u;
}

SparseSet::SparseSet(const DomainId domain_) noexcept :
	_domain(domain_) {}

bool SparseSet::insert(const Handle handle_) {

	if (not validKey(handle_) || slotPosition(handle_) != emptyPosition) {
		return false;
	}

	const auto slot = static_cast<u32>(handle_.slot());
	const auto page = slot / pageSize;
	if (_pages.size() <= page) {
		_pages.resize(page + 1u);
	}
	if (_pages[page] == nullptr) {
		_pages[page] = make_uptr<Page>();
		_pages[page]->positions.fill(emptyPosition);
	}

	_dense.push_back(handle_);
	_pages[page]->positions[slot % pageSize] = static_cast<u32>(_dense.size() - 1u);
	return true;
}

bool SparseSet::erase(const Handle handle_) {

	const auto position = positionOf(handle_);
	if (position == emptyPosition) {
		return false;
	}

	const auto slot = static_cast<u32>(handle_.slot());
	_pages[slot / pageSize]->positions[slot % pageSize] = emptyPosition;

	const auto last = _dense.back();
	const auto lastSlot = static_cast<u32>(last.slot());
	_dense[position] = last;
	_dense.pop_back();
	if (position < _dense.size()) {
		_pages[lastSlot / pageSize]->positions[lastSlot % pageSize] = position;
	}
	return true;
}

void SparseSet::clear() noexcept {
	for (const auto& handle : _dense) {
		const auto slot = static_cast<u32>(handle.slot());
		_pages[slot / pageSize]->positions[slot % pageSize] = emptyPosition;
	}
	_dense.clear();
}

bool SparseSet::contains(const Handle handle_) const noexcept {
	return positionOf(handle_) != emptyPosition;
}

u32 SparseSet::size() const noexcept {
	return static_cast<u32>(_dense.size());
}

std::span<const Handle> SparseSet::dense() const noexcept {
	return _dense;
}

DomainId SparseSet::domain() const noexcept {
	return _domain;
}

bool SparseSet::validKey(const Handle handle_) const noexcept {
	return handle_.uid() != invalidUid && handle_.domain() == _domain && static_cast<u32>(handle_.slot()) < Location::slotMask;
}

u32 SparseSet::positionOf(const Handle handle_) const noexcept {
	const auto position = slotPosition(handle_);
	return position != emptyPosition && _dense[position].uid() == handle_.uid() ? position : emptyPosition;
}

u32 SparseSet::slotPosition(const Handle handle_) const noexcept {

	if (not validKey(handle_)) {
		return emptyPosition;
	}

	const auto slot = static_cast<u32>(handle_.slot());
	const auto page = slot / pageSize;
	if (page >= _pages.size() || _pages[page] == nullptr) {
		return emptyPosition;
	}

	return _pages[page]->positions[slot % pageSize];
}
