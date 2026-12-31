#include "NumberStore.hpp"

#include <emmintrin.h>
#include <Engine.Common/__macro.hpp>

#include "Prefetch.hpp"
#include "../Actor/ComponentRange.hpp"
#include "../Component/HierarchyComponent.hpp"

import Engine.Asserts;
import Engine.Common;
import Engine.Reflect;
import std;

using namespace hg::engine::acs;
using namespace hg;

namespace {
	struct Member {
	public:
		ptr<HierarchyComponent> component = nullptr;
		StoredNumber transform = 0u;
		StoredNumber value = 0u;
		u32 depth = 0u;
		u8 toParent = 0u;
	};

	// A refresh may run beside every access to a number that has a place.
	[[nodiscard]] StoredNumber load(ref<StoredNumber> number_) noexcept;

	/** @returns `number_`, or `unchangedAt(now_)` if it is too old to matter; `written_` is when it was last exact */
	[[nodiscard]] StoredNumber aged(const StoredNumber number_, const ChangeNumber written_, const ChangeNumber now_) noexcept;

	[[nodiscard]] u32 placeOf(ref<const NumberPage> page_, const ptr<const StoredNumber> number_) noexcept;

	[[nodiscard]] u32 depthOf(ref<const HierarchyComponent> component_) noexcept;

	/** @returns `transform_` with the places added whose parent changed */
	[[nodiscard]] u32 withChildren(ref<const NumberPage> page_, const u32 group_, const u32 transform_) noexcept;

	/** `isNewer` for one kind of a group: a number is newer if its age is at most `maxAge_`. */
	[[nodiscard]] u32 newerIn(const ptr<const StoredNumber> half_, const u32 now_, const u32 maxAge_) noexcept;
}

NumberStore::NumberStore(
	ref<const ChangeClock> clock_,
	const DomainId domain_,
	ref<ChangeReaders> readers_
) noexcept :
	_clock(&clock_),
	_offset(turnOf(domain_)),
	_readers(readers_) {}

