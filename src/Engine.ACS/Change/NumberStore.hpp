#pragma once

#include "ChangeClock.hpp"
#include "ChangeNumber.hpp"
#include "ChangeReaders.hpp"
#include "NumberHit.hpp"
#include "NumberPage.hpp"
#include "ReaderMask.hpp"
#include "../Handle/Handle.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg {
	class ComponentRange;
	class HierarchyComponent;
}

namespace hg::engine::acs {
	/**
	 * Change numbers of the components of one domain, packed so that a reader scans them without opening an actor.
	 * Places are given and released from any thread, for one actor at a time, also while another one refreshes.
	 * Reading the pages needs a sync point.
	 */
	class NumberStore {
	private:
		struct Run {
		public:
			ref<NumberPage> page;
			u32 group;
			// First place in the group.
			u32 bit;
		};

	public:
		explicit NumberStore(
			ref<const ChangeClock> clock_,
			const DomainId domain_ = DomainId {},
			const ptr<ChangeReaders> readers_ = nullptr
		) noexcept;

	private:
		ptr<const ChangeClock> _clock;
		// Turn of the first page.
		u32 _offset;

		// Actors of one domain may change their components in parallel.
		concurrent::SpinMutex _lck;
		// shortcut: pages stay until the domain goes, free empty ones once a domain shrinks for good
		Vector<ptr<NumberPage>> _pages;
		// Several pages each: the heap pays the alignment once per allocation.
		Vector<Vector<NumberPage>> _slabs;
		std::span<NumberPage> _spare;
		// Size of `_pages`, to tell without the lock that none of them is due.
		std::atomic<u32> _pageCount { 0u };
		// Entry `n - 1`: no page before this one has `n` neighbouring free places.
		std::array<u32, NumberPage::groupSize> _firstFree {};
		const ptr<ChangeReaders> _readers;
		// Per reader and page. Beside the pages: a new reader does not change them.
		std::array<Vector<ReaderMask>, ChangeReaders::capacity> _masks {};
		// Readers that have masks here.
		u32 _masked = 0u;

	private:
		// Marks a neighbouring place as live for each component. Shared ones form no run.
		// Fatal without memory, the callers hold numbers that have no place meanwhile.
		[[nodiscard]] Run claim(const std::span<const ptr<HierarchyComponent>> components_, const bool shared_) noexcept;

		// Under the lock.
		void mark(ref<NumberPage> page_, const u32 place_, const KindReaders wanted_) noexcept;

		// Under the lock. One component per place from `place_` on.
		void markWanted(
			ref<NumberPage> page_,
			const u32 place_,
			const std::span<const ptr<HierarchyComponent>> components_
		) noexcept;

		// Another thread may take the places afterwards.
		void vacate(ref<NumberPage> page_, const u32 group_, const u32 places_) noexcept;

		// The place must be claimed.
		static void place(
			ref<NumberPage> page_,
			const u32 place_,
			ref<HierarchyComponent> component_,
			const StoredNumber transform_,
			const StoredNumber render_
		) noexcept;

		static void refresh(ref<NumberPage> page_, const ChangeNumber written_, const ChangeNumber now_) noexcept;

		// Gives the places of neighbours back together.
		void releaseAll(const auto& components_) noexcept;

		// Takes over the run of an actor as it is; false if they do not share one.
		[[nodiscard]] bool moveRun(const ComponentRange components_, ref<NumberStore> from_);

		// Adds the place behind the run of `parent_`, if it is free.
		[[nodiscard]] Opt<Run> extend(ref<const HierarchyComponent> parent_, ref<HierarchyComponent> component_);

		[[nodiscard]] bool isShared(ref<const HierarchyComponent> component_) noexcept;

	public:
		/**
		 * Gives the component a place; its address must stay until `rebind` or `release`.
		 *
		 * @param shared_ whether only its actor tells which components a change concerns
		 */
		void acquire(
			ref<HierarchyComponent> component_,
			const StoredNumber transform_,
			const StoredNumber render_,
			const bool shared_
		);

