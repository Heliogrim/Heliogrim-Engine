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

	constexpr auto minDeferrableSpawns = 256uLL;

	auto takeSerial = std::atomic<u32> { 0u };
	auto nextTablesId = std::atomic<u32> { 1u };

	// Gives the drained marks and slot flags of a batch back, without allocating. `sent_` is false for a batch that never left the host.
	void giveBack(auto& state_, ref<const SceneUploads> uploads_, const bool sent_);

	void skipTake(auto& state_, ref<SceneUploads> uploads_);

	// Empty refs records for the slots of the refs regions that the GPU held before the take.
	[[nodiscard]] TableMirror<InstanceRefs>::Runs blankedRefs(auto& state_, ref<const TableUpload> refs_);

	[[nodiscard]] constexpr u32 at(const SceneTable table_);

	[[nodiscard]] InstanceBlock blockRecord(ref<const BlockInfo> info_);

	[[nodiscard]] CullNode escapedNode(const u32 first_, const u32 count_);

	// Grows `bounds_` by the box of the geometry, padded so other rounding on the GPU cannot leave it.
	void extend(ref<BlockBounds> bounds_, ref<const InstanceTransform> transform_, ref<const GeometryEntry> entry_);

	[[nodiscard]] DrawCounts drawsOf(ref<const GeometryEntry> entry_, ref<GeometryTables> geometry_);

	[[nodiscard]] std::array<TableShape, sceneTableCount> shapesOf(ref<const GpuSceneBudget> budget_);

	[[nodiscard]] TableShape entryShapeOf(ref<const GpuSceneBudget> budget_);
}

struct GpuSceneTables::State {
	struct Slot {
		u32 generation = 0u;
		u32 block = u32_max;
		bool live = false;
		// Its owner wrote it since it was allocated.
		bool written = false;
		Opt<u32> escaped;
		bool discontinuity = false;
		// The GPU may hold non-empty refs of this slot.
		bool onGpu = false;
		// onGpu before the last take that sent the refs of this slot.
		bool wasOnGpu = false;
		// In `uncounted`.
		bool uncounted = false;
		// Its part of `unboundedDraws`.
		DrawCounts draws {};
	};

	struct Block {
		BlockInfo info {};
		BlockBounds bounds {};
		// Of the members inside `bounds`.
		DrawCounts draws {};
		// Changed since the last take that named it.
		bool dirty = false;
		// The GPU has bounds for the block.
		bool bounded = false;
		// bounded before the last take that named the block.
		bool wasBounded = false;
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
		allocator(std::move(queue_), BlockAllocatorDesc { .maxInstances = budget_.maximumInstances }),
		id(nextTablesId.fetch_add(1u)) {
		counts.grow(1u);
		cullClasses.grow(cullClassCapacity);
	}

	Arc<RetireQueue> queue;
	sptr<Device> device;
	GpuSceneBudget budget;
	BlockAllocator allocator;
	u32 id;

	// Guards everything below up to the buffers; taken before the allocator's and a mirror's lock.
	mutable concurrent::SpinMutex mtx {};

	Vector<Slot> slots;
	Vector<Block> blockStates;
	Vector<Group> groups;
	Vector<u32> escaped;
	u32 escapedHighWater = 0u;
	// Of the dynamic and the escaped instances, by the refs the GPU holds.
	DrawCounts unboundedDraws;
	// Slots whose refs were sent since the last take with geometry tables.
	Vector<u32> uncounted;
	std::bitset<cullClassCapacity> cullSet;
	u32 cullHighWater = 0u;

	TableMirror<InstanceTransform> transforms;
	TableMirror<InstanceRefs> refs;
	TableMirror<InstanceBlock> blocks;
	TableMirror<u32> escapedList;
	TableMirror<SceneCounts> counts;
	TableMirror<CullClass> cullClasses;

	DrawSlots drawSlots;
	TableMirror<DrawSlot> slotTable;
	TableMirror<SlotIndexEntry> slotIndex;
	TableMirror<SlotBins> slotBins;
	// Material slots a key was made for, as large as `slotBins`; and the end of those named above it.
	Vector<bool> namedSlots;
	u32 namedEnd = 0u;
	bool recollect = false;

