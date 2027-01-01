module;

module Engine.ACS.Reactor;

import Engine.ACS;
import Engine.Common;

using namespace hg::engine::acs;
using namespace hg;

DeferredSparseSet::DeferredSparseSet(const DomainId domain_, const u16 shards_) :
	_set(domain_),
	_buffers(shards_) {}

ShardWriter<SetOp> DeferredSparseSet::claim(const u16 shard_) noexcept {
	return _buffers.claim(shard_);
}

u32 DeferredSparseSet::merge() {

	auto ops = Vector<SetOp> {};
	_buffers.drain(
		[&ops](const std::span<const std::span<SetOp>> shards_) {
			for (const auto& shard : shards_) {
				ops.insert(ops.end(), shard.begin(), shard.end());
			}
		}
	);

	std::ranges::sort(
		ops,
		[](const SetOp& l, const SetOp& r) {
			return std::tuple { l.handle.location(), l.handle.uid(), l.order } <
				std::tuple { r.handle.location(), r.handle.uid(), r.order };
		}
	);

	// Keep the last op per (location, uid).
	auto last = Vector<SetOp> {};
	for (u32 i = 0u; i < ops.size(); ++i) {
		const auto next = i + 1u < ops.size() ? ::std::addressof(ops[i + 1u]) : nullptr;
		if (next != nullptr && next->handle == ops[i].handle) {
			assertrt(next->order != ops[i].order || next->insert == ops[i].insert);
			continue;
		}

		last.push_back(ops[i]);
	}

	auto applied = 0u;
	for (const auto& op : last) {
		if (not op.insert && _set.erase(op.handle)) {
			++applied;
		}
	}
	for (const auto& op : last) {
		if (op.insert) {
			if (_set.insert(op.handle)) {
				++applied;

			} else {
				// Already a member is fine; another live uid at the slot is a lost insert.
				assertd(_set.contains(op.handle));
			}
		}
	}
	return applied;
}

ref<const SparseSet> DeferredSparseSet::set() const noexcept {
	return _set;
}
