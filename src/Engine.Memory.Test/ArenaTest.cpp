#include <gtest/gtest.h>

/**/

import std;
import Engine.Common;
import Engine.Memory;

using namespace hg::engine::memory;
using namespace hg;

namespace HgMemory {
	namespace {
		struct TestDomain {
			constexpr static Tag tag = Tag::eRender;
		};
	}

	static_assert(IsAllocator<Arena<TestDomain>>);
	static_assert(not IsAllocator<int>);

	TEST(Arena, TakeAndReturnReuses) {
		PagePool pool { Tag::eRender };
		Arena<TestDomain> arena { pool };
		const auto before = snapshot(Tag::eRender);

		auto* first = arena.takePage();
		arena.returnPages(first);
		auto* second = arena.takePage();

		EXPECT_EQ(first, second);
		EXPECT_EQ(snapshot(Tag::eRender).upstreamAllocs - before.upstreamAllocs, 1uLL);
		arena.returnPages(second);
	}

	TEST(Arena, ResetReturnsToPool) {
		PagePool pool { Tag::eRender };
		Arena<TestDomain> arena { pool };
		const auto before = snapshot(Tag::eRender);

		auto* a = arena.takePage();
		auto* b = arena.takePage();
		auto* c = arena.takePage();
		c->next = nullptr;
		b->next = c;
		a->next = b;
		arena.returnPages(a);
		arena.reset();

		EXPECT_EQ(pool.outstandingPages(), 0uLL);
		EXPECT_EQ(pool.heldPages(), 3uLL);
		EXPECT_EQ(snapshot(Tag::eRender).arenaResets - before.arenaResets, 1uLL);
	}

	TEST(Arena, LockedAllocateAligns) {
		PagePool pool { Tag::eRender };
		Arena<TestDomain> arena { pool };

		auto* a = arena.allocate(3uz, 1uz);
		auto* b = arena.allocate(24uz, 64uz);
		EXPECT_NE(a, nullptr);
		EXPECT_EQ(reinterpret_cast<std::uintptr_t>(b) % 64uz, 0uz);
	}

	TEST(Arena, LargeAllocateTakesASpan) {
		PagePool pool { Tag::eRender };
		Arena<TestDomain> arena { pool };
		const auto before = snapshot(Tag::eRender);

		auto* p = arena.allocate(PagePool::pageSize * 2uLL, 64uz);

		EXPECT_EQ(reinterpret_cast<std::uintptr_t>(p) % 64uz, 0uz);
		EXPECT_EQ(snapshot(Tag::eRender).upstreamAllocs - before.upstreamAllocs, 1uLL);
		arena.reset();
		EXPECT_EQ(snapshot(Tag::eRender).upstreamFrees - before.upstreamFrees, 1uLL);
	}

	TEST(Arena, LockedAllocateSpillsToNextPage) {
		PagePool pool { Tag::eRender };
		Arena<TestDomain> arena { pool };
		const auto before = snapshot(Tag::eRender);

		// 40 KiB: no two fit one page payload
		for (auto i = 0uz; i < 3uz; ++i) {
			EXPECT_NE(arena.allocate(40uz * 1024uz, 16uz), nullptr);
		}

		EXPECT_EQ(snapshot(Tag::eRender).upstreamAllocs - before.upstreamAllocs, 3uLL);
		EXPECT_EQ(pool.outstandingPages(), 3uLL);
		arena.reset();
		EXPECT_EQ(pool.outstandingPages(), 0uLL);
	}

	TEST(Arena, PayloadBoundarySplitsPageFromSpan) {
		PagePool pool { Tag::eRender };
		Arena<TestDomain> arena { pool };
		const auto before = snapshot(Tag::eRender);

		// the largest request that still fits a page payload stays on a page
		EXPECT_NE(arena.allocate(PagePool::payload - 16uz, 16uz), nullptr);
		arena.reset();
		EXPECT_EQ(snapshot(Tag::eRender).upstreamFrees - before.upstreamFrees, 0uLL);
		EXPECT_EQ(pool.heldPages(), 1uLL);

		// one byte more than the payload takes a span, freed upstream on reset
		EXPECT_NE(arena.allocate(PagePool::payload, 1uz), nullptr);
		arena.reset();
		EXPECT_EQ(snapshot(Tag::eRender).upstreamFrees - before.upstreamFrees, 1uLL);
	}

	TEST(Arena, ZeroSizeAllocateTakesNoPage) {
		PagePool pool { Tag::eRender };
		Arena<TestDomain> arena { pool };
		const auto before = snapshot(Tag::eRender);

		(void)arena.allocate(0uz, 1uz);

		EXPECT_EQ(snapshot(Tag::eRender).upstreamAllocs - before.upstreamAllocs, 0uLL);
		EXPECT_EQ(pool.outstandingPages(), 0uLL);
	}
}
