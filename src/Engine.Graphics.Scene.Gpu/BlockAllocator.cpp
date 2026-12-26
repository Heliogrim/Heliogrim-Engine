module;
#include <Engine.Common/__macro.hpp>

module Engine.Graphics.Scene.Gpu;

import Engine.Asserts;
import Engine.Async;
import Engine.Common;
import Engine.Logging;
import std;

using namespace hg::engine::graphics::scene;
using namespace hg;

namespace {
	constexpr u32 maxBlockSize = 256u;

	struct Block {
		u32 first = {};
		u32 capacity = {};

		math::ivec3 cell = {};
		bool isStatic = {};
		bool isDynamic = {};

		// The group is freed, only escaped members are left.
		bool orphaned = {};
		std::bitset<maxBlockSize> live = {};
		std::bitset<maxBlockSize> escaped = {};
		// Dynamic pool only: live or not yet retired.
		std::bitset<maxBlockSize> used = {};
	};

	struct Group {
		Vector<u32> blocks;
		u32 generation = 0;
		bool live = false;
	};

	void insertSorted(ref<Vector<u32>> list_, const u32 value_);

	[[nodiscard]] u32 coveredCount(ref<const Block> block_);
}

struct BlockAllocator::State {
	mutable concurrent::SpinMutex mtx;

	// Sorted, immutable after construction.
	Vector<u32> classes;
	u32 maxInstances = 0;

	Vector<Block> blocks;
	// Per class, min-heap.
	Vector<Vector<u32>> freeBlocks;
	Vector<u32> open;
	Vector<u32> generations;

	Vector<Group> groups;
	Vector<u32> freeGroups;

	AllocatorStats stats;
	bool dynamicRefusalLogged = false;

	[[nodiscard]] u32 classOf(const u32 size_) const;

	// The lowest free block of the class, else a new one. The caller has checked the maximum.
	[[nodiscard]] u32 acquireBlock(const u32 class_);

	void releaseBlock(const u32 block_);

	[[nodiscard]] InstanceId occupy(const u32 block_, const u32 slot_);

	[[nodiscard]] u32 blockIndexOf(const u32 slot_) const;

	[[nodiscard]] ptr<Block> find(const InstanceId id_);
};

BlockAllocator::BlockAllocator(Arc<RetireQueue> queue_, ref<const BlockAllocatorDesc> desc_) :
	_state(make_sptr<State>()),
	_queue(std::move(queue_)) {

	_state->classes = desc_.blockClasses;
	std::ranges::sort(_state->classes);
	::hg::assertrt(not _state->classes.empty());
	::hg::assertrt(_state->classes.front() > 0u && _state->classes.back() <= maxBlockSize);

	_state->freeBlocks.resize(_state->classes.size());
	_state->maxInstances = desc_.maxInstances;
}

Opt<InstanceId> BlockAllocator::allocateDynamic() {

	auto logRefusal = false;
	const auto id = withLock(
		_state->mtx,
		[&]() -> Opt<InstanceId> {
			auto& state = *_state;
			if (state.open.empty()) {
				const auto largest = static_cast<u32>(state.classes.size() - 1uz);
				const auto capacity = state.classes[largest];
				if (state.freeBlocks[largest].empty() &&
					capacity > state.maxInstances - state.generations.size()) {
					++state.stats.refused;
					logRefusal = not std::exchange(state.dynamicRefusalLogged, true);
					return None;
				}

				const auto index = state.acquireBlock(largest);
				state.blocks[index].isDynamic = true;
				state.open.push_back(index);
			}

			const auto index = state.open.front();
			auto& block = state.blocks[index];
			auto slot = 0u;
			while (block.used.test(slot)) {
				++slot;
			}

			block.used.set(slot);
			if (block.used.count() == block.capacity) {
				state.open.erase(state.open.begin());
			}

			return SomeVal<InstanceId>(state.occupy(index, slot));
		}
	);

	if (logRefusal) {
		IM_CORE_ERRORF("Instance allocation failed: the maximum of {} instances is reached.", _state->maxInstances);
	}

	return id;
}

