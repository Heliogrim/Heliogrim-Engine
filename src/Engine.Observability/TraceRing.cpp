module;
module Engine.Observability;

import std;
import Engine.Common;

import :Record;
import :TraceRing;

using namespace hg::engine::obs;
using namespace hg;

static_assert(std::atomic_ref<u64>::required_alignment <= alignof(Record));
static_assert(std::atomic_ref<u32>::required_alignment <= alignof(Record));
static_assert(std::atomic_ref<RecordKind>::required_alignment <= alignof(Record));

TraceRing::TraceRing(std::span<Record> storage_) noexcept :
	_storage(storage_),
	_capacity(std::bit_floor(storage_.size())) {
	assertrt(_capacity >= 1uz);
}

void TraceRing::push(ref<const Record> record_) noexcept {
	const auto h = _head.load(std::memory_order::relaxed);

	// Announce the write before touching the slot it overwrites.
	_claim.store(h + 1uz, std::memory_order::relaxed);
	std::atomic_thread_fence(std::memory_order::release);

	auto& slot = _storage[h & (_capacity - 1uz)];
	// Relaxed atomic stores: the drainer may read this slot concurrently and discards it afterwards.
	std::atomic_ref<u64>(slot.time).store(record_.time, std::memory_order::relaxed);
	std::atomic_ref<u64>(slot.id).store(record_.id, std::memory_order::relaxed);
	std::atomic_ref<u64>(slot.payload).store(record_.payload, std::memory_order::relaxed);
	std::atomic_ref<u32>(slot.track).store(record_.track, std::memory_order::relaxed);
	std::atomic_ref<RecordKind>(slot.kind).store(record_.kind, std::memory_order::relaxed);
	_head.store(h + 1uz, std::memory_order::release);
}

u64 TraceRing::drain(std::span<Record> out_, ref<u64> dropped_) noexcept {

	const auto h1 = _head.load(std::memory_order::acquire);
	const auto oldest = h1 > _capacity ? h1 - _capacity : 0uz;
	const auto start = std::max(_tail, oldest);
	const auto count = std::min<u64>(h1 - start, out_.size());

	for (auto i = 0uz; i < count; ++i) {
		auto& slot = _storage[(start + i) & (_capacity - 1uz)];
		out_[i] = Record {
			.time = std::atomic_ref<u64>(slot.time).load(std::memory_order::relaxed),
			.id = std::atomic_ref<u64>(slot.id).load(std::memory_order::relaxed),
			.payload = std::atomic_ref<u64>(slot.payload).load(std::memory_order::relaxed),
			.track = std::atomic_ref<u32>(slot.track).load(std::memory_order::relaxed),
			.kind = std::atomic_ref<RecordKind>(slot.kind).load(std::memory_order::relaxed)
		};
	}

	std::atomic_thread_fence(std::memory_order::acquire);
	const auto claimed = _claim.load(std::memory_order::relaxed);

	// Record `claimed - 1` may be overwriting index `claimed - 1 - capacity`: anything older is suspect.
	const auto firstValid = std::min(std::max(start, claimed > _capacity ? claimed - _capacity : 0uz), start + count);
	const auto valid = start + count - firstValid;

	if (valid != count && valid != 0uz) {
		CopyTo(out_.subspan(firstValid - start, valid), out_.begin());
	}

	dropped_ += (firstValid - _tail);
	_tail = start + count;
	return valid;
}
