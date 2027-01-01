module Engine.Graphics.Scene.Gpu;

import Engine.Common;
import std;

import :Slots;

using namespace hg::engine::graphics::scene;
using namespace hg;

namespace {
	constexpr auto minSpareSlots = 64u;
	constexpr auto minIndexCapacity = 256u;

	[[nodiscard]] constexpr std::pair<u32, u32> orderOf(ref<const DrawSlot> key_) noexcept;
}

DrawSlots::Added DrawSlots::add(const std::span<const DrawSlot> keys_) {
	auto fresh = Vector<DrawSlot> {};
	for (const auto& key : keys_) {
		if (not find(key).has_value()) {
			fresh.push_back(key);
		}
	}
	std::ranges::sort(fresh, {}, orderOf);
	const auto repeated = std::ranges::unique(fresh);
	fresh.erase(repeated.begin(), repeated.end());

	/**/

	auto out = Added {};
	auto fits = (_used + fresh.size()) * 2uz <= _index.size();
	for (auto first = fresh.begin(); fits && first != fresh.end();) {
		const auto bin = first->bin;
		const auto last = std::ranges::upper_bound(first, fresh.end(), bin, {}, &DrawSlot::bin);
		const auto range = std::ranges::lower_bound(_ranges, bin, {}, &SlotRange::bin);
		fits = range != _ranges.end() && range->bin == bin && last - first <= range->capacity - range->used;
		first = last;
	}

	if (not fits) {
		layOut(std::move(fresh));
		out.layout = true;
		return out;
	}

	for (const auto& key : fresh) {
		auto& range = *std::ranges::lower_bound(_ranges, key.bin, {}, &SlotRange::bin);
		const auto slot = range.first + range.used++;
		_slots[slot] = key;
		++_used;
		out.slots.push_back(slot);
		out.entries.push_back(enter(slot));
	}
	return out;
}

void DrawSlots::clear() {
	_slots.clear();
	_ranges.clear();
	_index.clear();
	_used = 0u;
}

Opt<u32> DrawSlots::find(ref<const DrawSlot> key_) const {
	if (_index.empty()) {
		return None;
	}

	const auto next = _index[entryOf(key_)].next;
	return next == 0u ? Opt<u32> {} : SomeVal<u32>(next - 1u);
}

std::span<const DrawSlot> DrawSlots::slots() const noexcept {
	return _slots;
}

std::span<const SlotRange> DrawSlots::ranges() const noexcept {
	return _ranges;
}

std::span<const SlotIndexEntry> DrawSlots::index() const noexcept {
	return _index;
}

u32 DrawSlots::used() const noexcept {
	return _used;
}

u32 DrawSlots::entryOf(ref<const DrawSlot> key_) const {
	const auto mask = static_cast<u32>(_index.size()) - 1u;
	auto at = slotHash(key_.section, key_.bin) & mask;
	while (_index[at].next != 0u && (_index[at].section != key_.section || _index[at].bin != key_.bin)) {
		at = (at + 1u) & mask;
	}
	return at;
}

u32 DrawSlots::enter(const u32 slot_) {
	const auto at = entryOf(_slots[slot_]);
	_index[at] = { .section = _slots[slot_].section, .bin = _slots[slot_].bin, .next = slot_ + 1u };
	return at;
}

void DrawSlots::layOut(mref<Vector<DrawSlot>> keys_) {
	auto keys = std::move(keys_);
	for (const auto& range : _ranges) {
		const auto used = std::span { _slots }.subspan(range.first, range.used);
		keys.insert(keys.end(), used.begin(), used.end());
	}
	std::ranges::sort(keys, {}, orderOf);

	clear();
	_used = static_cast<u32>(keys.size());
	// Twice the room the keys need, so the index outlives the spare slots.
	_index.resize(std::bit_ceil(std::max(_used * 4u, minIndexCapacity)));
	for (const auto& key : keys) {
		if (_ranges.empty() || _ranges.back().bin != key.bin) {
			_ranges.emplace_back(key.bin);
		}
		++_ranges.back().used;
	}

	auto next = keys.begin();
	for (auto& range : _ranges) {
		range.first = static_cast<u32>(_slots.size());
		range.capacity = range.used + std::max(range.used / 8u, minSpareSlots);
		_slots.insert(_slots.end(), next, next + range.used);
		_slots.resize(range.first + range.capacity, DrawSlot { .bin = range.bin });
		next += range.used;
		for (auto i = 0u; i < range.used; ++i) {
			enter(range.first + i);
		}
	}
}

/**/

namespace {
	constexpr std::pair<u32, u32> orderOf(ref<const DrawSlot> key_) noexcept {
		return { key_.bin, key_.section };
	}
}
