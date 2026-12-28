#include "NumberStore.hpp"

#include <emmintrin.h>

#include "../Actor/ComponentRange.hpp"
#include "../Component/HierarchyComponent.hpp"

import Engine.Asserts;
import Engine.Common;
import std;

using namespace hg::engine::acs;
using namespace hg;

namespace {
	struct NewerMasks {
	public:
		u32 transform = 0u;
		u32 render = 0u;
	};

	struct Member {
	public:
		ptr<HierarchyComponent> component = nullptr;
		ChangeNumbers numbers {};
		u32 depth = 0u;
		u8 toParent = 0u;
	};

	[[nodiscard]] u32 placeOf(ref<const NumberPage> page_, const ptr<const ChangeNumbers> numbers_) noexcept;

	[[nodiscard]] u32 depthOf(ref<const HierarchyComponent> component_) noexcept;

	/** @returns `transform_` with the places added whose parent changed */
	[[nodiscard]] u32 withChildren(ref<const NumberPage> page_, const u32 group_, const u32 transform_) noexcept;

	/** `isNewer` for one group: a number is newer if its age is at most `maxAge_`. */
	[[nodiscard]] NewerMasks newerIn(const ptr<const ChangeNumbers> group_, const u32 now_, const u32 maxAge_) noexcept;
}

NumberStore::NumberStore(ref<const ChangeClock> clock_) noexcept :
	_clock(&clock_) {}

NumberStore::Run NumberStore::claim(const u32 count_, const bool shared_) noexcept {
	::hg::assertd(count_ != 0u && count_ <= NumberPage::groupSize);

	while (true) {
		auto slabSize = std::size_t { 0uLL };
		const auto run = withLock(_lck, [&]() -> Opt<Run> {
			for (auto& index = _firstFree[count_ - 1u];; ++index) {
				if (index == _pages.size()) {
					if (_spare.empty()) {
						// 1, 3, 7, 15, 15, ... pages, so that small domains stay small. The alignment costs one page more.
						slabSize = (2uLL << std::min(_slabs.size(), 3uLL)) - 1uLL;
						return None;
					}

					auto& page = _spare.front();
					page.clock = _clock;
					page.index = pageCount();
					_pages.emplace_back(&page);
					_spare = _spare.subspan(1uLL);
				}

				auto& page = *_pages[index];
				for (u32 group = 0u; group < NumberPage::groupCount; ++group) {
					auto starts = ~page.live[group];
					for (u32 length = 1u; length < count_; ++length) {
						starts &= starts >> 1u;
					}
					if (starts == 0u) {
						continue;
					}

					const auto bit = static_cast<u32>(std::countr_zero(starts));
					const auto places = (~0u >> (NumberPage::groupSize - count_)) << bit;
					page.live[group] |= places;
					page.shared[group] = shared_ ? page.shared[group] | places : page.shared[group] & ~places;
					page.last[group] = (page.last[group] & ~places) | (shared_ ? places : 1u << (bit + count_ - 1u));
					// The place may receive a number from another page; none is newer than the clock.
					page.raise(_clock->now());
					return Some(Run { .page = page, .group = group, .bit = bit });
				}
			}
		});
		if (run.has_value()) {
			return *run;
		}

		// Allocated without the lock. If another thread was faster, the slab dies here, also without the lock.
		auto slab = Vector<NumberPage>(slabSize);
		withLock(_lck, [&] {
			if (_spare.empty()) {
				_spare = _slabs.emplace_back(std::move(slab));
			}
		});
	}
}

void NumberStore::vacate(ref<NumberPage> page_, const u32 group_, const u32 places_) noexcept {
	withLock(_lck, [&] {
		page_.live[group_] &= ~places_;

		const auto free = ~page_.live[group_];
		for (auto rest = places_; rest != 0u;) {
			const auto bit = static_cast<u32>(std::countr_zero(rest));
			const auto behind = static_cast<u32>(std::countr_one(free >> bit));
			const auto length = behind + static_cast<u32>(std::countl_one(free << (NumberPage::groupSize - 1u - bit))) - 1u;
			for (auto& first : std::span { _firstFree }.first(length)) {
				first = std::min(first, page_.index);
			}
			rest &= ~((~0u >> (NumberPage::groupSize - behind)) << bit);
		}
	});
}

void NumberStore::place(
	ref<NumberPage> page_,
	const u32 place_,
	ref<HierarchyComponent> component_,
	const ChangeNumbers numbers_
) noexcept {
	page_.numbers[place_] = numbers_;
	page_.components[place_] = &component_;
	component_._numbers = &page_.numbers[place_];
}