	// Frame only.
	std::array<TableBuffer, sceneTableCount> buffers;
	// shortcut: keeps its largest size, 151 MB for 2,097,152 moves; shrink it when a profile shows the need.
	TableBuffer entries;
	u32 lastDrawn = 0u;
	u32 geometryClassTakes = 0u;
	// A take sent cull classes and no refresh followed yet.
	bool classesChanged = false;
	bool taken = false;
	// Of the last accepted batch, empty after a requeued one.
	NodeList nodes;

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

		auto& slot = slots[id_.index];
		slot = {
			.generation = id_.generation,
			.live = true,
			.written = false,
			.escaped = None,
			.discontinuity = true,
			.onGpu = slot.onGpu,
			.wasOnGpu = slot.wasOnGpu,
			.uncounted = slot.uncounted,
			.draws = slot.draws
		};
		transforms.grow(id_.index + 1u);
		refs.grow(id_.index + 1u);
	}

	void writeBlocks(const std::span<const InstanceId> ids_) {
		auto info = Opt<BlockInfo> {};
		for (const auto id : ids_) {
			if (info.has_value() && id.index - info->first < info->count) {
				slots[id.index].block = info->block;
				continue;
			}

			if ((info = allocator.blockOf(id))) {
				slots[id.index].block = info->block;
				blocks.grow(info->block + 1u);
				if (info->block >= blockStates.size()) {
					blockStates.resize(info->block + 1uz);
				}
				// A reused block still has the bounds of its last owner.
				blockStates[info->block] = {};
				writeBlock(*info);
			}
		}
	}

	void writeBlock(ref<const BlockInfo> info_) {
		blocks.write(info_.block, blockRecord(info_));
		blockStates[info_.block].info = info_;
		markBlock(info_.block);
	}