Opt<GroupId> BlockAllocator::allocateGroup(
	const math::ivec3 cell_,
	const bool isStatic_,
	const std::span<const math::fvec3> centres_,
	const std::span<InstanceId> ids_
) {

	::hg::assertrt(ids_.size() == centres_.size());

	const auto order = mortonOrder(centres_);

	const auto id = withLock(
		_state->mtx,
		[&]() -> Opt<GroupId> {
			auto& state = *_state;
			const auto largest = state.classes.back();

			auto wanted = Vector<u32> {};
			auto demand = Vector<u64>(state.classes.size(), 0uLL);
			for (auto rest = ids_.size(); rest > 0uz;) {
				const auto size = static_cast<u32>(std::min<size_t>(rest, largest));
				const auto cls = state.classOf(size);
				wanted.push_back(cls);
				++demand[cls];
				rest -= size;
			}

			auto fresh = 0uLL;
			for (auto cls = 0uz; cls < demand.size(); ++cls) {
				const auto reusable = static_cast<u64>(state.freeBlocks[cls].size());
				fresh += (demand[cls] - std::min(demand[cls], reusable)) * state.classes[cls];
			}

			if (fresh > state.maxInstances - state.generations.size()) {
				++state.stats.refused;
				return None;
			}

			auto groupIndex = static_cast<u32>(state.groups.size());
			if (state.freeGroups.empty()) {
				state.groups.emplace_back();

			} else {
				groupIndex = state.freeGroups.back();
				state.freeGroups.pop_back();
			}

			auto& group = state.groups[groupIndex];
			group.live = true;

			auto next = 0uz;
			for (const auto cls : wanted) {
				const auto index = state.acquireBlock(cls);
				auto& block = state.blocks[index];
				block.cell = cell_;
				block.isStatic = isStatic_;
				group.blocks.push_back(index);

				for (auto slot = 0u; slot < block.capacity && next < ids_.size(); ++slot, ++next) {
					ids_[order[next]] = state.occupy(index, slot);
				}
			}

			return SomeVal<GroupId>(GroupId { groupIndex, group.generation });
		}
	);

	if (not id.has_value()) {
		IM_CORE_ERRORF(
			"Group allocation of {} instances failed: the maximum of {} instances is reached.",
			ids_.size(),
			_state->maxInstances
		);
	}

	return id;
}

void BlockAllocator::free(const InstanceId id_) {

	auto release = RetireQueue::item_type {};
	withLock(
		_state->mtx,
		[&]() {
			const auto block = _state->find(id_);
			if (block == nullptr) {
				::hg::assertd(false);
				return;
			}

			const auto index = _state->blockIndexOf(id_.index);
			const auto slot = id_.index - block->first;

			++_state->generations[id_.index];
			block->live.reset(slot);
			block->escaped.reset(slot);
			--_state->stats.instanceCount;

			// Decided now: a later free of another member must not release the block a second time.
			const auto releasesBlock = block->orphaned && block->live.none();
			if (releasesBlock) {
				--_state->stats.blockCount;
			}

			release = [state = _state, index, slot, releasesBlock]() {
				withLock(
					state->mtx,
					[&]() {
						auto& freed = state->blocks[index];
						if (freed.isDynamic) {
							freed.used.reset(slot);
							insertSorted(state->open, index);

						} else if (releasesBlock) {
							state->releaseBlock(index);
						}
					}
				);
			};
		}
	);

	if (release) {
		_queue->defer(std::move(release));
	}
}

void BlockAllocator::freeGroup(const GroupId id_) {

	auto release = RetireQueue::item_type {};
	withLock(
		_state->mtx,
		[&]() {
			if (id_.index >= _state->groups.size() || not _state->groups[id_.index].live ||
				_state->groups[id_.index].generation != id_.generation) {
				::hg::assertd(false);
				return;
			}

			auto& group = _state->groups[id_.index];
			auto emptied = Vector<u32> {};
			for (const auto index : group.blocks) {
				auto& block = _state->blocks[index];
				block.orphaned = true;

				for (auto slot = 0u; slot < block.capacity; ++slot) {
					if (block.live.test(slot) && not block.escaped.test(slot)) {
						block.live.reset(slot);
						++_state->generations[block.first + slot];
						--_state->stats.instanceCount;
					}
				}

				if (block.live.none()) {
					emptied.push_back(index);
					--_state->stats.blockCount;
				}
			}

			group.blocks.clear();
			group.live = false;
			++group.generation;
			_state->freeGroups.push_back(id_.index);

			release = [state = _state, done = std::move(emptied)]() {
				withLock(
					state->mtx,
					[&]() {
						for (const auto index : done) {
							state->releaseBlock(index);
						}
					}
				);
			};
		}
	);

	if (release) {
		_queue->defer(std::move(release));
	}
}

