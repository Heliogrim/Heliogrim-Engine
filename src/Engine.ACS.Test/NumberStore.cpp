#include "pch.h"

/**/

import Engine.ACS;
import Engine.Common;
import Engine.Core;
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
				bool render;
			};

		protected:
			ChangeClock _clock {};
			NumberStore _store { _clock };

		protected:
			void acquire(ref<const Vector<uptr<HierarchyComponent>>> family_, const ptr<NumberStore> from_ = nullptr) {
				CompactSet<ptr<HierarchyComponent>> set {};
				// Children first: the order of the set must not matter.
				for (const auto& entry : family_ | std::views::reverse) {
					set.insert(entry.get());
				}
				_store.acquire(ComponentRange::dynamic(set), from_);
			}

			void acquire(ref<HierarchyComponent> component_, const u32 transform_, const u32 render_) {
				_store.acquire(component_, ChangeNumbers { .transform = transform_, .render = render_ }, false);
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

			static void setRender(ref<HierarchyComponent> component_) {
				struct Access :
					HierarchyComponent {
					using HierarchyComponent::markRender;
				};
				(component_.*&Access::markRender)();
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
				const ptr<const HierarchyComponent> render_ = nullptr
			) {
				const auto large = family_.components.size() > NumberPage::groupSize;
				for (const auto& entry : family_.components) {
					const auto transform = large ? entry.get() == transform_ : isBelow(entry.get(), transform_);
					const auto render = entry.get() == render_;
					if (transform || render) {
						expected_.push_back({ entry.get(), transform, render });
					}
				}
			}

			// Compares without order.
			static void expectFound(
				const std::span<const ptr<NumberStore>> stores_,
				const ChangeNumber now_,
				Vector<Change> expected_
			) {
				Vector<Change> found {};
				for (auto* const store : stores_) {
					for (u32 page = 0u; page < store->pageCount(); ++page) {
						std::array<NumberHit, NumberPage::capacity> hits;
						const auto count = store->collect(page, ChangeNumber { now_.value - 1uLL }, now_, hits);
						for (const auto& hit : std::span { hits }.first(count)) {
							found.push_back({ hit.component, hit.kinds.transform, hit.kinds.render });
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
					result.push_back({ hit.component, hit.kinds.transform, hit.kinds.render });
				}
				return result;
			}

			[[nodiscard]] Vector<NumberHit> collect(const u32 page_, const ChangeNumber seen_, const ChangeNumber now_) {
				Vector<NumberHit> hits(NumberPage::capacity);
				hits.resize(_store.collect(page_, seen_, now_, hits));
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
		constexpr auto wrap = 1uLL << 32u;
		const std::array numbers { 0u, 1u, 3u, 5u, 6u, 0x7FFF'FFFFu, 0x8000'0000u, 0x8000'0005u, 0xFFFF'FFF0u, 0xFFFF'FFFFu };
		_clock.debugStartAt(ChangeNumber { wrap + 5uLL });
		Vector<uptr<HierarchyComponent>> components {};
		for (const auto transform : numbers) {
			for (const auto render : numbers) {
				acquire(*components.emplace_back(component()), transform, render);
			}
		}

		const std::array ranges {
			std::pair { 0uLL, 1uLL },
			std::pair { 3uLL, 5uLL },
			std::pair { 5uLL, 5uLL },
			std::pair { 0uLL, 0x8000'0000uLL },
			std::pair { wrap - 16uLL, wrap + 5uLL },
			std::pair { 3uLL, wrap + 5uLL }
		};
		for (const auto& [seen, now] : ranges) {
			const auto hits = collect(0u, ChangeNumber { seen }, ChangeNumber { now });

			auto next = hits.begin();
			for (const auto& entry : components) {
				const auto transform = isNewer(entry->transformChanged(), ChangeNumber { seen }, ChangeNumber { now });
				const auto render = isNewer(entry->renderChanged(), ChangeNumber { seen }, ChangeNumber { now });
				if (not transform && not render) {
					continue;
				}

				ASSERT_NE(next, hits.end());
				EXPECT_EQ(next->component, entry.get());
				EXPECT_EQ(next->kinds.transform, transform);
				EXPECT_EQ(next->kinds.render, render);
				++next;
			}
			EXPECT_EQ(next, hits.end());
		}
	}

	TEST_F(NumberStoreTest, CarriedNumberIsFoundOnAnUnchangedPage) {
		const auto resident = component();
		_store.acquire(*resident, _store.unchanged(), false);
		NumberStore source { _clock };
		const auto moving = family({});
		CompactSet<ptr<HierarchyComponent>> set {};
		set.insert(moving.front().get());
		source.acquire(ComponentRange::dynamic(set), nullptr);
		static_cast<void>(_clock.advance());
		moving.front()->setLocalTransform(Transform({}, {}, math::vec3 { 2.F }));

		_store.acquire(ComponentRange::dynamic(set), &source);

		EXPECT_EQ(changes(), (Vector<Change> { { moving.front().get(), true, false } }));
	}

	TEST_F(NumberStoreTest, ParallelSettersOfOnePageLoseNothing) {
		constexpr u32 workers = 4u;
		Vector<uptr<HierarchyComponent>> components {};
		for (u32 index = 0u; index < NumberPage::capacity; ++index) {
			_store.acquire(*components.emplace_back(component()), _store.unchanged(), false);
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
							page->raise(ChangeNumber { value });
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
		_store.acquire(*second, unchanged, false);

		first->setLocalTransform(Transform({}, {}, math::vec3 { 2.F }));

		EXPECT_EQ(second->transformChanged(), unchanged.transform);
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
		_store.acquire(*neighbour, _store.unchanged(), false);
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

	TEST_F(NumberStoreTest, RenderChangeStaysOnItsComponent) {
		NumberStore source { _clock };
		const auto actor = family(std::array { 0u, 1u });
		const auto unchanged = source.unchanged();
		static_cast<void>(_clock.advance());
		const auto now = static_cast<u32>(_clock.now().value);
		source.acquire(*actor[0], ChangeNumbers { .transform = unchanged.transform, .render = now }, false);
		source.acquire(*actor[1], unchanged, false);
		source.acquire(*actor[2], unchanged, false);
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
		_store.acquire(*first, _store.unchanged(), false);
		_store.acquire(*second, _store.unchanged(), false);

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
			_store.acquire(*singles.emplace_back(component()), _store.unchanged(), false);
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

		NumberStore target { _clock };
		CompactSet<ptr<HierarchyComponent>> set {};
		for (const auto& entry : actor) {
			set.insert(entry.get());
		}
		target.acquire(ComponentRange::dynamic(set), &_store);

		EXPECT_TRUE(changes().empty());
		std::array<NumberHit, NumberPage::capacity> hits;
		ASSERT_EQ(target.collect(0u, ChangeNumber { _clock.now().value - 1uLL }, _clock.now(), hits), 1u);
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
		NumberStore other { _clock };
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
			auto* const render = written.components[below(written.components.size())].get();
			transform->setLocalTransform(Transform({}, {}, math::vec3 { static_cast<float>(round + 2u) }));
			setRender(*render);

			Vector<Change> expected {};
			expectChanges(expected, written, transform, render);
			ASSERT_NO_FATAL_FAILURE(expectFound(stores, _clock.now(), std::move(expected)));
		}
	}

	TEST_F(NumberStoreTest, ParallelGrowthRemovalMovesAndSettersKeepTheirNumbers) {
		constexpr u32 workers = 4u;
		constexpr u32 rounds = 48u;
		NumberStore other { _clock };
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
		_store.acquire(*neighbour, _store.unchanged(), false);
		for (const auto& entry : actor | std::views::drop(1)) {
			set.insert(entry.get());
			_store.append(*entry, ComponentRange::dynamic(set));
			EXPECT_EQ(actor.front()->transformChanged(), number);
			EXPECT_EQ(entry->transformChanged(), _store.unchanged().transform);
		}
	}

	TEST_F(NumberStoreTest, PageMayBeNewerOnlyUntilItsNewestChangeIsSeen) {
		const auto subject = component();
		EXPECT_FALSE(NumberStore::mayBeNewer(*subject, ChangeNumber { 0uLL }));

		_clock.advance();
		acquire(*subject, 0u, 0u);
		setRender(*subject);
		const auto written = _clock.now().value;
		EXPECT_TRUE(NumberStore::mayBeNewer(*subject, ChangeNumber { written - 1uLL }));
		EXPECT_FALSE(NumberStore::mayBeNewer(*subject, ChangeNumber { written }));
	}

	TEST_F(NumberStoreTest, RebindFollowsAComponentMovedBytewise) {
		alignas(HierarchyComponent) std::array<std::byte, 2uLL * sizeof(HierarchyComponent)> memory {};
		const auto nobody = CachedActorPointer { invalid_actor_guid, nullptr };
		auto* const from = ::new (memory.data()) HierarchyComponent(generate_component_guid(), CachedActorPointer { nobody }, nullptr);
		auto* const to = reinterpret_cast<ptr<HierarchyComponent>>(memory.data() + sizeof(HierarchyComponent));
		const auto placeless = component();

		_clock.advance();
		acquire(*from, 0u, 0u);
		setRender(*from);
		std::memcpy(memory.data() + sizeof(HierarchyComponent), from, sizeof(HierarchyComponent));

		CompactSet<ptr<HierarchyComponent>> moved {};
		moved.insert(to);
		moved.insert(placeless.get());
		NumberStore::rebind(ComponentRange::dynamic(moved), sizeof(HierarchyComponent));

		EXPECT_EQ(changes(), (Vector<Change> { Change { to, false, true } }));
		EXPECT_FALSE(NumberStore::mayBeNewer(*from, ChangeNumber { 0uLL }));
		EXPECT_FALSE(NumberStore::mayBeNewer(*placeless, ChangeNumber { 0uLL }));
		std::destroy_at(to);
	}

	TEST_F(NumberStoreTest, FirstAndLastPlaceLeadToTheirPage) {
		const auto page = make_uptr<NumberPage>();
		EXPECT_EQ(&NumberPage::of(page->numbers.front()), page.get());
		EXPECT_EQ(&NumberPage::of(page->numbers.back()), page.get());
	}
}