	/** Dynamic blocks have no bounds. */
	void markBlock(const u32 block_) {
		if (block_ < blockStates.size()) {
			auto& block = blockStates[block_];
			block.dirty = not block.info.isDynamic && block.info.count > 0u;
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
		if (const auto info = allocator.blockOf(id_)) {
			writeBlock(*info);
			return;
		}

		blocks.write(block_, InstanceBlock {});
		blockStates[block_] = {};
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

	/** Caller holds mtx. Splits the dirty transforms into scatter entries and copy runs, and takes their refs. */
	void takeInstances(ref<SceneUploads> uploads_) {
		auto& refUpload = uploads_.tables[at(SceneTable::eInstanceRefs)];

		// Slots the GPU already draws are never deferred, so they use up the budget first. This pass takes nothing.
		auto drawn = 0uLL;
		std::ignore = transforms.takeRuns(
			[&](const u32 index_) {
				drawn += slots[index_].onGpu ? 1uLL : 0uLL;
				return true;
			}
		);

		const auto drawnBytes = drawn * sizeof(ScatterEntry);
		const auto left = budget.uploadBytesPerFrame - std::min(budget.uploadBytesPerFrame, drawnBytes);
		auto allowance = std::max<u64>(left / spawnUploadBytes, minDeferrableSpawns);
		auto firstDeferred = u32_max;
		const auto runs = transforms.takeRuns(
			[&](const u32 index_) {
				if (slots[index_].onGpu) {
					return false;
				}

				if (allowance > 0uLL) {
					--allowance;
					return false;
				}

				firstDeferred = std::min(firstDeferred, index_);
				return true;
			}
		);

		// The marks of `runs` are drained, but not yet all in the uploads.
		try {
			splitRuns(runs, uploads_);

			auto refRuns = refs.takeRuns(
				[&](const u32 index_) { return index_ >= firstDeferred && not slots[index_].onGpu; }
			);
			refUpload.regions = std::move(refRuns.regions);
			refUpload.bytes = std::move(refRuns.bytes);
		} catch (...) {
			transforms.requeue(runs);
			throw;
		}

		// Only after the last allocation, a throw keeps the flags.
		for (const auto& region : runs.regions) {
			const auto first = region.dstOffset / sizeof(InstanceTransform);
			for (auto i = first; i < first + region.size / sizeof(InstanceTransform); ++i) {
				slots[i].discontinuity = false;
			}
		}
		for (const auto& region : refUpload.regions) {
			const auto first = region.dstOffset / sizeof(InstanceRefs);
			for (auto i = first; i < first + region.size / sizeof(InstanceRefs); ++i) {
				slots[i].wasOnGpu = slots[i].onGpu;
				slots[i].onGpu = slots[i].live;
			}
		}
	}

	/** Caller holds mtx, after `takeInstances`. Reads only geometry named by refs the GPU got since the last count. */
	void countDraws(ref<const SceneUploads> uploads_, nmpt<GeometryTables> geometry_) {
		for (const auto& region : uploads_.tables[at(SceneTable::eInstanceRefs)].regions) {
			const auto first = static_cast<u32>(region.dstOffset / sizeof(InstanceRefs));
			for (auto i = first; i < first + region.size / sizeof(InstanceRefs); ++i) {
				if (not slots[i].uncounted) {
					uncounted.push_back(i);
					slots[i].uncounted = true;
				}
			}
		}

		if (geometry_ == nullptr) {
			return;
		}

		addKeys(*geometry_);
		for (const auto index : uncounted) {
			auto& slot = slots[index];
			auto draws = DrawCounts {};
			if (slot.live && (slot.escaped.has_value() || blockStates[slot.block].info.isDynamic)) {
				if (const auto entry = drawnEntry(index, *geometry_)) {
					draws = drawsOf(*entry, *geometry_);
				}
			}

			unboundedDraws.pairs += draws.pairs - slot.draws.pairs;
			unboundedDraws.items += draws.items - slot.draws.items;
			slot.draws = draws;
			slot.uncounted = false;
		}
		uncounted.clear();
	}

	/** Caller holds mtx. Keys of the instances in `uncounted`, or of all after a bin in use changed. */
	void addKeys(ref<GeometryTables> geometry_) {
		// Stays set after a throw.
		const auto all = std::exchange(recollect, true);
		auto keys = Vector<DrawSlot> {};
		if (all) {
			drawSlots.clear();
			namedSlots.assign(namedSlots.size(), false);
			namedEnd = 0u;
			for (auto i = 0u; i < slots.size(); ++i) {
				keysOf(i, geometry_, keys);
			}

		} else {
			for (const auto index : uncounted) {
				keysOf(index, geometry_, keys);
			}
		}

		const auto added = drawSlots.add(keys);
		const auto table = drawSlots.slots();
		const auto index = drawSlots.index();
		if (added.layout) {
			slotTable.grow(static_cast<u32>(table.size()));
			slotIndex.grow(static_cast<u32>(index.size()));
			for (auto i = 0u; i < table.size(); ++i) {
				slotTable.write(i, table[i]);
			}
			for (auto i = 0u; i < index.size(); ++i) {
				slotIndex.write(i, index[i]);
			}

		} else {
			for (const auto i : added.slots) {
				slotTable.write(i, table[i]);
			}
			for (const auto i : added.entries) {
				slotIndex.write(i, index[i]);
			}
		}
		recollect = false;
	}

	void keysOf(const u32 index_, ref<GeometryTables> geometry_, ref<Vector<DrawSlot>> keys_) {
		const auto entry = slots[index_].live ? drawnEntry(index_, geometry_) : Opt<GeometryEntry> {};
		if (not entry.has_value()) {
			return;
		}

		const auto record = refs.read(index_);
		const auto flipped = (record.flags & static_cast<u32>(InstanceFlag::eMirrored)) != 0u;
		for (auto i = 0u; i < entry->sectionCount; ++i) {
			const auto materialSlot = record.materialBase + i;
			auto bins = SlotBins {};
			if (materialSlot < namedSlots.size()) {
				bins = slotBins.read(materialSlot);
				namedSlots[materialSlot] = true;

			} else {
				namedEnd = std::max(namedEnd, materialSlot + 1u);
			}

			const auto section = entry->payload[0] + i;
			keys_.emplace_back(section, slotBinOf(bins.visBin, flipped, false));
			keys_.emplace_back(section, slotBinOf(bins.shadowBin, flipped, true));
		}
	}

	/** Caller holds mtx, after `takeInstances`. A block with a deferred instance is named again until that one landed. */
	void takeBounds(ref<SceneUploads> uploads_, ref<GeometryTables> geometry_) {
		for (auto i = 0u; i < blockStates.size(); ++i) {
			const auto& block = blockStates[i];
			if (block.dirty) {
				uploads_.bounds.push_back(i);
			}
		}

		for (const auto index : uploads_.bounds) {
			auto& block = blockStates[index];
			measure(block, geometry_);
			block.dirty = not landed(block.info);
			block.wasBounded = std::exchange(block.bounded, true);
		}
	}

	/** Caller holds mtx, after `takeBounds`. */
	void listNodes(ref<NodeList> nodes_) const {
		for (auto i = 0u; i < blockStates.size(); ++i) {
			const auto& block = blockStates[i];
			if (block.bounded && block.info.count > 0u) {
				nodes_.blocks.push_back(i);
				nodes_.statics.emplace_back(block.bounds, block.info.count, block.draws);
			}
		}
		for (auto i = 0u; i < blockStates.size(); ++i) {
			const auto& info = blockStates[i].info;
			if (info.isDynamic && info.count > 0u) {
				nodes_.blocks.push_back(i);
				nodes_.unbounded += info.count;
			}
		}

		const auto count = static_cast<u32>(escaped.size());
		nodes_.unbounded += count;
		nodes_.unboundedDraws = unboundedDraws;
		nodes_.slots.ranges.assign_range(drawSlots.ranges());
		nodes_.slots.indexCapacity = static_cast<u32>(drawSlots.index().size());
		nodes_.slots.binCount = slotBins.size();
		for (auto first = 0u; first < count; first += maxBlockSize) {
			nodes_.escaped.push_back(escapedNode(first, std::min(count - first, maxBlockSize)));
		}
	}

	[[nodiscard]] bool landed(ref<const BlockInfo> info_) const {
		const auto members = std::span { slots }.subspan(info_.first, info_.count);
		return std::ranges::all_of(members, [](ref<const Slot> slot_) { return not slot_.live || not slot_.written || slot_.onGpu; });
	}

	/** Bounds and draws of the members that did not escape. */
	void measure(ref<Block> block_, ref<GeometryTables> geometry_) const {
		block_.bounds = {};
		block_.draws = {};
		for (auto i = block_.info.first; i < block_.info.first + block_.info.count; ++i) {
			if (not slots[i].live || slots[i].escaped.has_value()) {
				continue;
			}

			if (const auto entry = drawnEntry(i, geometry_)) {
				extend(block_.bounds, transforms.read(i), *entry);
				block_.draws += drawsOf(*entry, geometry_);
			}
		}
	}

	[[nodiscard]] Opt<GeometryEntry> drawnEntry(const u32 index_, ref<GeometryTables> geometry_) const {
		// Zero-filled refs of a never written slot name geometry 0. No view shows layer mask 0.
		const auto record = refs.read(index_);
		if (record.layerMask == 0u || record.geometry.index >= geometry_.entries().size()) {
			return None;
		}

		const auto entry = geometry_.entries().read(record.geometry.index);
		// `keysOf` and `drawsOf` read the payload as a legacy one.
		::hg::assertrt(entry.kind == GeometryKind::eLegacy);
		return SomeVal<GeometryEntry>(entry);
	}

	void splitRuns(ref<const TableMirror<InstanceTransform>::Runs> runs_, ref<SceneUploads> uploads_) {
		auto& transformUpload = uploads_.tables[at(SceneTable::eInstanceTransform)];
		auto& previousUpload = uploads_.tables[at(SceneTable::eInstancePrevious)];
		auto& stampUpload = uploads_.tables[at(SceneTable::eInstanceStamps)];

		auto source = 0uz;
		const auto entry = [&](const u32 index_, const ScatterFlag flag_) {
			auto& move = uploads_.moves.emplace_back(index_, static_cast<u32>(flag_));
			std::memcpy(move.transform.data(), runs_.bytes.data() + source, sizeof(InstanceTransform));
		};

		for (const auto& region : runs_.regions) {
			const auto end = static_cast<u32>((region.dstOffset + region.size) / sizeof(InstanceTransform));
			for (auto i = static_cast<u32>(region.dstOffset / sizeof(InstanceTransform)); i < end;) {
				if (not slots[i].discontinuity) {
					entry(i, ScatterFlag::eSavePrevious);
					source += sizeof(InstanceTransform);
					++i;
					continue;
				}

				auto next = i + 1u;
				while (next < end && slots[next].discontinuity) {
					++next;
				}

				const auto size = (next - i) * sizeof(InstanceTransform);
				if (size < budget.scatterRunBytes) {
					for (; i < next; ++i) {
						entry(i, ScatterFlag::eDiscontinuity);
						source += sizeof(InstanceTransform);
					}
					continue;
				}

				const auto bytes = std::span { runs_.bytes }.subspan(source, size);
				const auto copied = BufferRegion { i * sizeof(InstanceTransform), size };
				transformUpload.regions.push_back(copied);
				transformUpload.bytes.insert(transformUpload.bytes.end(), bytes.begin(), bytes.end());
				previousUpload.regions.push_back(copied);
				previousUpload.bytes.insert(previousUpload.bytes.end(), bytes.begin(), bytes.end());
				stampUpload.regions.push_back(BufferRegion { i * sizeof(u32), (next - i) * sizeof(u32) });
				source += size;
				i = next;
			}
		}

		if (not uploads_.moves.empty() || not stampUpload.regions.empty()) {
			// shortcut: wraps after 4 billion stamping takes of the process, widen the stamps before that.
			uploads_.serial = takeSerial.fetch_add(1u) + 1u;
			for (const auto& region : stampUpload.regions) {
				for (auto k = 0uLL; k < region.size / sizeof(u32); ++k) {
					const auto serial = reinterpret_cast<ptr<const _::byte>>(&uploads_.serial);
					stampUpload.bytes.insert(stampUpload.bytes.end(), serial, serial + sizeof(u32));
				}
			}
		}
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
			state.markBlock(slot->block);

			state.updateCounts();
			return true;
		}
	);

	if (not live) {
		::hg::assertd(false);
	}
}

void GpuSceneTables::write(
	const InstanceId id_,
	ref<const InstanceTransform> transform_,
	ref<const InstanceRefs> refs_,
	const InstanceMotion motion_
) {
	auto& state = *_state;
	const auto written = withLock(
		state.mtx,
		[&] {
			auto* const slot = state.find(id_);
			if (slot == nullptr) {
				return false;
			}

			auto refs = refs_;
			if (slot->escaped.has_value()) {
				refs.flags |= static_cast<u32>(InstanceFlag::eEscaped);
			}

			slot->written = true;
			state.transforms.write(id_.index, transform_);
			if (motion_ == InstanceMotion::eDiscontinuous) {
				slot->discontinuity = true;
			}
			// Equal bytes are sent too, else the flag stays for a later move.
			if (slot->discontinuity) {
				state.transforms.touch(id_.index);
			}
			state.refs.write(id_.index, refs);
			state.markBlock(slot->block);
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

void GpuSceneTables::setSlotBins(const u32 materialSlot_, const SlotBins bins_) {
	auto& state = *_state;
	withLock(
		state.mtx,
		[&] {
			for (auto i = state.namedSlots.size(); i <= materialSlot_; ++i) {
				state.namedSlots.push_back(i < state.namedEnd);
			}
			state.slotBins.grow(materialSlot_ + 1u);
			if (state.slotBins.read(materialSlot_) != bins_) {
				state.slotBins.write(materialSlot_, bins_);
				state.recollect = state.recollect || state.namedSlots[materialSlot_];
			}
		}
	);
}

SceneUploads GpuSceneTables::takeUploads() {
	return takeUploads(
		[&device = _state->device](const u64 size_, ref<const TableShape> shape_) {
			return allocateTableBuffer(device, size_, shape_);
		}
	);
}

SceneUploads GpuSceneTables::takeUploads(TableAllocate allocate_) {
	return take(allocate_, nullptr);
}

SceneUploads GpuSceneTables::takeUploads(ref<GeometryTables> geometry_) {
	return takeUploads(
		[&device = _state->device](const u64 size_, ref<const TableShape> shape_) {
			return allocateTableBuffer(device, size_, shape_);
		},
		geometry_
	);
}

SceneUploads GpuSceneTables::takeUploads(TableAllocate allocate_, ref<GeometryTables> geometry_) {
	return take(allocate_, &geometry_);
}

SceneUploads GpuSceneTables::take(TableAllocate allocate_, nmpt<GeometryTables> geometry_) {
	auto& state = *_state;
	::hg::assertrt(not state.taken);
	auto uploads = SceneUploads {
		.tables = TableUploads(sceneTableCount), .moves = {}, .entries = {}, .bounds = {}, .nodes = {}, .serial = state.lastDrawn
	};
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
				required[at(SceneTable::eSlotBins)] = state.slotBins.size();

				takeRunsInto(uploads.tables[at(SceneTable::eInstanceBlocks)], state.blocks);
				takeRunsInto(uploads.tables[at(SceneTable::eEscapedInstances)], state.escapedList);
				takeRunsInto(uploads.tables[at(SceneTable::eSceneCounts)], state.counts);
				takeRunsInto(uploads.tables[at(SceneTable::eCullClasses)], state.cullClasses);
				state.takeInstances(uploads);
				state.countDraws(uploads, geometry_);
				required[at(SceneTable::eDrawSlots)] = state.slotTable.size();
				required[at(SceneTable::eSlotIndex)] = state.slotIndex.size();
				state.classesChanged = state.classesChanged || not uploads.tables[at(SceneTable::eCullClasses)].regions.empty();
				if (geometry_ != nullptr) {
					takeRunsInto(uploads.tables[at(SceneTable::eDrawSlots)], state.slotTable);
					takeRunsInto(uploads.tables[at(SceneTable::eSlotIndex)], state.slotIndex);
					takeRunsInto(uploads.tables[at(SceneTable::eSlotBins)], state.slotBins);
					state.takeBounds(uploads, *geometry_);
					state.listNodes(uploads.nodes);
				}
			}
		);

		const auto shapes = shapesOf(state.budget);
		auto grown = true;
		for (auto i = 0uz; i < sceneTableCount; ++i) {
			grown = state.buffers[i].reserve(*state.queue, required[i], shapes[i], allocate_) && grown;
			state.buffers[i].describe(uploads.tables[i]);
		}
		grown = state.entries.reserve(*state.queue, uploads.moves.size(), entryShapeOf(state.budget), allocate_) && grown;
		state.entries.describe(uploads.entries);

		if (not grown) {
			skipTake(state, uploads);

		} else if (not uploads.moves.empty()) {
			uploads.entries.regions.push_back(BufferRegion { 0uLL, uploads.moves.size() * sizeof(ScatterEntry) });
		}
	} catch (...) {
		state.taken = false;
		giveBack(state, uploads, false);
		throw;
	}

	return uploads;
}

void GpuSceneTables::refreshBounds(ref<SceneUploads> uploads_, ref<const GeometryTables> geometry_) {
	auto& state = *_state;
	::hg::assertrt(state.taken && uploads_.tables.size() == sceneTableCount);

	const auto changed = state.classesChanged || state.geometryClassTakes != geometry_.cullClassTakes();
	if (uploads_.tables[at(SceneTable::eCullClasses)].skipped || not changed) {
		return;
	}

	withLock(
		state.mtx,
		[&] {
			auto all = Vector<u32> {};
			for (auto i = 0u; i < state.blockStates.size(); ++i) {
				if (state.blockStates[i].bounded) {
					all.push_back(i);
				}
			}

			for (const auto index : all) {
				if (not std::ranges::binary_search(uploads_.bounds, index)) {
					state.blockStates[index].wasBounded = true;
				}
			}
			uploads_.bounds = std::move(all);
		}
	);
	state.geometryClassTakes = geometry_.cullClassTakes();
	state.classesChanged = false;
}

void GpuSceneTables::withhold(ref<SceneUploads> uploads_) {
	auto& state = *_state;
	::hg::assertrt(state.taken && uploads_.tables.size() == sceneTableCount);
	skipTake(state, uploads_);
}

void GpuSceneTables::accept(mref<SceneUploads> uploads_) {
	auto& state = *_state;
	::hg::assertrt(state.taken);
	state.taken = false;

	for (auto& buffer : state.buffers) {
		buffer.accept(*state.queue);
	}
	state.entries.accept(*state.queue);
	state.lastDrawn = uploads_.serial;
	state.nodes = std::move(uploads_.nodes);

	uploads_.tables.clear();
	uploads_.moves.clear();
}

void GpuSceneTables::requeue(mref<SceneUploads> uploads_) {
	auto& state = *_state;
	::hg::assertrt(state.taken && uploads_.tables.size() == sceneTableCount);
	state.taken = false;

	// The copies of a requeued batch may run on the GPU, so its ref slots count as on the GPU.
	giveBack(state, uploads_, true);
	// shortcut: a skipped take right after this has no nodes; keep the nodes both batches share if that shows.
	state.nodes = {};

	uploads_.tables.clear();
	uploads_.moves.clear();
}

u64 GpuSceneTables::generation(const SceneTable table_) const {
	return _state->buffers[at(table_)].generation();
}

u32 GpuSceneTables::id() const {
	return _state->id;
}

u32 GpuSceneTables::lastDrawnSerial() const {
	return _state->lastDrawn;
}

Opt<BlockBounds> GpuSceneTables::boundsOf(const u32 block_) const {
	const auto& nodes = _state->nodes;
	const auto statics = std::span { nodes.blocks }.first(nodes.statics.size());
	const auto at = std::ranges::lower_bound(statics, block_);
	if (at == statics.end() || *at != block_) {
		return None;
	}

	return SomeVal<BlockBounds>(nodes.statics[static_cast<size_t>(at - statics.begin())].bounds);
}

AllocatorStats GpuSceneTables::stats() const {
	return _state->allocator.stats();
}

/**/

namespace {
	void giveBack(auto& state_, ref<const SceneUploads> uploads_, const bool sent_) {
		const auto& tables = uploads_.tables;
		requeueRuns(state_.transforms, tables[at(SceneTable::eInstanceTransform)]);
		requeueRuns(state_.refs, tables[at(SceneTable::eInstanceRefs)]);
		requeueRuns(state_.blocks, tables[at(SceneTable::eInstanceBlocks)]);
		requeueRuns(state_.escapedList, tables[at(SceneTable::eEscapedInstances)]);
		requeueRuns(state_.counts, tables[at(SceneTable::eSceneCounts)]);
		requeueRuns(state_.cullClasses, tables[at(SceneTable::eCullClasses)]);
		requeueRuns(state_.slotTable, tables[at(SceneTable::eDrawSlots)]);
		requeueRuns(state_.slotIndex, tables[at(SceneTable::eSlotIndex)]);
		requeueRuns(state_.slotBins, tables[at(SceneTable::eSlotBins)]);

		withLock(
			state_.mtx,
			[&] {
				for (const auto& move : uploads_.moves) {
					state_.transforms.touch(move.dst);
					if ((move.flags & static_cast<u32>(ScatterFlag::eDiscontinuity)) != 0u) {
						state_.slots[move.dst].discontinuity = true;
					}
				}
				// Only long discontinuity runs are copied to the previous table.
				for (const auto& region : tables[at(SceneTable::eInstancePrevious)].regions) {
					const auto first = region.dstOffset / sizeof(InstancePrevious);
					for (auto i = first; i < first + region.size / sizeof(InstancePrevious); ++i) {
						state_.slots[i].discontinuity = true;
					}
				}
				for (const auto& region : tables[at(SceneTable::eInstanceRefs)].regions) {
					const auto first = region.dstOffset / sizeof(InstanceRefs);
					for (auto i = first; i < first + region.size / sizeof(InstanceRefs); ++i) {
						state_.slots[i].onGpu = sent_ || state_.slots[i].wasOnGpu;
					}
				}
				// The GPU may have the new block record of a sent batch, but not its bounds.
				for (const auto index : uploads_.bounds) {
					auto& block = state_.blockStates[index];
					block.bounded = not sent_ && block.wasBounded;
					state_.markBlock(index);
				}
			}
		);
	}