void NumberStore::releaseAll(const auto& components_) noexcept {
	ptr<NumberPage> page = nullptr;
	u32 group = 0u;
	u32 places = 0u;
	for (auto* const component : components_) {
		if (component->_numbers == nullptr) {
			continue;
		}

		auto& owner = NumberPage::of(*component->_numbers);
		const auto place = placeOf(owner, component->_numbers);
		::hg::assertd(owner.components[place] == component);
		if (places != 0u && (&owner != page || place / NumberPage::groupSize != group)) {
			vacate(*page, group, places);
			places = 0u;
		}
		page = &owner;
		group = place / NumberPage::groupSize;
		places |= 1u << (place % NumberPage::groupSize);
		owner.components[place] = nullptr;
		component->_numbers = nullptr;
	}
	if (places != 0u) {
		vacate(*page, group, places);
	}
}

bool NumberStore::moveRun(const ComponentRange components_, ref<NumberStore> from_) {
	const auto& any = *components_.front();
	if (from_.isShared(any)) {
		return false;
	}

	auto& source = NumberPage::of(*any._numbers);
	auto first = placeOf(source, any._numbers);
	while (source.parents[first] != 0u) {
		first -= source.parents[first];
	}

	const auto count = static_cast<u32>(components_.size());
	const auto from = first % NumberPage::groupSize;
	const auto end = withLock(from_._lck, [&] { return source.last[first / NumberPage::groupSize] >> from; });
	if (static_cast<u32>(std::countr_zero(end)) + 1u != count) {
		return false;
	}

	const auto [page, group, bit] = claim(count, false);
	const auto to = group * NumberPage::groupSize + bit;
	for (u32 at = 0u; at < count; ++at) {
		auto* const component = std::exchange(source.components[first + at], nullptr);
		page.parents[to + at] = source.parents[first + at];
		place(page, to + at, *component, source.numbers[first + at]);
	}
	from_.vacate(
		source,
		first / NumberPage::groupSize,
		(~0u >> (NumberPage::groupSize - count)) << from
	);
	return true;
}

Opt<NumberStore::Run> NumberStore::extend(ref<const HierarchyComponent> parent_) {
	auto& page = NumberPage::of(*parent_._numbers);
	const auto place = placeOf(page, parent_._numbers);
	const auto group = place / NumberPage::groupSize;
	const auto from = place % NumberPage::groupSize;

	return withLock(_lck, [&] -> Opt<Run> {
		const auto last = from + static_cast<u32>(std::countr_zero(page.last[group] >> from));
		const auto bit = last + 1u;
		if (bit == NumberPage::groupSize || ((page.live[group] >> bit) & 1u) != 0u) {
			return None;
		}

		page.live[group] |= 1u << bit;
		page.shared[group] &= ~(1u << bit);
		page.last[group] = (page.last[group] & ~(1u << last)) | (1u << bit);
		page.raise(_clock->now());
		return Some(Run { .page = page, .group = group, .bit = bit });
	});
}

bool NumberStore::isShared(ref<const HierarchyComponent> component_) noexcept {
	const auto& page = NumberPage::of(*component_._numbers);
	const auto place = placeOf(page, component_._numbers);

	return withLock(_lck, [&] {
		return ((page.shared[place / NumberPage::groupSize] >> (place % NumberPage::groupSize)) & 1u) != 0u;
	});
}

void NumberStore::acquire(ref<HierarchyComponent> component_, const ChangeNumbers numbers_, const bool shared_) {
	::hg::assertd(component_._numbers == nullptr);

	const auto [page, group, bit] = claim(1u, shared_);
	const auto at = group * NumberPage::groupSize + bit;
	page.parents[at] = 0u;
	place(page, at, component_, numbers_);
}

