module;
#include <Engine.Common/__macro.hpp>

module Engine.Graphics.Scene.Gpu;

import Engine.Asserts;
import Engine.Async;
import Engine.Common;
import Engine.Graphics;
import Engine.Logging;
import glm;
import std;

using namespace hg::engine::graphics::scene;
using namespace hg::engine::graphics;
using namespace hg;

namespace {
	constexpr auto minBlockSize = 32u;
	constexpr auto maxBlockSize = 256u;
	static_assert(BlockAllocatorDesc {}.blockClasses.front() == minBlockSize);
	static_assert(BlockAllocatorDesc {}.blockClasses.back() == maxBlockSize);

	constexpr auto cullClassCapacity = 256u;

	[[nodiscard]] constexpr u32 at(const SceneTable table_);

	[[nodiscard]] InstanceBlock blockRecord(ref<const BlockInfo> info_);

	[[nodiscard]] std::array<TableShape, sceneTableCount> shapesOf(ref<const GpuSceneBudget> budget_);
}

struct GpuSceneTables::State {
	struct Slot {
		u32 generation = 0u;
		bool live = false;
		Opt<u32> escaped;
	};

	struct Group {
		u32 generation = 0u;
		bool live = false;
		Vector<InstanceId> members;
	};

	State(Arc<RetireQueue> queue_, sptr<Device> device_, ref<const GpuSceneBudget> budget_) :
		queue(queue_),
		device(std::move(device_)),
		budget(budget_),
		allocator(std::move(queue_), BlockAllocatorDesc { .maxInstances = budget_.maximumInstances }) {
		counts.grow(1u);
		cullClasses.grow(cullClassCapacity);
	}

	Arc<RetireQueue> queue;
	sptr<Device> device;
	GpuSceneBudget budget;
	BlockAllocator allocator;

	// Guards everything below up to the buffers; taken before the allocator's and a mirror's lock.
	concurrent::SpinMutex mtx {};

	Vector<Slot> slots;
	Vector<Group> groups;
	Vector<u32> escaped;
	u32 escapedHighWater = 0u;
	std::bitset<cullClassCapacity> cullSet;
	u32 cullHighWater = 0u;

	TableMirror<InstanceTransform> transforms;
	TableMirror<InstanceRefs> refs;
	TableMirror<InstanceBlock> blocks;
	TableMirror<u32> escapedList;
	TableMirror<SceneCounts> counts;
	TableMirror<CullClass> cullClasses;

	// Frame only.
	std::array<TableBuffer, sceneTableCount> buffers;
	bool taken = false;

	[[nodiscard]] ptr<Slot> find(const InstanceId id_) {
		if (id_.index >= slots.size() || not slots[id_.index].live || slots[id_.index].generation != id_.generation) {
			return nullptr;
		}

		return &slots[id_.index];
	}

	void add(const InstanceId id_) {
		if (id_.index >= slots.size()) {
			slots.resize(id_.index + 1uz);
		}
		slots[id_.index] = { .generation = id_.generation, .live = true, .escaped = None };
		transforms.grow(id_.index + 1u);
		refs.grow(id_.index + 1u);
	}

	void writeBlocks(const std::span<const InstanceId> ids_) {
		auto info = Opt<BlockInfo> {};
		for (const auto id : ids_) {
			if (info.has_value() && id.index - info->first < info->count) {
				continue;
			}

			if ((info = allocator.blockOf(id))) {
				blocks.grow(info->block + 1u);
				blocks.write(info->block, blockRecord(*info));
			}
		}
	}

	void remove(const InstanceId id_) {
		auto& slot = slots[id_.index];
		slot.live = false;

		if (slot.escaped.has_value()) {
			const auto position = *slot.escaped;
			const auto moved = escaped.back();
			escaped[position] = moved;
			escaped.pop_back();
			if (position < escaped.size()) {
				slots[moved].escaped = position;
				escapedList.write(position, moved);
			}
			slot.escaped = None;
		}

		refs.write(id_.index, InstanceRefs {});
	}

	/** `id_` names a slot of the block, so it may be freed already. */
	void updateBlock(const u32 block_, const InstanceId id_) {
		const auto info = allocator.blockOf(id_);
		blocks.write(block_, info ? blockRecord(*info) : InstanceBlock {});
	}