void BlockAllocator::markEscaped(const InstanceId id_) {
	withLock(
		_state->mtx,
		[&]() {
			const auto block = _state->find(id_);
			if (block == nullptr) {
				::hg::assertd(false);
				return;
			}

			block->escaped.set(id_.index - block->first);
		}
	);
}

Opt<BlockInfo> BlockAllocator::blockOf(const InstanceId id_) const {
	return withLock(
		_state->mtx,
		[&]() -> Opt<BlockInfo> {
			if (id_.index >= _state->generations.size()) {
				return None;
			}

			const auto index = _state->blockIndexOf(id_.index);
			const auto& block = _state->blocks[index];
			return SomeVal<BlockInfo>(
				BlockInfo { index, block.first, coveredCount(block), block.cell, block.isStatic, block.isDynamic }
			);
		}
	);
}

AllocatorStats BlockAllocator::stats() const {
	return withLock(_state->mtx, [&]() { return _state->stats; });
}

u32 BlockAllocator::State::classOf(const u32 size_) const {
	return static_cast<u32>(std::ranges::lower_bound(classes, size_) - classes.begin());
}

u32 BlockAllocator::State::acquireBlock(const u32 class_) {

	auto index = static_cast<u32>(blocks.size());
	if (freeBlocks[class_].empty()) {
		const auto first = static_cast<u32>(generations.size());
		blocks.push_back(Block { .first = first, .capacity = classes[class_] });
		generations.resize(first + classes[class_], 0u);
		stats.blockHighWater = static_cast<u32>(blocks.size());

	} else {
		auto& free = freeBlocks[class_];
		std::ranges::pop_heap(free, std::ranges::greater {});
		index = free.back();
		free.pop_back();
	}

	++stats.blockCount;
	return index;
}

void BlockAllocator::State::releaseBlock(const u32 block_) {
	// shortcut: a freed block serves its own class only (no splitting or merging, dynamic blocks stay in
	// their pool), revisit when fragmentation shows in the stats.
	auto& block = blocks[block_];
	// Drops every owner field, the next owner may be the other pool.
	block = Block { .first = block.first, .capacity = block.capacity };

	auto& free = freeBlocks[classOf(block.capacity)];
	free.push_back(block_);
	std::ranges::push_heap(free, std::ranges::greater {});
}

InstanceId BlockAllocator::State::occupy(const u32 block_, const u32 slot_) {
	auto& block = blocks[block_];
	const auto index = block.first + slot_;

	block.live.set(slot_);
	++stats.instanceCount;
	stats.instanceHighWater = std::max(stats.instanceHighWater, index + 1u);
	return InstanceId { index, generations[index] };
}

u32 BlockAllocator::State::blockIndexOf(const u32 slot_) const {
	const auto next = std::ranges::upper_bound(blocks, slot_, {}, &Block::first);
	return static_cast<u32>(next - blocks.begin()) - 1u;
}

ptr<Block> BlockAllocator::State::find(const InstanceId id_) {
	if (id_.index >= generations.size() || generations[id_.index] != id_.generation) {
		return nullptr;
	}

	auto& block = blocks[blockIndexOf(id_.index)];
	return block.live.test(id_.index - block.first) ? std::addressof(block) : nullptr;
}

/**/

namespace {
	void insertSorted(ref<Vector<u32>> list_, const u32 value_) {
		const auto at = std::ranges::lower_bound(list_, value_);
		if (at == list_.end() || *at != value_) {
			list_.insert(at, value_);
		}
	}

	u32 coveredCount(ref<const Block> block_) {
		auto count = block_.capacity;
		while (count > 0u && not block_.live.test(count - 1u)) {
			--count;
		}

		return count;
	}
}
