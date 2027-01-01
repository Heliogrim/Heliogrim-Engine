module;

module Engine.ACS;

import Engine.Common;
import std;

using namespace hg::engine::acs;
using namespace hg;

// A plain store could lower the number: several writers raise it at once.
void NumberPage::raise(const u32 group_, const ChangeNumber number_) noexcept {
	auto stored = std::atomic_ref { newest };
	auto current = stored.load(std::memory_order::relaxed);
	while (current < number_.value && not stored.compare_exchange_weak(current, number_.value, std::memory_order::relaxed)) {}

	// Also only upwards: a writer of the closed step may arrive after one of the next.
	auto in = std::atomic_ref { newestIn[group_] };
	const auto number = static_cast<StoredNumber>(number_.value);
	auto held = in.load(std::memory_order::relaxed);
	while (held != number && not isAhead(held, number, changeWindow + 1u + ageInterval) &&
		not in.compare_exchange_weak(held, number, std::memory_order::relaxed)) {}
}

u32 NumberPage::groupOf(const ptr<const StoredNumber> number_) const noexcept {
	return offsetOf(number_) / (2u * groupSize);
}

ref<NumberPage> NumberPage::of(ref<StoredNumber> number_) noexcept {
	const auto address = reinterpret_cast<std::uintptr_t>(&number_);
	return *reinterpret_cast<ptr<NumberPage>>(address & ~(sizeof(NumberPage) - 1uLL));
}
