#include "GeometryTables.hpp"

#include <Engine.Common/__macro.hpp>

import Engine.Asserts;
import Engine.Async;
import Engine.Logging;

using namespace hg::engine::graphics;
using namespace hg;

namespace {
	// Gives the drained marks of a batch back, without allocating.
	void giveBack(auto& state_, ref<const TableUploads> uploads_);

	[[nodiscard]] bool fitsPools(ref<const GeometryDesc> desc_, ref<const PoolLimits> limits_);
}

GeometryBounds hg::engine::graphics::computeBounds(const std::span<const vertex> vertices_) {

	// Not from the first vertex, a NaN component of it would stick.
	auto low = math::fvec3 { std::numeric_limits<float>::max() };
	auto high = math::fvec3 { std::numeric_limits<float>::lowest() };
	for (const auto& entry : vertices_) {
		low = math::compMin<float>(entry.position, low);
		high = math::compMax<float>(entry.position, high);
	}

	// No vertices, or a component without a single valid position.
	if (low.x > high.x || low.y > high.y || low.z > high.z) {
		return {};
	}

	const auto x = (low.x + high.x) * 0.5F;
	const auto y = (low.y + high.y) * 0.5F;
	const auto z = (low.z + high.z) * 0.5F;

	auto radius = 0.F;
	for (const auto& entry : vertices_) {
		radius = std::max(radius, std::hypot(entry.position.x - x, entry.position.y - y, entry.position.z - z));
	}
	// Padded so a distance test in another float formulation cannot put the farthest vertex outside.
	radius *= 1.F + 8.F * std::numeric_limits<float>::epsilon();

	return { .localSphere = math::fvec4 { x, y, z, radius }, .localMin = low, .localMax = high };
}

struct GeometryTables::State {
	struct Slot {
		u32 firstSection;
		u32 sectionCount;
		bool live;
	};

	struct FreeRange {
		u32 first;
		u32 count;
	};

	// Guards the ids and the section ranges; taken before a mirror's lock.
	mutable concurrent::SpinMutex mtx {};

	Vector<Slot> slots;
	// Min-heap, the lowest id first.
	Vector<GeometryId> freeIds;

	// Sorted by `first`, neighbours merged, none ends at `sectionEnd`.
	Vector<FreeRange> freeSections;
	u32 sectionEnd = 0u;

	TableMirror<GeometryEntry> entries;
	TableMirror<GeometrySection> sections;
	TableMirror<u32> cullClasses;
	// All zero: the fallback material of section `k` is slot `k`.
	TableMirror<MaterialSlot> materialSlots;

	[[nodiscard]] bool isLive(const GeometryId id_) const {
		return id_.index < slots.size() && slots[id_.index].live;
	}

	[[nodiscard]] GeometryId takeId() {
		if (freeIds.empty()) {
			slots.push_back({});
			return { static_cast<u32>(slots.size() - 1uz) };
		}

		std::ranges::pop_heap(freeIds, std::ranges::greater {}, &GeometryId::index);
		const auto id = freeIds.back();
		freeIds.pop_back();
		return id;
	}

	// shortcut: linear in the free ranges, under the lock; index them by size when a profile shows this search.
	[[nodiscard]] u32 takeSections(const u32 count_) {
		for (auto it = freeSections.begin(); it != freeSections.end(); ++it) {
			if (it->count < count_) {
				continue;
			}

			const auto first = it->first;
			it->first += count_;
			it->count -= count_;
			if (it->count == 0u) {
				freeSections.erase(it);
			}

			return first;
		}

		return std::exchange(sectionEnd, sectionEnd + count_);
	}

	void release(const GeometryId id_) {
		auto range = FreeRange { slots[id_.index].firstSection, slots[id_.index].sectionCount };
		freeIds.push_back(id_);
		std::ranges::push_heap(freeIds, std::ranges::greater {}, &GeometryId::index);

		/**/

		auto next = std::ranges::lower_bound(freeSections, range.first, {}, &FreeRange::first);
		if (next != freeSections.end() && range.first + range.count == next->first) {
			range.count += next->count;
			next = freeSections.erase(next);
		}

		if (next != freeSections.begin()) {
			const auto prev = std::prev(next);
			if (prev->first + prev->count == range.first) {
				range = { prev->first, prev->count + range.count };
				next = freeSections.erase(prev);
			}
		}

		if (range.first + range.count == sectionEnd) {
			sectionEnd = range.first;
			return;
		}

		freeSections.insert(next, range);
	}
};

