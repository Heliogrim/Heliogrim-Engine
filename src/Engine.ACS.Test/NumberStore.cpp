#include "pch.h"

/**/

import Engine.ACS;
import Engine.Common;
import Engine.Core;
import Engine.Reflect;
import std;

using namespace hg::engine::acs;
using namespace hg;

namespace hg::test {
	namespace {
		class NumberStoreTest :
			public ::testing::Test {
		protected:
			// One actor that changes while a test runs.
			struct Family {
				Vector<uptr<HierarchyComponent>> components {};
				CompactSet<ptr<HierarchyComponent>> set {};
				ptr<NumberStore> store = nullptr;
			};

			struct Change {
				bool operator==(ref<const Change>) const = default;

				ptr<const HierarchyComponent> component;
				bool transform;
				bool value;
			};

		protected:
			ChangeClock _clock {};
			ChangeReaders _readers {};
			// Wants everything the tests write.
			const ChangeReaderId _reader = _readers.add(
				std::array { ChangeWish::of<HierarchyComponent>({ .transform = true, .value = true }) }
			).id;
			NumberStore _store { _clock, DomainId {}, _readers };

		protected:
			void acquire(ref<const Vector<uptr<HierarchyComponent>>> family_, const ptr<NumberStore> from_ = nullptr) {
				CompactSet<ptr<HierarchyComponent>> set {};
				// Children first: the order of the set must not matter.
				for (const auto& entry : family_ | std::views::reverse) {
					set.insert(entry.get());
				}
				_store.acquire(ComponentRange::dynamic(set), from_);
			}

			void acquire(ref<HierarchyComponent> component_, const StoredNumber transform_, const StoredNumber value_) {
				_store.acquire(component_, transform_, value_, false);
			}

			static void grow(ref<Family> family_, const size_t parent_) {
				auto* const parent = family_.components.empty() ? nullptr : family_.components[parent_].get();
				auto* const added = family_.components.emplace_back(component(parent)).get();
				family_.set.insert(added);
				family_.store->append(*added, ComponentRange::dynamic(family_.set));
			}

			static void removeBranch(ref<Family> family_, const size_t top_) {
				const auto* const top = family_.components[top_].get();
				Vector<ptr<HierarchyComponent>> gone {};
				for (const auto& entry : family_.components) {
					if (isBelow(entry.get(), top)) {
						gone.push_back(entry.get());
						family_.set.erase(entry.get());
					}
				}
				family_.store->release(gone, ComponentRange::dynamic(family_.set));
				std::erase_if(
					family_.components,
					[&gone](const auto& entry_) { return std::ranges::contains(gone, entry_.get()); }
				);
			}

			static void move(ref<Family> family_, const ptr<NumberStore> target_) {
				target_->acquire(ComponentRange::dynamic(family_.set), family_.store);
				family_.store = target_;
			}

			static void setValue(ref<HierarchyComponent> component_) {
				struct Access :
					HierarchyComponent {
					using HierarchyComponent::mark;
				};
				(component_.*&Access::mark<engine::acs::ChangeKind::eValue>)();
			}

			[[nodiscard]] static bool isBelow(ptr<const HierarchyComponent> component_, const ptr<const HierarchyComponent> above_) {
				while (component_ != nullptr && component_ != above_) {
					component_ = component_->getParentComponent();
				}
				return component_ != nullptr;
			}

			// What a reader of the last number finds in an actor after these writes; a large one is left to its actor.
			static void expectChanges(
				ref<Vector<Change>> expected_,
				ref<const Family> family_,
				const ptr<const HierarchyComponent> transform_,
				const ptr<const HierarchyComponent> value_ = nullptr
			) {
				const auto large = family_.components.size() > NumberPage::groupSize;
				for (const auto& entry : family_.components) {
					const auto transform = large ? entry.get() == transform_ : isBelow(entry.get(), transform_);
					const auto value = entry.get() == value_;
					if (transform || value) {
						expected_.push_back({ entry.get(), transform, value });
					}
				}
			}

			// Compares without order.
			void expectFound(
				const std::span<const ptr<NumberStore>> stores_,
				const ChangeNumber now_,
				Vector<Change> expected_
			) {
				Vector<Change> found {};
				for (auto* const store : stores_) {
					for (u32 page = 0u; page < store->pageCount(); ++page) {
						std::array<NumberHit, NumberPage::capacity> hits;
						const auto count = store->collect(page, ChangeNumber { now_.value - 1uLL }, now_, hits, _reader);
						for (const auto& hit : std::span { hits }.first(count)) {
							found.push_back({ hit.component, hit.kinds.transform, hit.kinds.value });
						}
					}
				}
				std::ranges::sort(found, std::ranges::less {}, &Change::component);
				std::ranges::sort(expected_, std::ranges::less {}, &Change::component);
				ASSERT_EQ(found, expected_);
			}

			// All changes since the last advance; none of them may need the actor.
			[[nodiscard]] Vector<Change> changes(const u32 page_ = 0u) {
				Vector<Change> result {};
				for (const auto& hit : collect(page_, ChangeNumber { _clock.now().value - 1uLL }, _clock.now())) {
					EXPECT_FALSE(hit.shared);
					result.push_back({ hit.component, hit.kinds.transform, hit.kinds.value });
				}
				return result;
			}

			[[nodiscard]] Vector<NumberHit> collect(const u32 page_, const ChangeNumber seen_, const ChangeNumber now_) {
				Vector<NumberHit> hits(NumberPage::capacity);
				hits.resize(_store.collect(page_, seen_, now_, hits, _reader));
				return hits;
			}

		protected:
			[[nodiscard]] static uptr<HierarchyComponent> component(const ptr<HierarchyComponent> parent_ = nullptr) {
				const auto nobody = CachedActorPointer { invalid_actor_guid, nullptr };
				return make_uptr<HierarchyComponent>(generate_component_guid(), CachedActorPointer { nobody }, clone(parent_));
			}

			// Entry `n` is the parent of component `n + 1`.
			[[nodiscard]] static Vector<uptr<HierarchyComponent>> family(const std::span<const u32> parents_) {
				Vector<uptr<HierarchyComponent>> result {};
				result.push_back(component());
				for (const auto parent : parents_) {
					result.push_back(component(result[parent].get()));
				}
				return result;
			}
		};
	}