	void updateCounts() {
		const auto stats = allocator.stats();
		// The allocator runs ahead of this lock, so the published counts may name slots not yet recorded.
		transforms.grow(stats.instanceHighWater);
		refs.grow(stats.instanceHighWater);
		blocks.grow(stats.blockHighWater);
		counts.write(
			0u,
			SceneCounts {
				.instanceCount = stats.instanceCount,
				.instanceHighWater = stats.instanceHighWater,
				.blockCount = stats.blockCount,
				.blockHighWater = stats.blockHighWater,
				.escapedCount = static_cast<u32>(escaped.size()),
				.escapedHighWater = escapedHighWater,
				.cullClassCount = static_cast<u32>(cullSet.count()),
				.cullClassHighWater = cullHighWater
			}
		);
	}
};

GpuSceneTables::GpuSceneTables(Arc<RetireQueue> queue_, sptr<Device> device_, ref<const GpuSceneBudget> budget_) :
	_state(make_uptr<State>(std::move(queue_), std::move(device_), budget_)) {}

GpuSceneTables::~GpuSceneTables() = default;

Opt<InstanceId> GpuSceneTables::allocateDynamic() {
	auto& state = *_state;
	const auto id = state.allocator.allocateDynamic();
	if (id.has_value()) {
		withLock(
			state.mtx,
			[&] {
				state.add(*id);
				state.writeBlocks({ &*id, 1uz });
				state.updateCounts();
			}
		);
	}

	return id;
}

Opt<GroupId> GpuSceneTables::allocateGroup(
	const math::ivec3 cell_,
	const bool isStatic_,
	const std::span<const math::fvec3> centres_,
	const std::span<InstanceId> ids_
) {
	auto& state = *_state;
	const auto group = state.allocator.allocateGroup(cell_, isStatic_, centres_, ids_);
	if (group.has_value()) {
		withLock(
			state.mtx,
			[&] {
				if (group->index >= state.groups.size()) {
					state.groups.resize(group->index + 1uz);
				}
				auto& entry = state.groups[group->index];
				entry.generation = group->generation;
				entry.live = true;
				entry.members.assign(ids_.begin(), ids_.end());

				for (const auto id : ids_) {
					state.add(id);
				}
				state.writeBlocks(ids_);
				state.updateCounts();
			}
		);
	}

	return group;
}

void GpuSceneTables::free(const InstanceId id_) {
	auto& state = *_state;
	auto block = Opt<u32> {};
	const auto removed = withLock(
		state.mtx,
		[&] {
			if (state.find(id_) == nullptr) {
				return false;
			}

			if (const auto info = state.allocator.blockOf(id_)) {
				block = info->block;
			}

			state.remove(id_);
			return true;
		}
	);

	if (not removed) {
		::hg::assertd(false);
		return;
	}

	state.allocator.free(id_);
	withLock(
		state.mtx,
		[&] {
			if (block.has_value()) {
				state.updateBlock(*block, id_);
			}
			state.updateCounts();
		}
	);
}

void GpuSceneTables::freeGroup(const GroupId id_) {
	auto& state = *_state;
	auto touched = Vector<std::pair<u32, InstanceId>> {};
	const auto removed = withLock(
		state.mtx,
		[&] {
			if (id_.index >= state.groups.size()) {
				return false;
			}

			auto& group = state.groups[id_.index];
			if (not group.live || group.generation != id_.generation) {
				return false;
			}

			group.live = false;

			auto info = Opt<BlockInfo> {};
			for (const auto member : group.members) {
				if (not info.has_value() || member.index - info->first >= info->count) {
					if ((info = state.allocator.blockOf(member))) {
						touched.emplace_back(info->block, member);
					}
				}

				const auto* const slot = state.find(member);
				if (slot != nullptr && not slot->escaped.has_value()) {
					state.remove(member);
				}
			}

			group.members.clear();
			return true;
		}
	);

	if (not removed) {
		::hg::assertd(false);
		return;
	}

	state.allocator.freeGroup(id_);
	withLock(
		state.mtx,
		[&] {
			const auto blockOfEntry = &std::pair<u32, InstanceId>::first;
			std::ranges::sort(touched, {}, blockOfEntry);
			const auto duplicates = std::ranges::unique(touched, {}, blockOfEntry);
			touched.erase(duplicates.begin(), duplicates.end());

			for (const auto& [block, member] : touched) {
				state.updateBlock(block, member);
			}
			state.updateCounts();
		}
	);
}