GeometryTables::GeometryTables(Arc<RetireQueue> queue_, sptr<Device> device_) :
	_state(make_sptr<State>()),
	_device(std::move(device_)),
	_queue(std::move(queue_)) {}

GeometryTables::~GeometryTables() = default;

Opt<GeometryId> GeometryTables::add(ref<const GeometryDesc> desc_, ref<const PoolLimits> limits_) {
	if (not fitsPools(desc_, limits_)) {
		return None;
	}

	auto& state = *_state;
	const auto sectionCount = static_cast<u32>(desc_.sections.size());

	return withLock(
		state.mtx,
		[&]() -> Opt<GeometryId> {
			const auto id = state.takeId();
			const auto first = state.takeSections(sectionCount);
			state.slots[id.index] = { first, sectionCount, true };

			state.entries.grow(id.index + 1u);
			state.sections.grow(first + sectionCount);
			state.cullClasses.grow(id.index / 4u + 1u);
			state.materialSlots.grow(sectionCount);

			/**/

			for (auto i = 0u; i < sectionCount; ++i) {
				const auto& range = desc_.sections[i];
				state.sections.write(
					first + i,
					{ range.firstIndex, range.indexCount, static_cast<s32>(desc_.vertexOffset), 0u }
				);
			}

			state.entries.write(
				id.index,
				{
					.header = { desc_.localSphere },
					.localMin = desc_.localMin,
					.kind = GeometryKind::eLegacy,
					.localMax = desc_.localMax,
					.sectionCount = sectionCount,
					// First section, vertex offset, first LOD, LOD count.
					.payload = { first, desc_.vertexOffset, 0u, 1u }
				}
			);

			// A reused id starts with class 0 again.
			const auto word = state.cullClasses.read(id.index / 4u);
			state.cullClasses.write(id.index / 4u, word & ~(0xFFu << ((id.index % 4u) * 8u)));

			return SomeVal<GeometryId>(id);
		}
	);
}

void GeometryTables::remove(const GeometryId id_) {
	auto& state = *_state;
	auto release = RetireQueue::item_type {};

	withLock(
		state.mtx,
		[&] {
			if (not state.isLive(id_)) {
				return;
			}

			state.slots[id_.index].live = false;
			release = [state = _state, id = id_] { withLock(state->mtx, [&] { state->release(id); }); };
		}
	);

	if (not release) {
		::hg::assertd(false);
		return;
	}

	_queue->defer(std::move(release));
}

bool GeometryTables::setCullClass(const GeometryId id_, const u32 cullClass_) {
	if (cullClass_ > 0xFFu) {
		IM_CORE_ERRORF("Rejected the cull class {} of geometry {}: the maximum is 255", cullClass_, id_.index);
		return false;
	}

	auto& state = *_state;
	const auto written = withLock(
		state.mtx,
		[&] {
			if (not state.isLive(id_)) {
				return false;
			}

			const auto shift = (id_.index % 4u) * 8u;
			const auto word = state.cullClasses.read(id_.index / 4u);
			state.cullClasses.write(id_.index / 4u, (word & ~(0xFFu << shift)) | (cullClass_ << shift));
			return true;
		}
	);

	if (not written) {
		::hg::assertd(false);
	}

	return written;
}

TableUploads GeometryTables::takeUploads() {
	return takeUploads(
		[this](const u64 size_, ref<const TableShape> shape_) -> Opt<Buffer> {
			return allocateTableBuffer(_device, size_, shape_);
		}
	);
}