	TEST_F(NumberStoreTest, CollectAgreesWithIsNewer) {
		// Ages around the window and the ends of the stored range.
		constexpr auto wrap = 1uLL << 16u;
		constexpr auto now = wrap + 5uLL;
		const std::array numbers {
			StoredNumber { 0u },
			StoredNumber { 1u },
			StoredNumber { 3u },
			StoredNumber { 5u },
			StoredNumber { 6u },
			static_cast<StoredNumber>(now - changeWindow + 1uLL),
			static_cast<StoredNumber>(now - changeWindow),
			static_cast<StoredNumber>(now - changeWindow - 1uLL),
			static_cast<StoredNumber>(now - changeWindow - 2uLL),
			std::numeric_limits<StoredNumber>::max()
		};
		_clock.debugStartAt(ChangeNumber { now });
		Vector<uptr<HierarchyComponent>> components {};
		// One per group, written after each step of the clock, so that every group is searched.
		Vector<ptr<HierarchyComponent>> tickers {};
		for (const auto transform : numbers) {
			for (const auto value : numbers) {
				if (components.size() % NumberPage::groupSize == 0u) {
					acquire(*components.emplace_back(component()), _store.unchanged(), _store.unchanged());
					tickers.push_back(components.back().get());
				}
				acquire(*components.emplace_back(component()), transform, value);
			}
		}

		// Numbers reach a page within the window only; the clock makes them old there.
		for (const auto passed : { 0uLL, 3uLL, u64 { changeWindow }, wrap - changeWindow - 2uLL, wrap }) {
			const auto at = now + passed;
			_clock.debugStartAt(ChangeNumber { at });
			// No refresh follows these jumps, so a group number may be too old for a raise to replace it.
			_store.debugPage(0u).newestIn.fill(static_cast<StoredNumber>(at - changeWindow - 1uLL));
			for (auto* const ticker : tickers) {
				setValue(*ticker);
			}
			for (const auto seen : {
				at - 1uLL,
				at - 3uLL,
				at,
				at - changeWindow,
				at - changeWindow - 1uLL,
				at - changeWindow - 2uLL,
				3uLL
			}) {
				const auto hits = collect(0u, ChangeNumber { seen }, ChangeNumber { at });

				auto next = hits.begin();
				for (const auto& entry : components) {
					const auto transform = isNewer(
						entry->transformChanged(),
						ChangeNumber { seen },
						ChangeNumber { at }
					);
					const auto value = isNewer(entry->valueChanged(), ChangeNumber { seen }, ChangeNumber { at });
					if (not transform && not value) {
						continue;
					}

					ASSERT_NE(next, hits.end());
					EXPECT_EQ(next->component, entry.get());
					EXPECT_EQ(next->kinds.transform, transform);
					EXPECT_EQ(next->kinds.value, value);
					++next;
				}
				EXPECT_EQ(next, hits.end());
			}
		}
	}

	TEST_F(NumberStoreTest, CarriedNumberIsFoundOnAnUnchangedPage) {
		const auto resident = component();
		_store.acquire(*resident, _store.unchanged(), _store.unchanged(), false);
		NumberStore source { _clock, DomainId {}, _readers };
		const auto moving = family({});
		CompactSet<ptr<HierarchyComponent>> set {};
		set.insert(moving.front().get());
		source.acquire(ComponentRange::dynamic(set), nullptr);
		static_cast<void>(_clock.advance());
		moving.front()->setLocalTransform(Transform({}, {}, math::vec3 { 2.F }));

		_store.acquire(ComponentRange::dynamic(set), &source);

		EXPECT_EQ(changes(), (Vector<Change> { { moving.front().get(), true, false } }));
	}

	TEST_F(NumberStoreTest, CarriedNumberIsFoundInAQuietGroup) {
		Vector<uptr<HierarchyComponent>> residents {};
		for (u32 at = 0u; at < NumberPage::groupSize; ++at) {
			acquire(*residents.emplace_back(component()), _store.unchanged(), _store.unchanged());
		}
		NumberStore source { _clock, DomainId {}, _readers };
		const auto moving = family(Vector<u32> { 0u });
		CompactSet<ptr<HierarchyComponent>> set {};
		set.insert(moving[0].get());
		set.insert(moving[1].get());
		source.acquire(ComponentRange::dynamic(set), nullptr);
		static_cast<void>(_clock.advance());
		moving.front()->setLocalTransform(Transform({}, {}, math::vec3 { 2.F }));

		_store.acquire(ComponentRange::dynamic(set), &source);

		EXPECT_EQ(changes(), (Vector<Change> { { moving[0].get(), true, false }, { moving[1].get(), true, false } }));
	}

	TEST_F(NumberStoreTest, ChangeOfOneGroupReportsNothingOfAnother) {
		Vector<uptr<HierarchyComponent>> components {};
		for (u32 at = 0u; at < NumberPage::capacity; ++at) {
			acquire(*components.emplace_back(component()), _store.unchanged(), _store.unchanged());
		}
		// Last place of the first group, first place of the last group, last place of the page.
		const std::array places { NumberPage::groupSize - 1u, NumberPage::capacity - NumberPage::groupSize,
			NumberPage::capacity - 1u };
		static_cast<void>(_clock.advance());
		for (const auto at : places) {
			setValue(*components[at]);
		}

		EXPECT_EQ(changes(), (Vector<Change> {
			{ components[places[0]].get(), false, true },
			{ components[places[1]].get(), false, true },
			{ components[places[2]].get(), false, true }
		}));

		static_cast<void>(_clock.advance());
		setValue(*components[places[1]]);

		EXPECT_EQ(changes(), (Vector<Change> { { components[places[1]].get(), false, true } }));
	}

	TEST_F(NumberStoreTest, ChangesAcrossQuietPagesAreFound) {
		Vector<uptr<HierarchyComponent>> components {};
		for (u32 at = 0u; at < 4u * NumberPage::capacity; ++at) {
			acquire(*components.emplace_back(component()), _store.unchanged(), _store.unchanged());
		}
		ASSERT_EQ(_store.pageCount(), 4u);
		auto& last = *components[NumberPage::capacity - 1u];
		auto& first = *components[3u * NumberPage::capacity];
		static_cast<void>(_clock.advance());
		setValue(last);
		setValue(first);

		EXPECT_EQ(changes(0u), (Vector<Change> { { &last, false, true } }));
		EXPECT_TRUE(changes(1u).empty());
		EXPECT_TRUE(changes(2u).empty());
		EXPECT_EQ(changes(3u), (Vector<Change> { { &first, false, true } }));
	}