	void skipTake(auto& state_, ref<SceneUploads> uploads_) {
		// built before anything is given back, a throw leaves the batch whole
		auto blanked = blankedRefs(state_, uploads_.tables[at(SceneTable::eInstanceRefs)]);
		auto nodes = state_.nodes;

		giveBack(state_, uploads_, false);
		for (auto& table : uploads_.tables) {
			table.regions.clear();
			table.bytes.clear();
			table.skipped = true;
		}

		auto& refs = uploads_.tables[at(SceneTable::eInstanceRefs)];
		refs.regions = std::move(blanked.regions);
		refs.bytes = std::move(blanked.bytes);

		uploads_.entries.regions.clear();
		uploads_.bounds.clear();
		uploads_.nodes = std::move(nodes);
		uploads_.moves.clear();
		uploads_.serial = state_.lastDrawn;
	}

	TableMirror<InstanceRefs>::Runs blankedRefs(auto& state_, ref<const TableUpload> refs_) {
		const auto blank = InstanceRefs {};
		const auto* const record = reinterpret_cast<ptr<const _::byte>>(&blank);
		auto out = TableMirror<InstanceRefs>::Runs {};

		withLock(
			state_.mtx,
			[&] {
				for (const auto& region : refs_.regions) {
					const auto first = region.dstOffset / sizeof(InstanceRefs);
					for (auto i = first; i < first + region.size / sizeof(InstanceRefs); ++i) {
						if (not state_.slots[i].wasOnGpu) {
							continue;
						}

						const auto offset = i * sizeof(InstanceRefs);
						if (out.regions.empty() || out.regions.back().dstOffset + out.regions.back().size != offset) {
							out.regions.push_back(BufferRegion { offset, 0uLL });
						}
						out.regions.back().size += sizeof(InstanceRefs);
						out.bytes.insert(out.bytes.end(), record, record + sizeof(InstanceRefs));
					}
				}
			}
		);
		return out;
	}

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