TableUploads GeometryTables::takeUploads(TableAllocate allocate_) {
	::hg::assertrt(not _taken);

	constexpr auto entries = static_cast<u32>(DeviceTable::eEntries);
	constexpr auto sections = static_cast<u32>(DeviceTable::eSections);
	constexpr auto cullClasses = static_cast<u32>(DeviceTable::eCullClasses);
	constexpr auto materialSlots = static_cast<u32>(DeviceTable::eMaterialSlots);

	auto uploads = TableUploads(deviceTableCount);
	auto required = std::array<u64, deviceTableCount> {};
	_taken = true;

	// A throw after the marks are drained gives them and the flag back.
	try {
		auto& state = *_state;
		// Under the lock, so an `add` is never uploaded in part.
		withLock(
			state.mtx,
			[&] {
				required[entries] = state.entries.size();
				required[sections] = state.sections.size();
				required[cullClasses] = state.cullClasses.size();
				required[materialSlots] = state.materialSlots.size();

				takeRunsInto(uploads[entries], state.entries);
				takeRunsInto(uploads[sections], state.sections);
				takeRunsInto(uploads[cullClasses], state.cullClasses);
				takeRunsInto(uploads[materialSlots], state.materialSlots);
			}
		);

		const auto shapes = std::array<TableShape, deviceTableCount> {
			TableShape { .name = "geometry entries", .stride = sizeof(GeometryEntry) },
			TableShape { .name = "geometry sections", .stride = sizeof(GeometrySection) },
			TableShape { .name = "geometry cull classes", .stride = sizeof(u32) },
			TableShape { .name = "material slots", .stride = sizeof(MaterialSlot) }
		};

		auto grown = true;
		for (auto i = 0uz; i < deviceTableCount; ++i) {
			grown = _buffers[i].reserve(*_queue, required[i], shapes[i], allocate_) && grown;
			_buffers[i].describe(uploads[i]);
		}

		if (not uploads[cullClasses].regions.empty()) {
			++_cullClassTakes;
		}

		// The skipped take keeps the changes for the next one and still needs its `accept` or `requeue`.
		if (not grown) {
			withhold(uploads);
		}
	} catch (...) {
		requeue(std::move(uploads));
		throw;
	}

	return uploads;
}

void GeometryTables::withhold(ref<TableUploads> uploads_) {
	::hg::assertrt(_taken && uploads_.size() == deviceTableCount);

	giveBack(*_state, uploads_);
	for (auto& table : uploads_) {
		table.regions.clear();
		table.bytes.clear();
		table.skipped = true;
	}
}

void GeometryTables::accept(mref<TableUploads> uploads_) {
	::hg::assertrt(_taken);
	_taken = false;

	for (auto& buffer : _buffers) {
		buffer.accept(*_queue);
	}
	uploads_.clear();
}

void GeometryTables::requeue(mref<TableUploads> uploads_) {
	::hg::assertrt(_taken && uploads_.size() == deviceTableCount);
	_taken = false;

	giveBack(*_state, uploads_);
	uploads_.clear();
}

u32 GeometryTables::cullClassTakes() const noexcept {
	return _cullClassTakes;
}

ref<TableMirror<GeometryEntry>> GeometryTables::entries() {
	return _state->entries;
}

ref<TableMirror<GeometrySection>> GeometryTables::sections() {
	return _state->sections;
}

ref<TableMirror<u32>> GeometryTables::cullClasses() {
	return _state->cullClasses;
}

ref<TableMirror<MaterialSlot>> GeometryTables::materialSlots() {
	return _state->materialSlots;
}

/**/

namespace {
	void giveBack(auto& state_, ref<const TableUploads> uploads_) {
		requeueRuns(state_.entries, uploads_[static_cast<u32>(DeviceTable::eEntries)]);
		requeueRuns(state_.sections, uploads_[static_cast<u32>(DeviceTable::eSections)]);
		requeueRuns(state_.cullClasses, uploads_[static_cast<u32>(DeviceTable::eCullClasses)]);
		requeueRuns(state_.materialSlots, uploads_[static_cast<u32>(DeviceTable::eMaterialSlots)]);
	}

	bool fitsPools(ref<const GeometryDesc> desc_, ref<const PoolLimits> limits_) {
		if (desc_.sections.empty()) {
			IM_CORE_ERRORF("Rejected a geometry with {} sections: at least one is needed", desc_.sections.size());
			return false;
		}

		// The vertex offset of an indexed draw is signed.
		const auto vertexEnd = std::min<u64>(limits_.vertexCount, 0x80000000uLL);
		if (desc_.vertexOffset >= vertexEnd) {
			IM_CORE_ERRORF(
				"Rejected a geometry: its vertex offset {} is not below the limit {}",
				desc_.vertexOffset,
				vertexEnd
			);
			return false;
		}

		const auto indexEnd = std::min<u64>(limits_.indexCount, 0xFFFFFFFFuLL);
		for (auto i = 0uz; i < desc_.sections.size(); ++i) {
			const auto& range = desc_.sections[i];
			const auto end = static_cast<u64>(range.firstIndex) + range.indexCount;
			if (end > indexEnd) {
				IM_CORE_ERRORF(
					"Rejected a geometry: the indices [{}, {}) of section {} end past the limit {}",
					range.firstIndex,
					end,
					i,
					indexEnd
				);
				return false;
			}
		}

		return true;
	}
}