void GpuSceneTables::markEscaped(const InstanceId id_) {
	auto& state = *_state;
	const auto live = withLock(
		state.mtx,
		[&] {
			auto* const slot = state.find(id_);
			if (slot == nullptr) {
				return false;
			}

			if (slot->escaped.has_value()) {
				return true;
			}

			state.allocator.markEscaped(id_);

			const auto position = static_cast<u32>(state.escaped.size());
			slot->escaped = position;
			state.escaped.push_back(id_.index);
			state.escapedHighWater = std::max(state.escapedHighWater, position + 1u);
			state.escapedList.grow(position + 1u);
			state.escapedList.write(position, id_.index);

			auto refs = state.refs.read(id_.index);
			refs.flags |= static_cast<u32>(InstanceFlag::eEscaped);
			state.refs.write(id_.index, refs);

			state.updateCounts();
			return true;
		}
	);

	if (not live) {
		::hg::assertd(false);
	}
}

void GpuSceneTables::write(const InstanceId id_, ref<const InstanceTransform> transform_, ref<const InstanceRefs> refs_) {
	auto& state = *_state;
	const auto written = withLock(
		state.mtx,
		[&] {
			const auto* const slot = state.find(id_);
			if (slot == nullptr) {
				return false;
			}

			auto refs = refs_;
			if (slot->escaped.has_value()) {
				refs.flags |= static_cast<u32>(InstanceFlag::eEscaped);
			}

			state.transforms.write(id_.index, transform_);
			state.refs.write(id_.index, refs);
			return true;
		}
	);

	if (not written) {
		::hg::assertd(false);
	}
}

bool GpuSceneTables::setCullClass(const u32 index_, ref<const CullClass> class_) {
	if (index_ == 0u || index_ >= cullClassCapacity) {
		IM_CORE_ERRORF("Rejected the cull class {}: the valid range is [1, {}]", index_, cullClassCapacity - 1u);
		return false;
	}

	auto& state = *_state;
	withLock(
		state.mtx,
		[&] {
			state.cullClasses.write(index_, class_);
			state.cullSet.set(index_);
			state.cullHighWater = std::max(state.cullHighWater, index_ + 1u);
			state.updateCounts();
		}
	);

	return true;
}

TableUploads GpuSceneTables::takeUploads() {
	auto& state = *_state;
	::hg::assertrt(not state.taken);
	auto uploads = TableUploads(sceneTableCount);
	auto required = std::array<u64, sceneTableCount> {};
	state.taken = true;

	// A throw after the marks are drained gives them and the flag back.
	try {
		withLock(
			state.mtx,
			[&] {
				const auto instances = static_cast<u64>(state.transforms.size());
				required[at(SceneTable::eInstanceTransform)] = instances;
				required[at(SceneTable::eInstancePrevious)] = instances;
				required[at(SceneTable::eInstanceStamps)] = instances;
				required[at(SceneTable::eInstanceRefs)] = instances;
				required[at(SceneTable::eInstanceBlocks)] = state.blocks.size();
				// The list shrinks, but its mirror can still hold dirty runs past the live end.
				required[at(SceneTable::eEscapedInstances)] = state.escapedList.size();
				required[at(SceneTable::eSceneCounts)] = 1uLL;
				required[at(SceneTable::eCullClasses)] = cullClassCapacity;

				takeRunsInto(uploads[at(SceneTable::eInstanceTransform)], state.transforms);
				takeRunsInto(uploads[at(SceneTable::eInstanceRefs)], state.refs);
				takeRunsInto(uploads[at(SceneTable::eInstanceBlocks)], state.blocks);
				takeRunsInto(uploads[at(SceneTable::eEscapedInstances)], state.escapedList);
				takeRunsInto(uploads[at(SceneTable::eSceneCounts)], state.counts);
				takeRunsInto(uploads[at(SceneTable::eCullClasses)], state.cullClasses);
			}
		);

		const auto shapes = shapesOf(state.budget);
		for (auto i = 0uz; i < sceneTableCount; ++i) {
			state.buffers[i].reserve(state.device, required[i], shapes[i]);
			state.buffers[i].describe(uploads[i]);
		}
	} catch (...) {
		requeue(std::move(uploads));
		throw;
	}

	return uploads;
}