	TEST_F(NumberStoreTest, SparePageStartsWithUnchangedGroups) {
		_clock.debugStartAt(ChangeNumber { 1'000uLL });
		Vector<uptr<HierarchyComponent>> components {};
		for (u32 at = 0u; at <= NumberPage::capacity; ++at) {
			acquire(*components.emplace_back(component()), _store.unchanged(), _store.unchanged());
		}

		ASSERT_EQ(_store.pageCount(), 2u);
		// Only the first group of the second page was claimed.
		for (u32 group = 1u; group < NumberPage::groupCount; ++group) {
			EXPECT_EQ(_store.debugPage(1u).newestIn[group], _store.unchanged()) << group;
		}
	}

	TEST_F(NumberStoreTest, QuietGroupIsNotRead) {
		Vector<uptr<HierarchyComponent>> components {};
		for (u32 at = 0u; at <= NumberPage::groupSize; ++at) {
			acquire(*components.emplace_back(component()), _store.unchanged(), _store.unchanged());
		}
		static_cast<void>(_clock.advance());
		setValue(*components.back());
		// A number no setter wrote: new, but the number of its group stays old.
		auto& page = _store.debugPage(0u);
		page.numbers[0u][0u] = static_cast<StoredNumber>(_clock.now().value);

		EXPECT_EQ(changes(), (Vector<Change> { { components.back().get(), false, true } }));
	}

	TEST_F(NumberStoreTest, LateRaiseKeepsTheNewerGroupNumber) {
		const auto page = make_uptr<NumberPage>();
		// The second pair lies on both sides of the wrap of the stored number.
		for (const auto late : { u64 { 1'000u }, u64 { std::numeric_limits<StoredNumber>::max() } }) {
			page->newestIn[0u] = static_cast<StoredNumber>(late);
			page->raise(0u, ChangeNumber { late + 1u });
			page->raise(0u, ChangeNumber { late });
			EXPECT_EQ(page->newestIn[0u], static_cast<StoredNumber>(late + 1u)) << late;
		}
	}

	TEST_F(NumberStoreTest, RaiseReplacesTheOldestGroupNumber) {
		const auto page = make_uptr<NumberPage>();
		constexpr auto now = u64 { 100'000u };
		page->newestIn[0u] = static_cast<StoredNumber>(now - (changeWindow + 1u + ageInterval));
		page->raise(0u, ChangeNumber { now });
		EXPECT_EQ(page->newestIn[0u], static_cast<StoredNumber>(now));
	}

	// With the window and the interval.
	static_assert(isAhead(1'001u, 1'000u, 256u + 1u + 16'384u));
	static_assert(isAhead(0u, 65'535u, 256u + 1u + 16'384u));
	static_assert(not isAhead(1'000u, 1'000u, 256u + 1u + 16'384u));
	static_assert(not isAhead(static_cast<u16>(1'000u - (256u + 1u + 16'384u)), 1'000u, 256u + 1u + 16'384u));
	static_assert(not isAhead(static_cast<u16>(1'000u - (256u + 1u + 16'384u + 1u)), 1'000u, 256u + 1u + 16'384u));
	static_assert(not isAhead(static_cast<u16>(1'000u - (256u + 1u + 16'384u + 2u)), 1'000u, 256u + 1u + 16'384u));
	static_assert(isAhead(1'002u, 1'000u, 256u + 1u + 16'384u));

	// The limit is halfway between the oldest possible age (16,641) and the largest value.
	static_assert(not isAhead(static_cast<u16>(1'000u - 41'088u), 1'000u, 256u + 1u + 16'384u));
	static_assert(isAhead(static_cast<u16>(1'000u - 41'089u), 1'000u, 256u + 1u + 16'384u));

	TEST_F(NumberStoreTest, GroupNumbersNeverLookNewAgain) {
		const auto subject = component();
		acquire(*subject, _store.unchanged(), _store.unchanged());
		setValue(*subject);

		for (auto step = 0u; step < 70'000u; ++step) {
			static_cast<void>(_clock.advance());
			_store.refresh(_clock.now());
			for (u32 group = 0u; group < NumberPage::groupCount; ++group) {
				const auto in = _store.debugPage(0u).newestIn[group];
				const auto age = static_cast<StoredNumber>(_clock.now().value - in);
				ASSERT_LE(age, changeWindow + 1u + ageInterval) << step << " " << group;
				// Past the window the group of the subject is as old as the quiet ones.
				if (step > changeWindow) {
					ASSERT_GT(age, changeWindow) << step << " " << group;
				}
			}
		}
	}

	TEST_F(NumberStoreTest, ParallelSettersOfOnePageLoseNothing) {
		constexpr u32 workers = 4u;
		Vector<uptr<HierarchyComponent>> components {};
		for (u32 index = 0u; index < NumberPage::capacity; ++index) {
			_store.acquire(*components.emplace_back(component()), _store.unchanged(), _store.unchanged(), false);
		}

		for (u32 round = 0u; round < 50u; ++round) {
			static_cast<void>(_clock.advance());
			const auto value = Transform({}, {}, math::vec3 { static_cast<float>(round) + 2.F });
			std::barrier start { workers };
			{
				Vector<std::jthread> threads {};
				for (u32 worker = 0u; worker < workers; ++worker) {
					threads.emplace_back(
						[&, worker] {
							start.arrive_and_wait();
							for (auto at = worker; at < components.size(); at += workers) {
								components[at]->setLocalTransform(value);
							}
						}
					);
				}
			}

			ASSERT_EQ(changes().size(), components.size());
		}
	}

	TEST_F(NumberStoreTest, ParallelRaisesKeepTheNewest) {
		constexpr u32 workers = 4u;
		constexpr u64 raises = 20'000uLL;
		const auto page = make_uptr<NumberPage>();
		{
			std::barrier start { workers };
			Vector<std::jthread> threads {};
			for (u32 worker = 0u; worker < workers; ++worker) {
				threads.emplace_back(
					[&, worker] {
						start.arrive_and_wait();
						auto last = 0uLL;
						for (u64 value = worker + 1uLL; value <= raises; value += workers) {
							page->raise(0u, ChangeNumber { value });
							const auto newest = std::atomic_ref { page->newest }.load(std::memory_order::relaxed);
							EXPECT_GE(newest, std::max(value, last));
							last = newest;
						}
					}
				);
			}
		}

		EXPECT_EQ(page->newest, raises);
	}

	TEST_F(NumberStoreTest, ParallelActorsKeepTheirOwnPlaces) {
		constexpr u32 workers = 4u;
		constexpr u32 actorsPerWorker = 200u;
		std::array<Vector<Vector<uptr<HierarchyComponent>>>, workers> actors {};
		for (u32 worker = 0u; worker < workers; ++worker) {
			for (u32 index = 0u; index < actorsPerWorker; ++index) {
				actors[worker].push_back(family(Vector<u32>(index % 5u, 0u)));
			}
		}

		std::barrier start { workers };
		{
			Vector<std::jthread> threads {};
			for (u32 worker = 0u; worker < workers; ++worker) {
				threads.emplace_back(
					[&, worker] {
						start.arrive_and_wait();
						for (u32 round = 0u; round < 20u; ++round) {
							for (const auto& actor : actors[worker]) {
								acquire(actor, &_store);
							}
						}
					}
				);
			}
		}
		static_cast<void>(_clock.advance());

		auto written = 0uLL;
		for (const auto& actor : actors | std::views::join) {
			actor.front()->setLocalTransform(Transform({}, {}, math::vec3 { 2.F }));
			written += actor.size();
		}

		CompactSet<ptr<const HierarchyComponent>> found {};
		for (u32 page = 0u; page < _store.pageCount(); ++page) {
			for (const auto& change : changes(page)) {
				EXPECT_TRUE(found.insert(change.component).second);
			}
		}
		EXPECT_EQ(found.size(), written);
	}

	TEST_F(NumberStoreTest, LateWriteDoesNotReachTheNextOwner) {
		const auto first = component();
		const auto second = component();
		acquire(*first, 1u, 1u);
		_store.release(*first);
		const auto unchanged = _store.unchanged();
		_store.acquire(*second, unchanged, unchanged, false);

		first->setLocalTransform(Transform({}, {}, math::vec3 { 2.F }));

		EXPECT_EQ(second->transformChanged(), unchanged);
		EXPECT_EQ(first->transformChanged(), 0u);
	}

	TEST_F(NumberStoreTest, FreePlaceIsUsedAgain) {
		Vector<uptr<HierarchyComponent>> components {};
		for (u32 index = 0u; index < 2u * NumberPage::capacity; ++index) {
			acquire(*components.emplace_back(component()), 1u, 1u);
		}
		ASSERT_EQ(_store.pageCount(), 2u);

		_store.release(*components[3]);
		const auto next = component();
		acquire(*next, 1u, 1u);

		EXPECT_EQ(_store.pageCount(), 2u);
		EXPECT_EQ(collect(0u, ChangeNumber { 0uLL }, ChangeNumber { 1uLL })[3].component, next.get());
		EXPECT_EQ(collect(1u, ChangeNumber { 0uLL }, ChangeNumber { 1uLL }).size(), NumberPage::capacity);
	}

	TEST_F(NumberStoreTest, ReleasedPlaceIsNotCollected) {
		const auto only = component();
		acquire(*only, 1u, 1u);

		_store.release(*only);

		EXPECT_TRUE(collect(0u, ChangeNumber { 0uLL }, ChangeNumber { 1uLL }).empty());
	}

	TEST_F(NumberStoreTest, RootChangeReachesTheEndOfADeepChain) {
		// 32 components fill a whole group.
		const auto parents = std::views::iota(0u, NumberPage::groupSize - 1u) | std::ranges::to<Vector<u32>>();
		const auto chain = family(parents);
		const auto neighbour = component();
		acquire(chain);
		_store.acquire(*neighbour, _store.unchanged(), _store.unchanged(), false);
		static_cast<void>(_clock.advance());

		chain.front()->setLocalTransform(Transform({}, {}, math::vec3 { 2.F }));

		Vector<Change> expected {};
		for (const auto& entry : chain) {
			expected.push_back({ entry.get(), true, false });
		}
		EXPECT_EQ(changes(), expected);
	}

	TEST_F(NumberStoreTest, ChangeStaysInItsBranch) {
		// 0 -> 1 -> 3 -> 5 and 0 -> 2 -> 4
		const auto tree = family(std::array { 0u, 0u, 1u, 2u, 3u });
		acquire(tree);
		static_cast<void>(_clock.advance());

		tree[1]->setLocalTransform(Transform({}, {}, math::vec3 { 2.F }));

		const Vector<Change> expected {
			{ tree[1].get(), true, false },
			{ tree[3].get(), true, false },
			{ tree[5].get(), true, false }
		};
		EXPECT_EQ(changes(), expected);
	}

	TEST_F(NumberStoreTest, ChangeStaysInItsActor) {
		const auto first = family(std::array { 0u, 1u });
		const auto second = family(std::array { 0u, 1u });
		acquire(first);
		acquire(second);
		static_cast<void>(_clock.advance());

		first[1]->setLocalTransform(Transform({}, {}, math::vec3 { 2.F }));
		second[2]->setLocalTransform(Transform({}, {}, math::vec3 { 2.F }));

		const Vector<Change> expected {
			{ first[1].get(), true, false },
			{ first[2].get(), true, false },
			{ second[2].get(), true, false }
		};
		EXPECT_EQ(changes(), expected);
	}

	TEST_F(NumberStoreTest, ValueChangeStaysOnItsComponent) {
		NumberStore source { _clock, DomainId {}, _readers };
		const auto actor = family(std::array { 0u, 1u });
		const auto unchanged = source.unchanged();
		static_cast<void>(_clock.advance());
		const auto now = static_cast<StoredNumber>(_clock.now().value);
		source.acquire(*actor[0], unchanged, now, false);
		source.acquire(*actor[1], unchanged, unchanged, false);
		source.acquire(*actor[2], unchanged, unchanged, false);
		acquire(actor, &source);

		EXPECT_EQ(changes(), (Vector<Change> { { actor[0].get(), false, true } }));
	}

	TEST_F(NumberStoreTest, ChangeStopsAtTheEndOfItsActor) {
		// The places of the chain still know its parents when the next owners take them.
		const auto former = family(std::array { 0u, 1u, 2u });
		acquire(former);
		for (const auto& entry : former) {
			_store.release(*entry);
		}
		const auto pair = family(std::array { 0u });
		acquire(pair);
		const auto first = component();
		const auto second = component();
		_store.acquire(*first, _store.unchanged(), _store.unchanged(), false);
		_store.acquire(*second, _store.unchanged(), _store.unchanged(), false);

		static_cast<void>(_clock.advance());
		pair[0]->setLocalTransform(Transform({}, {}, math::vec3 { 2.F }));
		EXPECT_EQ(changes(), (Vector<Change> { { pair[0].get(), true, false }, { pair[1].get(), true, false } }));

		static_cast<void>(_clock.advance());
		first->setLocalTransform(Transform({}, {}, math::vec3 { 2.F }));
		EXPECT_EQ(changes(), (Vector<Change> { { first.get(), true, false } }));
	}

	TEST_F(NumberStoreTest, RunStaysInOneGroup) {
		// Leaves two free places at the end of the last group.
		Vector<uptr<HierarchyComponent>> singles {};
		for (u32 index = 0u; index < NumberPage::capacity - 2u; ++index) {
			_store.acquire(*singles.emplace_back(component()), _store.unchanged(), _store.unchanged(), false);
		}
		const auto large = family(std::array { 0u, 1u });
		acquire(large);
		const auto small = family(std::array { 0u });
		acquire(small);
		ASSERT_EQ(_store.pageCount(), 2u);
		static_cast<void>(_clock.advance());

		large.front()->setLocalTransform(Transform({}, {}, math::vec3 { 2.F }));
		small.front()->setLocalTransform(Transform({}, {}, math::vec3 { 2.F }));

		EXPECT_EQ(changes(0u), (Vector<Change> { { small[0].get(), true, false }, { small[1].get(), true, false } }));
		EXPECT_EQ(
			changes(1u),
			(Vector<Change> {
				{ large[0].get(), true, false },
				{ large[1].get(), true, false },
				{ large[2].get(), true, false }
			})
		);
	}

	TEST_F(NumberStoreTest, ReleasedRunIsUsedAgain) {
		Vector<Vector<uptr<HierarchyComponent>>> families {};
		while (_store.pageCount() < 2u) {
			acquire(families.emplace_back(family(std::array { 0u, 1u })));
		}

		for (const auto& entry : families[3]) {
			_store.release(*entry);
		}
		const auto next = family(std::array { 0u, 1u });
		acquire(next);
		static_cast<void>(_clock.advance());
		next[2]->setLocalTransform(Transform({}, {}, math::vec3 { 2.F }));

		EXPECT_EQ(changes(0u), (Vector<Change> { { next[2].get(), true, false } }));
	}

	TEST_F(NumberStoreTest, NumbersMoveToAnotherStore) {
		const auto actor = family(std::array { 0u, 0u });
		acquire(actor);
		static_cast<void>(_clock.advance());
		actor[2]->setLocalTransform(Transform({}, {}, math::vec3 { 2.F }));

		NumberStore target { _clock, DomainId {}, _readers };
		CompactSet<ptr<HierarchyComponent>> set {};
		for (const auto& entry : actor) {
			set.insert(entry.get());
		}
		target.acquire(ComponentRange::dynamic(set), &_store);

		EXPECT_TRUE(changes().empty());
		std::array<NumberHit, NumberPage::capacity> hits;
		ASSERT_EQ(target.collect(0u, ChangeNumber { _clock.now().value - 1uLL }, _clock.now(), hits, _reader), 1u);
		EXPECT_EQ(hits[0].component, actor[2].get());
	}

	TEST_F(NumberStoreTest, ForeignParentAndLargeActorNeedTheActor) {
		const auto foreign = component();
		Vector<uptr<HierarchyComponent>> guest {};
		guest.push_back(component(foreign.get()));
		guest.push_back(component(guest[0].get()));
		Vector<uptr<HierarchyComponent>> mixed {};
		mixed.push_back(component());
		mixed.push_back(component(foreign.get()));
		const auto large = family(Vector<u32>(NumberPage::groupSize, 0u));
		acquire(guest);
		acquire(mixed);
		acquire(large);
		static_cast<void>(_clock.advance());

		guest[0]->setLocalTransform(Transform({}, {}, math::vec3 { 2.F }));
		mixed[1]->setLocalTransform(Transform({}, {}, math::vec3 { 2.F }));
		large[0]->setLocalTransform(Transform({}, {}, math::vec3 { 2.F }));

		const auto hits = collect(0u, ChangeNumber { _clock.now().value - 1uLL }, _clock.now());
		ASSERT_EQ(hits.size(), 3uLL);
		EXPECT_TRUE(std::ranges::all_of(hits, &NumberHit::shared));
	}

	TEST_F(NumberStoreTest, GrowingShrinkingAndMovingActorsKeepTheirBranches) {
		std::minstd_rand random { 7u };
		const auto below = [&random](const size_t count_) { return random() % count_; };
		NumberStore other { _clock, DomainId {}, _readers };
		const std::array<ptr<NumberStore>, 2uLL> stores { &_store, &other };
		std::array<Family, 6uLL> actors {};
		std::ranges::fill(actors | std::views::transform(&Family::store), &_store);
		for (u32 round = 0u; round < 6000u; ++round) {
			SCOPED_TRACE(round);
			auto& actor = actors[below(actors.size())];
			// Phases of growth and decay carry the actors over the limit of a run and back.
			const auto grows = below(8uLL) < ((round / 500u) % 2u == 0u ? 7uLL : 4uLL);
			if (actor.components.empty()) {
				grow(actor, 0uLL);

			} else if (grows) {
				grow(actor, below(actor.components.size()));

			} else {
				removeBranch(actor, below(actor.components.size()));
			}

			if (auto* const target = stores[below(stores.size())]; target != actor.store && not actor.components.empty()) {
				move(actor, target);
			}

			static_cast<void>(_clock.advance());
			auto& written = actors[below(actors.size())];
			if (written.components.empty()) {
				continue;
			}

			auto* const transform = written.components[below(written.components.size())].get();
			auto* const value = written.components[below(written.components.size())].get();
			transform->setLocalTransform(Transform({}, {}, math::vec3 { static_cast<float>(round + 2u) }));
			setValue(*value);

			Vector<Change> expected {};
			expectChanges(expected, written, transform, value);
			ASSERT_NO_FATAL_FAILURE(expectFound(stores, _clock.now(), std::move(expected)));
		}
	}

	TEST_F(NumberStoreTest, ParallelGrowthRemovalMovesAndSettersKeepTheirNumbers) {
		constexpr u32 workers = 4u;
		constexpr u32 rounds = 48u;
		NumberStore other { _clock, DomainId {}, _readers };
		const std::array<ptr<NumberStore>, 2uLL> stores { &_store, &other };
		std::array<std::array<Family, 40uLL>, workers> actors {};
		auto& [growing, shrinking, moving, written] = actors;
		// The actors of all workers lie between each other.
		for (u32 round = 0u; round < rounds; ++round) {
			for (u32 index = 0u; index < written.size(); ++index) {
				for (auto& family : { &shrinking[index], &moving[index], &written[index] }) {
					family->store = &_store;
					if (round < 1u + index) {
						grow(*family, round / 2uLL);
					}
				}
			}
		}
		std::ranges::fill(growing | std::views::transform(&Family::store), &_store);
		static_cast<void>(_clock.advance());

		std::barrier start { workers };
		{
			const auto run = [&start](ref<std::array<Family, 40uLL>> families_, const auto step_) {
				return std::jthread {
					[&start, &families_, step_] {
						start.arrive_and_wait();
						for (u32 round = 0u; round < rounds; ++round) {
							for (auto& family : families_) {
								step_(family, round);
							}
						}
					}
				};
			};
			const std::array threads {
				run(growing, [](ref<Family> family_, const u32 round_) { grow(family_, round_ / 2uLL); }),
				run(
					shrinking,
					[](ref<Family> family_, const u32) {
						if (family_.components.size() > 1uLL) {
							removeBranch(family_, family_.components.size() - 1uLL);
						}
					}
				),
				run(moving, [&stores](ref<Family> family_, const u32 round_) { move(family_, stores[(round_ + 1u) % 2u]); }),
				run(
					written,
					[](ref<Family> family_, const u32 round_) {
						const auto value = static_cast<float>(round_) + 2.F;
						family_.components.front()->setLocalTransform(Transform({}, {}, math::vec3 { value }));
					}
				)
			};
		}

		Vector<Change> expected {};
		for (const auto& family : written) {
			expectChanges(expected, family, family.components.front().get());
		}
		ASSERT_NO_FATAL_FAILURE(expectFound(stores, _clock.now(), std::move(expected)));

		// Every actor is still in one piece.
		static_cast<void>(_clock.advance());
		expected = {};
		for (const auto& family : actors | std::views::join) {
			auto* const root = family.components.front().get();
			root->setLocalTransform(Transform({}, {}, math::vec3 { 100.F }));
			expectChanges(expected, family, root);
		}
		expectFound(stores, _clock.now(), std::move(expected));
	}

	TEST_F(NumberStoreTest, GrowingActorKeepsItsNumbers) {
		const auto actor = family(Vector<u32>(NumberPage::groupSize + 3u, 0u));
		CompactSet<ptr<HierarchyComponent>> set {};
		set.insert(actor.front().get());
		_store.append(*actor.front(), ComponentRange::dynamic(set));
		static_cast<void>(_clock.advance());
		actor.front()->setLocalTransform(Transform({}, {}, math::vec3 { 2.F }));
		const auto number = actor.front()->transformChanged();

		// Takes the place behind the root, so the actor has to move.
		const auto neighbour = component();
		_store.acquire(*neighbour, _store.unchanged(), _store.unchanged(), false);
		for (const auto& entry : actor | std::views::drop(1)) {
			set.insert(entry.get());
			_store.append(*entry, ComponentRange::dynamic(set));
			EXPECT_EQ(actor.front()->transformChanged(), number);
			EXPECT_EQ(entry->transformChanged(), _store.unchanged());
		}
	}

	TEST_F(NumberStoreTest, OldNumberNeverLooksNewAgain) {
		const auto subject = component();
		acquire(*subject, _store.unchanged(), _store.unchanged());
		setValue(*subject);
		// Written in every step, so that its page is never skipped as unchanged.
		const auto ticker = component();
		acquire(*ticker, _store.unchanged(), _store.unchanged());

		for (auto step = 0u; step < 70'000u; ++step) {
			static_cast<void>(_clock.advance());
			_store.refresh(_clock.now());
			setValue(*ticker);
			ASSERT_EQ(changes(), (Vector<Change> { { ticker.get(), false, true } })) << step;
		}
	}

	TEST_F(NumberStoreTest, ReaderBeyondTheWindowGetsAll) {
		const auto changed = component();
		const auto resting = component();
		_store.acquire(*changed, _store.unchanged(), _store.unchanged(), false);
		_store.acquire(*resting, _store.unchanged(), _store.unchanged(), false);
		const auto seen = _clock.advance();
		changed->setLocalTransform(Transform({}, {}, math::vec3 { 2.F }));

		const auto close = [this] {
			static_cast<void>(_clock.advance());
			_store.refresh(_clock.now());
		};
		for (auto step = 0u; step < changeWindow; ++step) {
			close();
		}
		auto hits = collect(0u, seen, _clock.now());
		ASSERT_EQ(hits.size(), 1uLL);
		EXPECT_EQ(hits[0].component, changed.get());
		EXPECT_FALSE(hits[0].kinds.value);

		close();
		hits = collect(0u, seen, _clock.now());
		ASSERT_EQ(hits.size(), 2uLL);
		for (const auto& hit : hits) {
			EXPECT_TRUE(hit.kinds.transform);
			EXPECT_TRUE(hit.kinds.value);
		}
	}

	TEST_F(NumberStoreTest, MovedNumberNeverLooksNew) {
		NumberStore other { _clock, DomainId {}, _readers };
		Vector<uptr<HierarchyComponent>> fillers {};
		for (u32 at = 0u; at < NumberPage::capacity; ++at) {
			other.acquire(*fillers.emplace_back(component()), other.unchanged(), other.unchanged(), false);
		}

		// One written component beside each place of the subject, so that neither page is skipped as unchanged.
		const auto ticker = component();
		acquire(*ticker, _store.unchanged(), _store.unchanged());
		const auto otherTicker = component();
		other.acquire(*otherTicker, other.unchanged(), other.unchanged(), false);

		const auto subject = component();
		CompactSet<ptr<HierarchyComponent>> set {};
		set.insert(subject.get());
		_store.acquire(ComponentRange::dynamic(set), nullptr);
		const std::array<ptr<NumberStore>, 2uLL> stores { &_store, &other };

		// Page 0 of one store and page 1 of the other: the number is never there when its page has its turn.
		for (auto step = 0u; step < 70'000u; ++step) {
			static_cast<void>(_clock.advance());
			_store.refresh(_clock.now());
			other.refresh(_clock.now());
			const auto turn = _clock.now().value % ageInterval;
			if (turn == ageInterval - 1uLL) {
				other.acquire(ComponentRange::dynamic(set), &_store);

			} else if (turn == 0uLL) {
				_store.acquire(ComponentRange::dynamic(set), &other);
			}
			setValue(*ticker);
			setValue(*otherTicker);
			expectFound(stores, _clock.now(), { { ticker.get(), false, true }, { otherTicker.get(), false, true } });
			ASSERT_FALSE(HasFailure()) << step;
		}
	}

	TEST_F(NumberStoreTest, TurnsOfManyDomainsAreSpread) {
		Vector<u32> turns(ageInterval, 0u);
		for (u16 domain = 0u; domain < 1'000u; ++domain) {
			++turns[NumberStore::turnOf(DomainId { domain })];
		}
		EXPECT_LE(std::ranges::max(turns), 4u);

		for (u16 domain = 0u; domain < 1'000u; ++domain) {
			const auto turn = NumberStore::turnOf(DomainId { domain });
			const auto next = NumberStore::turnOf(DomainId { static_cast<u16>(domain + 1u) });
			const auto ahead = (next + ageInterval - turn) % ageInterval;
			ASSERT_GE(std::min(ahead, ageInterval - ahead), ageInterval / 4u) << domain;
		}
	}

	TEST_F(NumberStoreTest, PageIsRefreshedOnceInItsTurn) {
		constexpr DomainId domain { 1u };
		NumberStore store { _clock, domain, _readers };
		const auto subject = component();
		store.acquire(*subject, store.unchanged(), store.unchanged(), false);

		auto number = subject->transformChanged();
		auto refreshed = 0u;
		for (auto step = 0u; step < 3u * ageInterval; ++step) {
			static_cast<void>(_clock.advance());
			store.refresh(_clock.now());
			if (subject->transformChanged() != number) {
				number = subject->transformChanged();
				++refreshed;
				ASSERT_EQ(_clock.now().value % ageInterval, NumberStore::turnOf(domain));
			}
		}
		EXPECT_EQ(refreshed, 3u);
	}

	TEST_F(NumberStoreTest, ClockJumpLeavesNothingNew) {
		const auto subject = component();
		acquire(*subject, _store.unchanged(), _store.unchanged());
		setValue(*subject);

		const auto before = _clock.now();
		_clock.debugStartAt(ChangeNumber { before.value + (1uLL << 32u) });
		_store.refreshAll(before, _clock.now());
		for (u32 group = 0u; group < NumberPage::groupCount; ++group) {
			EXPECT_EQ(_store.debugPage(0u).newestIn[group], _store.unchanged()) << group;
		}
		// Written after the jump, so that the page is searched.
		const auto ticker = component();
		acquire(*ticker, _store.unchanged(), _store.unchanged());
		setValue(*ticker);

		const auto hits = collect(0u, ChangeNumber { _clock.now().value - changeWindow }, _clock.now());
		ASSERT_EQ(hits.size(), 1uLL);
		EXPECT_EQ(hits[0].component, ticker.get());
	}

	TEST_F(NumberStoreTest, NumberAtTheLowerEdgeOfTheWindowSurvivesItsTurn) {
		// The page has its turn when the number is exactly `changeWindow` old.
		constexpr auto turn = (changeWindow / ageInterval + 1u) * ageInterval;
		_clock.debugStartAt(ChangeNumber { turn - changeWindow });
		const auto subject = component();
		acquire(*subject, _store.unchanged(), _store.unchanged());
		setValue(*subject);
		const auto written = _clock.now();

		for (auto step = 0u; step < changeWindow; ++step) {
			static_cast<void>(_clock.advance());
			_store.refresh(_clock.now());
		}
		ASSERT_EQ(_clock.now().value % ageInterval, NumberStore::turnOf(DomainId {}));

		const auto hits = collect(0u, ChangeNumber { written.value - 1uLL }, _clock.now());
		ASSERT_EQ(hits.size(), 1uLL);
		EXPECT_TRUE(hits[0].kinds.value);
	}

	TEST_F(NumberStoreTest, RefreshAgesOnlyNumbersPastTheWindowAndItsStep) {
		const auto subject = component();
		acquire(*subject, _store.unchanged(), _store.unchanged());
		setValue(*subject);
		const auto written = _clock.now();
		const auto number = subject->valueChanged();

		_clock.debugStartAt(ChangeNumber { written.value + changeWindow });
		_store.refreshAll(written, _clock.now());
		EXPECT_EQ(subject->valueChanged(), number);

		// One step further an aged number is the number itself, so only the step after that shows the border.
		_clock.debugStartAt(ChangeNumber { written.value + changeWindow + 2uLL });
		_store.refreshAll(written, _clock.now());
		EXPECT_EQ(subject->valueChanged(), _store.unchanged());
	}

	TEST_F(NumberStoreTest, RefreshKeepsNumbersWrittenBesideIt) {
		constexpr auto rounds = 10'000u;
		// Far enough apart that the numbers of the last round are too old.
		constexpr auto step = u64 { (changeWindow / ageInterval + 1u) * ageInterval };
		Vector<uptr<HierarchyComponent>> residents {};
		for (u32 at = 0u; at < NumberPage::capacity; ++at) {
			acquire(*residents.emplace_back(component()), _store.unchanged(), _store.unchanged());
		}
		// Fill further pages while the store is refreshed.
		Vector<uptr<HierarchyComponent>> created {};
		for (u32 round = 0u; round < rounds; ++round) {
			created.push_back(component());
		}

		std::atomic<u32> started { 0u };
		std::atomic<u32> finished { 0u };
		auto lost = 0uLL;
		{
			const std::jthread writer {
				[&] {
					for (u32 round = 1u; round <= rounds; ++round) {
						while (started.load() != round) {}
						acquire(*created[round - 1u], _store.unchanged(), _store.unchanged());
						setValue(*created[round - 1u]);
						for (const auto& entry : residents) {
							setValue(*entry);
						}
						finished.store(round);
					}
				}
			};
			for (u32 round = 1u; round <= rounds; ++round) {
				_clock.debugStartAt(ChangeNumber { round * step });
				const auto fresh = static_cast<StoredNumber>(_clock.now().value);
				started.store(round);
				_store.refresh(_clock.now());
				_store.refreshAll(_clock.now(), _clock.now());
				while (finished.load() != round) {}

				lost += created[round - 1u]->valueChanged() != fresh;
				lost += std::ranges::count_if(
					std::span { _store.debugPage(0u).newestIn }.first(NumberPage::groupCount),
					[fresh](const StoredNumber in_) { return in_ != fresh; }
				);
				for (const auto& entry : residents) {
					lost += entry->valueChanged() != fresh;
				}
			}
		}
		EXPECT_EQ(lost, 0uLL);
	}

	TEST_F(NumberStoreTest, RebindFollowsAComponentMovedBytewise) {
		alignas(HierarchyComponent) std::array<std::byte, 2uLL * sizeof(HierarchyComponent)> memory {};
		const auto nobody = CachedActorPointer { invalid_actor_guid, nullptr };
		auto* const from = ::new (memory.data()) HierarchyComponent(generate_component_guid(), CachedActorPointer { nobody }, nullptr);
		auto* const to = reinterpret_cast<ptr<HierarchyComponent>>(memory.data() + sizeof(HierarchyComponent));
		const auto placeless = component();

		_clock.advance();
		acquire(*from, _store.unchanged(), _store.unchanged());
		setValue(*from);
		std::memcpy(memory.data() + sizeof(HierarchyComponent), from, sizeof(HierarchyComponent));

		CompactSet<ptr<HierarchyComponent>> moved {};
		moved.insert(to);
		moved.insert(placeless.get());
		NumberStore::rebind(ComponentRange::dynamic(moved), sizeof(HierarchyComponent));

		EXPECT_EQ(changes(), (Vector<Change> { Change { to, false, true } }));
		EXPECT_FALSE(NumberStore::hasPlace(*from));
		EXPECT_FALSE(NumberStore::hasPlace(*placeless));
		std::destroy_at(to);
	}

	TEST_F(NumberStoreTest, FirstAndLastPlaceLeadToTheirPage) {
		const auto page = make_uptr<NumberPage>();
		EXPECT_EQ(&NumberPage::of(page->numbers.front().front()), page.get());
		EXPECT_EQ(&NumberPage::of(page->numbers.back().back()), page.get());
	}

	TEST_F(NumberStoreTest, ReaderAddedBesideCreationMissesNoComponent) {
		const std::array wishes {
			ChangeWish::of<HierarchyComponent>({ .transform = true })
		};
		constexpr auto creatorCount = 4u;
		constexpr auto perCreator = 32u;
		ChangeReaders readers {};
		auto missed = std::ptrdiff_t { 0 };
		for (u32 round = 0u; round < 2000u; ++round) {
			Vector<uptr<HierarchyComponent>> created {};
			for (u32 index = 0u; index < creatorCount * perCreator; ++index) {
				created.push_back(component());
			}
			NumberStore store { _clock, DomainId {}, readers };
			ChangeReaders::Added added {};
			{
				std::barrier start { creatorCount };
				std::atomic<bool> running { false };
				std::array<std::jthread, creatorCount> creators {};
				for (u32 creator = 0u; creator < creatorCount; ++creator) {
					creators[creator] = std::jthread { [&, creator] {
						start.arrive_and_wait();
						for (u32 index = 0u; index < perCreator; ++index) {
							auto& entry = *created[creator * perCreator + index];
							store.acquire(entry, store.unchanged(), store.unchanged(), false);
							running.store(true, std::memory_order::relaxed);
						}
					} };
				}

				// The reader joins while creation runs.
				while (not running.load(std::memory_order::relaxed)) {}
				added = readers.add(wishes);
				store.fill(added.id, wishes);
			}

			missed += std::ranges::count_if(
				created,
				[&](const auto& entry_) { return not store.wantedBy(added.id, *entry_).transform; }
			);
			readers.remove(added.id);
		}
		EXPECT_EQ(missed, 0);
	}

	TEST_F(NumberStoreTest, StoreWithoutReaderKeepsNoMasks) {
		ChangeReaders readers {};
		NumberStore store { _clock, DomainId {}, readers };
		auto first = component();
		auto second = component();
		store.acquire(*first, store.unchanged(), store.unchanged(), false);
		store.acquire(*second, store.unchanged(), store.unchanged(), false);
		store.release(*first);
		store.release(*second);
		EXPECT_EQ(store.debugMasked(), 0u);
	}

	TEST_F(NumberStoreTest, RemovedReaderLeavesNoMasks) {
		ChangeReaders readers {};
		NumberStore store { _clock, DomainId {}, readers };
		const auto first = component();
		const std::array wishes {
			ChangeWish::of<HierarchyComponent>({ .transform = true })
		};
		store.acquire(*first, store.unchanged(), store.unchanged(), false);
		const auto added = readers.add(wishes);
		store.fill(added.id, wishes);

		ASSERT_TRUE(readers.remove(added.id));
		store.drop(added.id);

		const auto second = component();
		store.acquire(*second, store.unchanged(), store.unchanged(), false);
		store.release(*second);
		EXPECT_EQ(store.debugMasked(), 0u);

		// The id is given out again.
		const auto again = readers.add(wishes);
		ASSERT_EQ(again.id, added.id);
		ASSERT_TRUE(again.fresh);
		store.fill(again.id, wishes);
		EXPECT_TRUE(store.wantedBy(again.id, *first).transform);
	}

	TEST_F(NumberStoreTest, EqualWishesShareOneOfTheReaders) {
		const auto wish = [](const u64 kind_) {
			return ChangeWish { .kind = type_id { kind_ }, .values = { .transform = true } };
		};
		ChangeReaders readers {};
		const std::array pair { wish(1uLL), wish(2uLL) };
		const std::array swapped { wish(2uLL), wish(1uLL) };
		const auto first = readers.add(pair);
		const auto second = readers.add(swapped);
		EXPECT_EQ(first.id, second.id);
		EXPECT_FALSE(second.fresh);

		for (auto kind = 3uLL; kind < 3uLL + ChangeReaders::capacity - 1uLL; ++kind) {
			const std::array single { wish(kind) };
			EXPECT_TRUE(readers.add(single).fresh);
		}
		const std::array surplus { wish(100uLL) };
		EXPECT_DEATH(std::ignore = readers.add(surplus), "");

		// Only the last user frees the shared id.
		EXPECT_FALSE(readers.remove(first.id));
		EXPECT_TRUE(readers.remove(second.id));
	}

	TEST_F(NumberStoreTest, KindListedTwiceIsWantedWithBothValues) {
		constexpr auto kind = type_id { 1uLL };
		const std::array twice {
			ChangeWish { .kind = kind, .values = { .transform = true } },
			ChangeWish { .kind = kind, .values = { .value = true } }
		};
		const std::array once { ChangeWish { .kind = kind, .values = { .transform = true, .value = true } } };
		ChangeReaders readers {};

		const auto first = readers.add(twice);
		EXPECT_EQ(readers.add(once).id, first.id);
	}
}
