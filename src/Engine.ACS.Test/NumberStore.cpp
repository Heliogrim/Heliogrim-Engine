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

	TEST_F(NumberStoreTest, FirstAndLastPlaceLeadToTheirPage) {
		const auto page = make_uptr<NumberPage>();
		EXPECT_EQ(&NumberPage::of(page->numbers.front()), page.get());
		EXPECT_EQ(&NumberPage::of(page->numbers.back()), page.get());
	}
}