void GpuSceneTables::accept(mref<TableUploads> uploads_) {
	auto& state = *_state;
	::hg::assertrt(state.taken);
	state.taken = false;

	for (auto& buffer : state.buffers) {
		buffer.accept(*state.queue);
	}
	uploads_.clear();
}

void GpuSceneTables::requeue(mref<TableUploads> uploads_) {
	auto& state = *_state;
	::hg::assertrt(state.taken && uploads_.size() == sceneTableCount);
	state.taken = false;

	requeueRuns(state.transforms, uploads_[at(SceneTable::eInstanceTransform)]);
	requeueRuns(state.refs, uploads_[at(SceneTable::eInstanceRefs)]);
	requeueRuns(state.blocks, uploads_[at(SceneTable::eInstanceBlocks)]);
	requeueRuns(state.escapedList, uploads_[at(SceneTable::eEscapedInstances)]);
	requeueRuns(state.counts, uploads_[at(SceneTable::eSceneCounts)]);
	requeueRuns(state.cullClasses, uploads_[at(SceneTable::eCullClasses)]);
	uploads_.clear();
}

u64 GpuSceneTables::generation(const SceneTable table_) const {
	return _state->buffers[at(table_)].generation();
}

AllocatorStats GpuSceneTables::stats() const {
	return _state->allocator.stats();
}

/**/

namespace {
	constexpr u32 at(const SceneTable table_) {
		return static_cast<u32>(table_);
	}

	InstanceBlock blockRecord(ref<const BlockInfo> info_) {
		auto flags = 0u;
		if (info_.isDynamic) {
			flags = static_cast<u32>(BlockFlag::eNoBlockCull);
		} else if (info_.isStatic) {
			flags = static_cast<u32>(BlockFlag::eStatic);
		}

		return InstanceBlock {
			.cell = info_.cell,
			.first = info_.first,
			.count = packCount(info_.count, 0.F),
			.flags = flags
		};
	}

	std::array<TableShape, sceneTableCount> shapesOf(ref<const GpuSceneBudget> budget_) {
		const auto initial = std::max<u64>(budget_.initialInstances, 1uLL);
		const auto instances = [&](const StringView name_, const u64 stride_) {
			return TableShape {
				.name = name_,
				.stride = stride_,
				.initial = initial,
				.maximum = budget_.maximumInstances,
				.step = maxBlockSize,
				.factor = budget_.growthFactor
			};
		};

		auto shapes = std::array<TableShape, sceneTableCount> {};
		shapes[at(SceneTable::eInstanceTransform)] = instances("instance transforms", sizeof(InstanceTransform));
		shapes[at(SceneTable::eInstancePrevious)] = instances("previous instance transforms", sizeof(InstancePrevious));
		shapes[at(SceneTable::eInstanceStamps)] = instances("instance stamps", sizeof(u32));
		shapes[at(SceneTable::eInstanceRefs)] = instances("instance refs", sizeof(InstanceRefs));
		shapes[at(SceneTable::eInstanceBlocks)] = TableShape {
			.name = "instance blocks",
			.stride = sizeof(InstanceBlock),
			.initial = std::max<u64>(initial / minBlockSize, 1uLL),
			.factor = budget_.growthFactor
		};
		shapes[at(SceneTable::eEscapedInstances)] = TableShape {
			.name = "escaped instances",
			.stride = sizeof(u32),
			.maximum = budget_.maximumInstances,
			.factor = budget_.growthFactor
		};
		shapes[at(SceneTable::eSceneCounts)] = TableShape { .name = "scene counts", .stride = sizeof(SceneCounts) };
		shapes[at(SceneTable::eCullClasses)] =
			TableShape { .name = "scene cull classes", .stride = sizeof(CullClass), .initial = cullClassCapacity };
		return shapes;
	}
}