	CullNode escapedNode(const u32 first_, const u32 count_) {
		constexpr auto infinity = std::numeric_limits<f32>::infinity();
		constexpr auto flags = static_cast<u32>(BlockFlag::eNoBlockCull) | static_cast<u32>(BlockFlag::eIndirect) |
			static_cast<u32>(BlockFlag::eEscapedList);
		return CullNode {
			.first = first_,
			.count = packCount(count_, infinity),
			.flags = packCount(flags, infinity)
		};
	}

	void extend(ref<BlockBounds> bounds_, ref<const InstanceTransform> transform_, ref<const GeometryEntry> entry_) {
		constexpr auto padding = 16.F * std::numeric_limits<f32>::epsilon();
		const auto rows = std::array { transform_.row0, transform_.row1, transform_.row2 };
		for (auto axis = 0uz; axis < 3uz; ++axis) {
			const auto& row = rows[axis];
			auto low = row.w;
			auto high = row.w;
			auto scale = std::abs(row.w);
			for (auto k = 0uz; k < 3uz; ++k) {
				const auto a = row[k] * entry_.localMin[k];
				const auto b = row[k] * entry_.localMax[k];
				low += std::min(a, b);
				high += std::max(a, b);
				scale += std::max(std::abs(a), std::abs(b));
			}

			bounds_.min[axis] = std::min(bounds_.min[axis], low - scale * padding);
			bounds_.max[axis] = std::max(bounds_.max[axis], high + scale * padding);
		}
	}