void NumberStore::acquire(const ComponentRange components_, const ptr<NumberStore> from_) {
	const auto numbersOf = [this](ref<const HierarchyComponent> component_) {
		return component_._numbers != nullptr ? *component_._numbers : unchanged();
	};
	const auto count = static_cast<u32>(components_.size());
	if (count == 0u) {
		return;
	}

	if (count > NumberPage::groupSize) {
		Vector<ChangeNumbers> numbers {};
		numbers.reserve(count);
		for (const auto* const component : components_) {
			numbers.push_back(numbersOf(*component));
		}
		if (from_ != nullptr) {
			from_->release(components_);
		}
		for (u32 done = 0u; done < count;) {
			const auto part = std::min(count - done, NumberPage::groupSize);
			const auto [page, group, bit] = claim(part, true);
			for (u32 at = 0u; at < part; ++at, ++done) {
				place(page, group * NumberPage::groupSize + bit + at, *components_.begin()[done], numbers[done]);
			}
		}
		return;
	}

	if (count > 1u && from_ != nullptr && from_ != this && moveRun(components_, *from_)) {
		return;
	}

	std::array<Member, NumberPage::groupSize> storage;
	const auto members = std::span { storage }.first(count);
	for (auto filled = 0uLL; auto* const component : components_) {
		members[filled++] = Member {
			.component = component,
			.numbers = numbersOf(*component),
			.depth = count > 1u ? depthOf(*component) : 0u
		};
	}
	if (from_ != nullptr) {
		from_->release(components_);
	}
	std::ranges::stable_sort(members, {}, &Member::depth);

	auto shared = members.front().component->getParentComponent() != nullptr;
	for (auto at = 1uLL; at < members.size(); ++at) {
		const auto* const parent = members[at].component->getParentComponent();
		if (parent == nullptr) {
			continue;
		}

		const auto earlier = members.first(at);
		const auto found = std::ranges::find(earlier, parent, &Member::component);
		members[at].toParent = static_cast<u8>(earlier.end() - found);
		shared = shared || members[at].toParent == 0u;
	}

	const auto [page, group, bit] = claim(count, shared);
	for (auto at = group * NumberPage::groupSize + bit; const auto& member : members) {
		page.parents[at] = member.toParent;
		place(page, at++, *member.component, member.numbers);
	}
}

void NumberStore::append(ref<HierarchyComponent> component_, const ComponentRange components_) {
	::hg::assertd(component_._numbers == nullptr);

	const auto* const parent = component_.getParentComponent();
	if (parent == nullptr || parent->_numbers == nullptr || parent->getOwner() != component_.getOwner()) {
		acquire(components_, this);
		return;
	}

	if (isShared(*parent)) {
		acquire(component_, unchanged(), true);
		return;
	}

	if (components_.size() <= NumberPage::groupSize) {
		if (const auto run = extend(*parent); run.has_value()) {
			const auto at = run->group * NumberPage::groupSize + run->bit;
			run->page.parents[at] = static_cast<u8>(at - placeOf(run->page, parent->_numbers));
			place(run->page, at, component_, unchanged());
			return;
		}
	}
	acquire(components_, this);
}

void NumberStore::release(ref<HierarchyComponent> component_) noexcept {
	if (component_._numbers == nullptr) {
		return;
	}

	auto& page = NumberPage::of(*component_._numbers);
	const auto place = placeOf(page, component_._numbers);
	::hg::assertd(page.components[place] == &component_);

	page.components[place] = nullptr;
	component_._numbers = nullptr;
	vacate(page, place / NumberPage::groupSize, 1u << (place % NumberPage::groupSize));
}

void NumberStore::release(const ComponentRange components_) noexcept {
	releaseAll(components_);
}

void NumberStore::release(
	const std::span<const ptr<HierarchyComponent>> components_,
	const ComponentRange rest_
) {
	releaseAll(components_);
	if (rest_.empty() || rest_.size() > NumberPage::groupSize) {
		return;
	}

	if (rest_.size() + components_.size() > NumberPage::groupSize) {
		acquire(rest_, this);
		return;
	}

	const auto& first = *rest_.front();
	if (isShared(first)) {
		return;
	}

	auto& page = NumberPage::of(*first._numbers);
	const auto group = placeOf(page, first._numbers) / NumberPage::groupSize;
	u32 places = 0u;
	for (const auto* const component : rest_) {
		places |= 1u << (placeOf(page, component->_numbers) % NumberPage::groupSize);
	}
	const auto last = NumberPage::groupSize - 1u - static_cast<u32>(std::countl_zero(places));
	if (last + 1u - static_cast<u32>(std::countr_zero(places)) != rest_.size()) {
		// Another actor could take the gap, and changes would spread into its places.
		acquire(rest_, this);
		return;
	}

	withLock(_lck, [&] { page.last[group] |= 1u << last; });
}

void NumberStore::rebind(const ComponentRange components_, const std::ptrdiff_t distance_) noexcept {
	for (auto* const component : components_) {
		if (component->_numbers == nullptr) {
			continue;
		}

		auto& page = NumberPage::of(*component->_numbers);
		page.components[placeOf(page, component->_numbers)] = component;
		// The place may belong to another component later. The old component may be destroyed already, so raw bytes.
		auto* const old = reinterpret_cast<ptr<std::byte>>(&component->_numbers) - distance_;
		std::memset(old, 0, sizeof(component->_numbers));
	}
}

ChangeNumbers NumberStore::unchanged() const noexcept {
	const auto number = unchangedAt(_clock->now());
	return ChangeNumbers { .transform = number, .render = number };
}

