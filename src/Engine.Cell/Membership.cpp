module Engine.Cell;

import Engine.ACS;
import Engine.Common;

using namespace hg::engine::cell;
using namespace hg;

void Membership::enter(const engine::acs::Uid uid_, const CellKey key_) {
	_cellOf.insert_or_assign(uid_, key_);
}

void Membership::leave(const engine::acs::Uid uid_) {
	_cellOf.erase(uid_);
}

void Membership::forEachChange(const ChangeFn fn_) {
	_listeners.push_back(fn_);
}

void Membership::move(const nmpt<Actor> actor_, const engine::acs::Uid uid_, const CellKey to_) {
	const auto it = _cellOf.find(uid_);
	::hg::assertrt(it != _cellOf.end());

	const auto from = it->second;
	it->second = to_;
	// By index up to the size at entry: a listener may register another and reallocate the vector.
	const auto count = _listeners.size();
	for (auto i = 0uz; i < count; ++i) {
		_listeners[i](actor_, from, to_);
	}
}

Opt<CellKey> Membership::cellOf(const engine::acs::Uid uid_) const noexcept {
	const auto it = _cellOf.find(uid_);
	if (it == _cellOf.end()) {
		return None;
	}

	return Some(it->second);
}