	DrawCounts drawsOf(ref<const GeometryEntry> entry_, ref<GeometryTables> geometry_) {
		// shortcut: a geometry has one LOD; take the largest pair and item count over its LODs once it has more.
		auto out = DrawCounts { .pairs = entry_.sectionCount };
		for (auto i = 0u; i < entry_.sectionCount; ++i) {
			out.items += itemsOf(geometry_.sections().read(entry_.payload[0] + i).indexCount);
		}
		return out;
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
		shapes[at(SceneTable::eDrawSlots)] =
			TableShape { .name = "draw slots", .stride = sizeof(DrawSlot), .factor = budget_.growthFactor };
		shapes[at(SceneTable::eSlotIndex)] =
			TableShape { .name = "slot index", .stride = sizeof(SlotIndexEntry), .factor = budget_.growthFactor };
		shapes[at(SceneTable::eSlotBins)] =
			TableShape { .name = "slot bins", .stride = sizeof(SlotBins), .factor = budget_.growthFactor };
		return shapes;
	}

	TableShape entryShapeOf(ref<const GpuSceneBudget> budget_) {
		return TableShape {
			.name = "scatter entries",
			.stride = sizeof(ScatterEntry),
			.initial = 1024uLL,
			.maximum = budget_.maximumInstances,
			.factor = budget_.growthFactor
		};
	}
}
