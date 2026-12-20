#include "ContactBuffers.hpp"

/**/

import Engine.Asserts;
import Engine.Common;
import Engine.Physics;
import Engine.Scheduler;
import std;

using namespace hg::engine::physics;
using namespace hg::engine::scheduler;
using namespace hg;

template <typename Record_>
ContactBuffers<Record_>::ContactBuffers(const u32 workers_, const u32 cap_) :
	_workers(workers_),
	_cap(cap_),
	_slots(static_cast<std::size_t>(workers_) + 1uz) {
	for (auto& slot : _slots) {
		slot.records.reserve(std::min(cap_, 1024u));
	}
}

template <typename Record_>
ContactBuffers<Record_>::~ContactBuffers() noexcept = default;

template <typename Record_>
void ContactBuffers<Record_>::push(ref<const Record_> record_) noexcept {

	const auto append = [&](ref<Slot> slot_) {

		if (slot_.records.size() >= _cap) {
			++slot_.overflow;
			return;
		}

		// shortcut: slots grow inside the callback until warm (capacity is kept), reserve the cap when it shows in a profile
		slot_.records.push_back(record_);
	};

	// A worker slot has exactly one writer thread, so no lock; the slot is read right here and not kept across a suspend.
	const auto workerSlot = thread::self::workerSlot();
	if (workerSlot < _workers) {
		auto& slot = _slots[workerSlot];
		#if not defined(NDEBUG)
		const auto self = std::this_thread::get_id();
		if (slot.owner == std::thread::id {}) {
			slot.owner = self;
		}
		::hg::assertd(slot.owner == self);
		#endif
		append(slot);
		return;
	}

	// shortcut: manual acquire/release, `withLock` has no guard for UnfairSpinLock (mutex_lock is not specialised), drop when one exists
	_extraLock.acquire();
	append(_slots[_workers]);
	_extraLock.release();
}

template <typename Record_>
u64 ContactBuffers<Record_>::drain(ref<Vector<Record_>> out_) {

	auto overflow = 0uLL;
	for (auto& slot : _slots) {
		out_.insert(out_.end(), slot.records.begin(), slot.records.end());
		slot.records.clear();
		overflow += slot.overflow;
		slot.overflow = 0uLL;
	}
	return overflow;
}

template <typename Record_>
u32 ContactBuffers<Record_>::cap() const noexcept {
	return _cap;
}

template class hg::engine::physics::ContactBuffers<ContactRecord>;

template class hg::engine::physics::ContactBuffers<ActivationRecord>;