NumberStore::Run NumberStore::claim(
	const std::span<const ptr<HierarchyComponent>> components_,
	const bool shared_
) noexcept {
	const auto count = static_cast<u32>(components_.size());
	::hg::assertd(count != 0u && count <= NumberPage::groupSize);

	while (true) {
		auto slabSize = std::size_t { 0uLL };
		const auto run = withLock(_lck, [&]() -> Opt<Run> {
			for (auto& index = _firstFree[count - 1u];; ++index) {
				if (index == _pages.size()) {
					if (_spare.empty()) {
						// 1, 3, 7, 15, 15, ... pages, so that small domains stay small. The alignment costs one page more.
						slabSize = (2uLL << std::min(_slabs.size(), 3uLL)) - 1uLL;
						return None;
					}

					auto& page = _spare.front();
					page.clock = _clock;
					page.index = pageCount();
					page.newestIn.fill(unchanged());
					for (auto& numbers : page.numbers) {
						numbers.fill(unchanged());
					}
					_pages.emplace_back(&page);
					_pageCount.store(pageCount(), std::memory_order::relaxed);
					_spare = _spare.subspan(1uLL);
				}

				auto& page = *_pages[index];
				for (u32 group = 0u; group < NumberPage::groupCount; ++group) {
					auto starts = ~page.live[group];
					for (u32 length = 1u; length < count; ++length) {
						starts &= starts >> 1u;
					}
					if (starts == 0u) {
						continue;
					}

					const auto bit = static_cast<u32>(std::countr_zero(starts));
					const auto places = (~0u >> (NumberPage::groupSize - count)) << bit;
					page.live[group] |= places;
					page.shared[group] = shared_ ? page.shared[group] | places : page.shared[group] & ~places;
					page.last[group] = (page.last[group] & ~places) | (shared_ ? places : 1u << (bit + count - 1u));
					// The place may receive a number from another page; none is newer than the clock.
					page.raise(group, _clock->now());
					const auto first = group * NumberPage::groupSize + bit;
					::hg::CopyTo(components_, page.components.begin() + first);
					markWanted(page, first, components_);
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

void NumberStore::mark(ref<NumberPage> page_, const u32 place_, const KindReaders wanted_) noexcept {
	const auto group = place_ / NumberPage::groupSize;
	const auto bit = place_ % NumberPage::groupSize;
	_masked |= wanted_.transform | wanted_.value;
	for (auto rest = wanted_.transform | wanted_.value; rest != 0u; rest &= rest - 1u) {
		const auto reader = static_cast<u32>(std::countr_zero(rest));
		auto& masks = _masks[reader];
		if (masks.size() <= page_.index) {
			masks.resize(page_.index + 1uLL);
		}

		masks[page_.index].want(
			group,
			bit,
			ChangeKinds {
				.transform = ((wanted_.transform >> reader) & 1u) != 0u,
				.value = ((wanted_.value >> reader) & 1u) != 0u
			}
		);
	}
}

void NumberStore::markWanted(
	ref<NumberPage> page_,
	const u32 place_,
	const std::span<const ptr<HierarchyComponent>> components_
) noexcept {
	// Under the store lock: a new reader is found here, or its `fill` finds the places.
	if (not _readers.any()) {
		return;
	}

	std::array<KindReaders, NumberPage::groupSize> wanted {};
	_readers.wantedBy(components_, std::span { wanted }.first(components_.size()));
	for (u32 at = 0u; at < components_.size(); ++at) {
		mark(page_, place_ + at, wanted[at]);
	}
}

void NumberStore::vacate(ref<NumberPage> page_, const u32 group_, const u32 places_) noexcept {
	withLock(_lck, [&] {
		page_.live[group_] &= ~places_;
		for (auto rest = places_; rest != 0u; rest &= rest - 1u) {
			page_.components[group_ * NumberPage::groupSize + static_cast<u32>(std::countr_zero(rest))] = nullptr;
		}
		for (auto readers = _masked; readers != 0u; readers &= readers - 1u) {
			auto& masks = _masks[std::countr_zero(readers)];
			if (page_.index < masks.size()) {
				masks[page_.index].drop(group_, places_);
			}
		}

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
	const StoredNumber transform_,
	const StoredNumber value_
) noexcept {
	// A copy starts a new interval on its page, so it must not bring more age than a refreshed number has.
	const auto now = page_.clock->now();
	auto& numbers = page_.numbers[place_ / NumberPage::groupSize];
	const auto bit = place_ % NumberPage::groupSize;
	std::atomic_ref { numbers[bit] }.store(aged(transform_, now, now), std::memory_order::relaxed);
	std::atomic_ref { numbers[NumberPage::groupSize + bit] }.store(aged(value_, now, now), std::memory_order::relaxed);
	component_._numbers = &numbers[bit];
}

void NumberStore::refresh(ref<NumberPage> page_, const ChangeNumber written_, const ChangeNumber now_) noexcept {
	const auto age = [&](ref<StoredNumber> number_) {
		auto stored = std::atomic_ref { number_ };
		auto current = stored.load(std::memory_order::relaxed);
		if (const auto next = aged(current, written_, now_); next != current) {
			// A failed exchange means a writer stored a fresh number meanwhile.
			stored.compare_exchange_strong(current, next, std::memory_order::relaxed);
		}
	};

	std::ranges::for_each(page_.newestIn, age);
	for (auto& numbers : page_.numbers) {
		std::ranges::for_each(numbers, age);
	}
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

	const auto [page, group, bit] = claim(std::span { source.components }.subspan(first, count), false);
	const auto to = group * NumberPage::groupSize + bit;
	for (u32 at = 0u; at < count; ++at) {
		auto* const component = source.components[first + at];
		page.parents[to + at] = source.parents[first + at];
		auto& numbers = source.numbers[(first + at) / NumberPage::groupSize];
		const auto moved = (first + at) % NumberPage::groupSize;
		place(page, to + at, *component, load(numbers[moved]), load(numbers[NumberPage::groupSize + moved]));
	}
	from_.vacate(
		source,
		first / NumberPage::groupSize,
		(~0u >> (NumberPage::groupSize - count)) << from
	);
	return true;
}

Opt<NumberStore::Run> NumberStore::extend(ref<const HierarchyComponent> parent_, ref<HierarchyComponent> component_) {
	auto& page = NumberPage::of(*parent_._numbers);
	const auto place = placeOf(page, parent_._numbers);
	const auto group = place / NumberPage::groupSize;
	const auto from = place % NumberPage::groupSize;

	return withLock(_lck, [&]() -> Opt<Run> {
		const auto last = from + static_cast<u32>(std::countr_zero(page.last[group] >> from));
		const auto bit = last + 1u;
		if (bit == NumberPage::groupSize || ((page.live[group] >> bit) & 1u) != 0u) {
			return None;
		}

		page.live[group] |= 1u << bit;
		page.shared[group] &= ~(1u << bit);
		page.last[group] = (page.last[group] & ~(1u << last)) | (1u << bit);
		page.raise(group, _clock->now());
		const auto at = group * NumberPage::groupSize + bit;
		page.components[at] = &component_;
		markWanted(page, at, std::span { &page.components[at], 1uLL });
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

void NumberStore::acquire(
	ref<HierarchyComponent> component_,
	const StoredNumber transform_,
	const StoredNumber value_,
	const bool shared_
) {
	::hg::assertd(component_._numbers == nullptr);

	const ptr<HierarchyComponent> component = &component_;
	const auto [page, group, bit] = claim(std::span { &component, 1uLL }, shared_);
	const auto at = group * NumberPage::groupSize + bit;
	page.parents[at] = 0u;
	place(page, at, component_, transform_, value_);
}

void NumberStore::acquire(const ComponentRange components_, const ptr<NumberStore> from_) {
	const auto numbersOf = [this](ref<const HierarchyComponent> component_) {
		return component_._numbers != nullptr ?
			Member {
				.transform = load(*component_._numbers), .value = load(component_._numbers[NumberPage::groupSize])
			} :
			Member { .transform = unchanged(), .value = unchanged() };
	};

	const auto count = static_cast<u32>(components_.size());
	if (count == 0u) {
		return;
	}

	if (count > NumberPage::groupSize) {
		Vector<Member> numbers {};
		numbers.reserve(count);
		for (const auto* const component : components_) {
			numbers.push_back(numbersOf(*component));
		}
		if (from_ != nullptr) {
			from_->release(components_);
		}
		for (u32 done = 0u; done < count;) {
			const auto part = std::min(count - done, NumberPage::groupSize);
			std::array<ptr<HierarchyComponent>, NumberPage::groupSize> claimed {};
			::hg::CopyTo(components_.begin() + done, components_.begin() + done + part, claimed.begin());
			const auto [page, group, bit] = claim(std::span { claimed }.first(part), true);
			for (u32 at = 0u; at < part; ++at, ++done) {
				const auto& member = numbers[done];
				const auto to = group * NumberPage::groupSize + bit + at;
				place(page, to, *components_.begin()[done], member.transform, member.value);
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
		auto member = numbersOf(*component);
		member.component = component;
		member.depth = count > 1u ? depthOf(*component) : 0u;
		members[filled++] = member;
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

	std::array<ptr<HierarchyComponent>, NumberPage::groupSize> claimed {};
	std::ranges::transform(members, claimed.begin(), &Member::component);
	const auto [page, group, bit] = claim(std::span { claimed }.first(count), shared);
	for (auto at = group * NumberPage::groupSize + bit; const auto& member : members) {
		page.parents[at] = member.toParent;
		place(page, at++, *member.component, member.transform, member.value);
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
		acquire(component_, unchanged(), unchanged(), true);
		return;
	}

	if (components_.size() <= NumberPage::groupSize) {
		if (const auto run = extend(*parent, component_); run.has_value()) {
			const auto at = run->group * NumberPage::groupSize + run->bit;
			run->page.parents[at] = static_cast<u8>(at - placeOf(run->page, parent->_numbers));
			place(run->page, at, component_, unchanged(), unchanged());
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

StoredNumber NumberStore::unchanged() const noexcept {
	return unchangedAt(_clock->now());
}

bool NumberStore::hasPlace(ref<const HierarchyComponent> component_) noexcept {
	return component_._numbers != nullptr;
}

void NumberStore::refresh(const ChangeNumber now_) noexcept {
	const auto first = (now_.value % ageInterval + ageInterval - _offset) % ageInterval;
	if (first >= _pageCount.load(std::memory_order::relaxed)) {
		return;
	}

	withLock(_lck, [&] {
		for (auto page = first; page < _pages.size(); page += ageInterval) {
			refresh(*_pages[page], now_, now_);
		}
	});
}

void NumberStore::refreshAll(const ChangeNumber written_, const ChangeNumber now_) noexcept {
	withLock(_lck, [&] {
		for (auto* const page : _pages) {
			refresh(*page, written_, now_);
		}
	});
}

u32 NumberStore::pageCount() const noexcept {
	return static_cast<u32>(_pages.size());
}

void NumberStore::fill(const ChangeReaderId reader_, const std::span<const ChangeWish> wishes_) {
	const auto index = static_cast<u32>(reader_);
	auto& masks = _masks[index];
	const auto pages = withLock(_lck, [&] {
		masks.assign(_pages.size(), ReaderMask {});
		_masked |= 1u << index;
		return pageCount();
	});

	// The reader is in the table: places claimed from here on carry their bit, so the lock can go between two pages.
	for (u32 page = 0u; page < pages; ++page) {
		withLock(_lck, [&] {
			for (u32 group = 0u; group < NumberPage::groupCount; ++group) {
				for (auto rest = _pages[page]->live[group]; rest != 0u; rest &= rest - 1u) {
					const auto bit = static_cast<u32>(std::countr_zero(rest));
					const auto* const meta =
						_pages[page]->components[group * NumberPage::groupSize + bit]->getMetaClass();
					masks[page].want(group, bit, ChangeReaders::wantedOf(wishes_, *meta));
				}
			}
		});
	}
}

void NumberStore::drop(const ChangeReaderId reader_) noexcept {
	const auto index = static_cast<u32>(reader_);
	withLock(_lck, [&] {
		_masked &= ~(1u << index);
		_masks[index].clear();
	});
}

ChangeKinds NumberStore::wantedBy(
	const ChangeReaderId reader_,
	ref<const HierarchyComponent> component_
) const noexcept {
	if (component_._numbers == nullptr) {
		return ChangeKinds {};
	}

	const auto& page = NumberPage::of(*component_._numbers);
	const auto& masks = _masks[static_cast<u32>(reader_)];
	if (page.index >= masks.size()) {
		return ChangeKinds {};
	}

	const auto place = placeOf(page, component_._numbers);
	const auto group = place / NumberPage::groupSize;
	const auto bit = place % NumberPage::groupSize;
	return ChangeKinds {
		.transform = ((masks[page.index].transform[group] >> bit) & 1u) != 0u,
		.value = ((masks[page.index].value[group] >> bit) & 1u) != 0u
	};
}

u32 NumberStore::collect(
	const u32 page_,
	const ChangeNumber seen_,
	const ChangeNumber now_,
	const std::span<NumberHit> out_,
	const ChangeReaderId reader_
) const noexcept {
	// Signed: a new reader has seen a number from before the clock started.
	if (static_cast<std::int64_t>(now_.value - seen_.value) <= 0) {
		return 0u;
	}

	// Numbers older than the window were refreshed and cannot tell anymore what changed.
	const auto behind = now_.value - seen_.value;
	const auto all = behind > changeWindow + 1uLL;

	// Also ahead of a skipped page: its `newest` is a miss of its own.
	if (page_ + 1u < _pages.size()) {
		prefetch(_pages[page_ + 1u], 2u);
	}

	const auto& page = *_pages[page_];
	if (not all && page.newest <= seen_.value) {
		return 0u;
	}

	const auto open = ((1u << NumberPage::groupCount) - 1u) & (all ? ~0u : newerIn(
		page.newestIn.data(),
		static_cast<u32>(now_.value),
		static_cast<u32>(behind - 1uLL)
	));

	ptr<const ReaderMask> masks = nullptr;
	if (page_ < _masks[static_cast<u32>(reader_)].size()) {
		masks = &_masks[static_cast<u32>(reader_)][page_];
		prefetch(masks, (sizeof(ReaderMask) + CACHE_LINE_SIZE - 1uLL) / CACHE_LINE_SIZE);
	}
	// A page has few groups: all changed ones are fetched before the first is searched.
	// Not the hits' pointers: they lie in sequence when much changed, and asking for each cost more than it gained.
	for (auto rest = open; rest != 0u; rest &= rest - 1u) {
		prefetch(&page.numbers[std::countr_zero(rest)], sizeof(NumberPage::GroupNumbers) / CACHE_LINE_SIZE);
	}

	u32 count = 0u;
	for (auto rest = open; rest != 0u; rest &= rest - 1u) {
		const auto group = static_cast<u32>(std::countr_zero(rest));
		if (page.live[group] == 0u) {
			continue;
		}

		// Shared places pass: the walk over their actor drops what is unwanted.
		const auto wantTransform = page.shared[group] | (masks != nullptr ? masks->transform[group] : 0u);
		const auto wantValue = page.shared[group] | (masks != nullptr ? masks->value[group] : 0u);
		if (((wantTransform | wantValue) & page.live[group]) == 0u) {
			continue;
		}

		const auto first = group * NumberPage::groupSize;
		const auto newer = [&](const u32 offset_) {
			return all ? ~0u : newerIn(
				page.numbers[group].data() + offset_,
				static_cast<u32>(now_.value),
				static_cast<u32>(behind - 1uLL)
			);
		};
		const auto value = newer(NumberPage::groupSize) & wantValue;
		// Spread to the children first: an unwanted parent may have moved a wanted one.
		const auto transform = withChildren(page, group, newer(0u) & page.live[group]) & wantTransform;
		for (auto hits = transform | (value & page.live[group]); hits != 0u; hits &= hits - 1u) {
			const auto bit = static_cast<u32>(std::countr_zero(hits));
			out_[count] = NumberHit {
				.component = page.components[first + bit],
				.kinds = ChangeKinds {
					.transform = ((transform >> bit) & 1u) != 0u,
					.value = ((value >> bit) & 1u) != 0u
				},
				.shared = ((page.shared[group] >> bit) & 1u) != 0u
			};
			++count;
		}
	}
	return count;
}

ref<const NumberPage> NumberStore::debugPage(const u32 page_) const noexcept {
	return *_pages[page_];
}

ref<NumberPage> NumberStore::debugPage(const u32 page_) noexcept {
	return *_pages[page_];
}

/**/

namespace {
	StoredNumber load(ref<StoredNumber> number_) noexcept {
		return std::atomic_ref { number_ }.load(std::memory_order::relaxed);
	}

	StoredNumber aged(const StoredNumber number_, const ChangeNumber written_, const ChangeNumber now_) noexcept {
		const auto age = static_cast<StoredNumber>(written_.value - number_) + (now_.value - written_.value);
		return age > changeWindow + 1uLL ? unchangedAt(now_) : number_;
	}

	u32 placeOf(ref<const NumberPage> page_, const ptr<const StoredNumber> number_) noexcept {
		const auto offset = page_.offsetOf(number_);
		constexpr auto perGroup = 2u * NumberPage::groupSize;
		return offset / perGroup * NumberPage::groupSize + offset % perGroup;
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

	u32 newerIn(const ptr<const StoredNumber> half_, const u32 now_, const u32 maxAge_) noexcept {
		static_assert(sizeof(StoredNumber) == 2uLL);
		const auto load = [half_](const u32 at_) {
			return _mm_loadu_si128(reinterpret_cast<ptr<const __m128i>>(half_ + at_));
		};

		// SSE2 has no unsigned compare: the saturated difference is zero for an age within the range.
		const auto now = _mm_set1_epi16(static_cast<short>(now_));
		const auto limit = _mm_set1_epi16(static_cast<short>(maxAge_));
		const auto eight = [&](const u32 at_) {
			const auto above = _mm_subs_epu16(_mm_sub_epi16(now, load(at_)), limit);
			return _mm_cmpeq_epi16(above, _mm_setzero_si128());
		};
		const auto low = _mm_movemask_epi8(_mm_packs_epi16(eight(0u), eight(8u)));
		const auto high = _mm_movemask_epi8(_mm_packs_epi16(eight(16u), eight(24u)));
		return static_cast<u32>(low) | (static_cast<u32>(high) << 16u);
	}
}