bool NumberStore::mayBeNewer(ref<const HierarchyComponent> component_, const ChangeNumber seen_) noexcept {
	return component_._numbers != nullptr && NumberPage::of(*component_._numbers).newest > seen_.value;
}

u32 NumberStore::pageCount() const noexcept {
	return static_cast<u32>(_pages.size());
}

u32 NumberStore::collect(
	const u32 page_,
	const ChangeNumber seen_,
	const ChangeNumber now_,
	const std::span<NumberHit> out_
) const noexcept {
	if (now_.value <= seen_.value) {
		return 0u;
	}

	const auto maxAge = static_cast<u32>(
		std::min<u64>(now_.value - seen_.value - 1uLL, std::numeric_limits<u32>::max())
	);
	const auto& page = *_pages[page_];
	if (page.newest <= seen_.value) {
		return 0u;
	}

	u32 count = 0u;
	for (u32 group = 0u; group < NumberPage::groupCount; ++group) {
		if (page.live[group] == 0u) {
			continue;
		}

		const auto first = group * NumberPage::groupSize;
		const auto newer = newerIn(&page.numbers[first], static_cast<u32>(now_.value), maxAge);
		const auto transform = withChildren(page, group, newer.transform & page.live[group]);
		for (auto hits = transform | (newer.render & page.live[group]); hits != 0u; hits &= hits - 1u) {
			const auto bit = static_cast<u32>(std::countr_zero(hits));
			out_[count] = NumberHit {
				.component = page.components[first + bit],
				.kinds = ChangeKinds {
					.transform = ((transform >> bit) & 1u) != 0u,
					.render = ((newer.render >> bit) & 1u) != 0u
				},
				.shared = ((page.shared[group] >> bit) & 1u) != 0u
			};
			++count;
		}
	}
	return count;
}

/**/

namespace {
	u32 placeOf(ref<const NumberPage> page_, const ptr<const ChangeNumbers> numbers_) noexcept {
		return static_cast<u32>(numbers_ - page_.numbers.data());
	}

	u32 depthOf(ref<const HierarchyComponent> component_) noexcept {
		u32 depth = 0u;
		for (auto parent = component_.getParentComponent(); parent != nullptr; parent = parent->getParentComponent()) {
			++depth;
		}
		return depth;
	}

	u32 withChildren(ref<const NumberPage> page_, const u32 group_, const u32 transform_) noexcept {
		const auto last = page_.last[group_];
		const auto* const parents = &page_.parents[group_ * NumberPage::groupSize];

		auto transform = transform_;
		for (auto open = transform_ & ~last; open != 0u;) {
			const auto from = static_cast<u32>(std::countr_zero(open));
			const auto to = from + static_cast<u32>(std::countr_zero(last >> from));
			for (auto at = from + 1u; at <= to; ++at) {
				transform |= ((transform >> (at - parents[at])) & 1u) << at;
			}
			open &= ~((2u << to) - 1u);
		}
		return transform;
	}

	NewerMasks newerIn(const ptr<const ChangeNumbers> group_, const u32 now_, const u32 maxAge_) noexcept {
		const auto now = _mm_set1_epi32(static_cast<int>(now_));
		// SSE2 compares signed only, so both sides are shifted by half the range.
		const auto bias = _mm_set1_epi32(std::numeric_limits<int>::min());
		const auto limit = _mm_xor_si128(_mm_set1_epi32(static_cast<int>(maxAge_)), bias);

		NewerMasks older {};
		for (u32 at = 0u; at < NumberPage::groupSize; at += 4u) {
			const auto low = _mm_loadu_si128(reinterpret_cast<ptr<const __m128i>>(group_ + at));
			const auto high = _mm_loadu_si128(reinterpret_cast<ptr<const __m128i>>(group_ + at + 2u));
			const auto olderLow = _mm_cmpgt_epi32(_mm_xor_si128(_mm_sub_epi32(now, low), bias), limit);
			const auto olderHigh = _mm_cmpgt_epi32(_mm_xor_si128(_mm_sub_epi32(now, high), bias), limit);

			const auto first = _mm_castsi128_ps(olderLow);
			const auto second = _mm_castsi128_ps(olderHigh);
			const auto transform = _mm_movemask_ps(_mm_shuffle_ps(first, second, _MM_SHUFFLE(2, 0, 2, 0)));
			const auto render = _mm_movemask_ps(_mm_shuffle_ps(first, second, _MM_SHUFFLE(3, 1, 3, 1)));
			older.transform |= static_cast<u32>(transform) << at;
			older.render |= static_cast<u32>(render) << at;
		}
		return NewerMasks { .transform = ~older.transform, .render = ~older.render };
	}
}