		/**
		 * Gives all components of an actor places, together if possible. Numbers they have already move along.
		 * No other thread may write to the actor meanwhile.
		 *
		 * @param from_ store of the places they have, if any
		 */
		void acquire(const ComponentRange components_, const ptr<NumberStore> from_);

		/**
		 * Gives a component that joined its actor a place, and moves the others only if they would not stay together.
		 * No other thread may write to the actor meanwhile.
		 *
		 * @param components_ all components of the actor, with the new one
		 */
		void append(ref<HierarchyComponent> component_, const ComponentRange components_);

		/** Later writes through the component record nothing. No-op without a place. */
		void release(ref<HierarchyComponent> component_) noexcept;

		/** Like `release` for each component, but the places of neighbours go together. */
		void release(const ComponentRange components_) noexcept;

		/**
		 * Takes the places of components that left their actor. No other thread may write to the actor meanwhile.
		 *
		 * @param rest_ the components that stay
		 */
		void release(const std::span<const ptr<HierarchyComponent>> components_, const ComponentRange rest_);

		/**
		 * Call it after an actor moved in memory. Later writes through the old addresses record nothing.
		 *
		 * @param components_ at the new address
		 * @param distance_ from the old to the new address, in bytes
		 */
		static void rebind(const ComponentRange components_, const std::ptrdiff_t distance_) noexcept;

		/** @returns a number that is not newer for any reader within the window */
		[[nodiscard]] StoredNumber unchanged() const noexcept;

		[[nodiscard]] static bool hasPlace(ref<const HierarchyComponent> component_) noexcept;

		/**
		 * A page is refreshed when `now % interval_` is its turn.
		 * The stride is odd, so ids run through all turns, and near 0.618 of the interval, so consecutive ids lie far apart.
		 */
		[[nodiscard]] constexpr static u32 turnOf(
			const u32 page_,
			const DomainId domain_,
			const u32 interval_ = ageInterval
		) noexcept {
			const auto stride = static_cast<u32>(interval_ * 0.618) | 1u;
			return (page_ + std::to_underlying(domain_) * stride) % interval_;
		}

		/**
		 * Refreshes the pages whose turn it is, so no stored number gets old enough to look new again.
		 * Call it after each step of the clock. Components may be created and written beside it, but a write that
		 * overlaps the step of the clock may keep the closed number.
		 */
		void refresh(const ChangeNumber now_) noexcept;

		/** Refreshes all pages after the clock jumped from `written_`; the clock must rest. */
		void refreshAll(const ChangeNumber written_, const ChangeNumber now_) noexcept;

		[[nodiscard]] u32 pageCount() const noexcept;

		/** Rewrites what a new reader wants of all places. */
		void fill(const ChangeReaderId reader_, const std::span<const ChangeWish> wishes_);

		/** Forgets a reader that left the table, so that no place carries its bit any more. */
		void drop(const ChangeReaderId reader_) noexcept;

		/** Sync points only: no writer runs. */
		[[nodiscard]] ChangeKinds wantedBy(
			const ChangeReaderId reader_,
			ref<const HierarchyComponent> component_
		) const noexcept;

		/**
		 * Sync points only: no writer runs.
		 *
		 * @returns the count of entries written to `out_`, which must hold `NumberPage::capacity`
		 */
		[[nodiscard]] u32 collect(
			const u32 page_,
			const ChangeNumber seen_,
			const ChangeNumber now_,
			const std::span<NumberHit> out_,
			const Opt<ChangeReaderId> reader_ = None
		) const noexcept;

	public:
		/** Test-only. */
		[[nodiscard]] ref<const NumberPage> debugPage(const u32 page_) const noexcept;

		/** @returns the readers that have masks here */
		[[nodiscard]] u32 debugMasked() const noexcept { return _masked; }
	};
}
