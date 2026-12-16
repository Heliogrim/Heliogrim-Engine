#include <gtest/gtest.h>

/**/

import std;
import Engine.Common;
import Engine.Memory;

using namespace hg::engine::memory;
using namespace hg;

namespace HgMemory {
	namespace {
		struct BumpDomain {
			constexpr static Tag tag = Tag::eRender;
		};
	}

	static_assert(IsAllocator<Bump<BumpDomain>>);

	TEST(Bump, AlignsEveryRequest) {
		PagePool pool { Tag::eRender };
		Arena<BumpDomain> arena { pool };
		Bump<BumpDomain> bump { arena };

		constexpr std::array<std::pair<std::size_t, std::size_t>, 3uz> requests { { { 1uz, 1uz }, { 3uz, 8uz }, { 24uz, 64uz } } };
		for (const auto& [size, align] : requests) {
			auto* p = bump.allocate(size, align);
			EXPECT_EQ(reinterpret_cast<std::uintptr_t>(p) % align, 0uz);
		}
	}

	TEST(Bump, SpillsToNextPage) {
		PagePool pool { Tag::eRender };
		Arena<BumpDomain> arena { pool };
		const auto before = snapshot(Tag::eRender);
		{
			Bump<BumpDomain> bump { arena };
			// 24 KiB: two fit one page payload, the third spills
			for (auto i = 0uz; i < 3uz; ++i) {
				EXPECT_NE(bump.allocate(24uz * 1024uz, 16uz), nullptr);
			}
		}

		EXPECT_EQ(pool.heldPages(), 2uLL);
		EXPECT_EQ(snapshot(Tag::eRender).upstreamAllocs - before.upstreamAllocs, 2uLL);
	}

	TEST(Bump, ReleaseReturnsPagesToArena) {
		PagePool pool { Tag::eRender };
		Arena<BumpDomain> arena { pool };

		auto* first = static_cast<ptr<void>>(nullptr);
		{
			Bump<BumpDomain> bump { arena };
			first = bump.allocate(40uz * 1024uz, 16uz);
			(void)bump.allocate(40uz * 1024uz, 16uz);
			(void)bump.allocate(40uz * 1024uz, 16uz);
			bump.release();
		}

		Bump<BumpDomain> again { arena };
		EXPECT_EQ(again.allocate(40uz * 1024uz, 16uz), first);
	}

	TEST(Bump, LargeRequestGetsDedicatedSpan) {
		PagePool pool { Tag::eRender };
		Arena<BumpDomain> arena { pool };
		const auto before = snapshot(Tag::eRender);

		Bump<BumpDomain> bump { arena };
		auto* p = bump.allocate(150uz * 1024uz, 16uz);
		EXPECT_EQ(reinterpret_cast<std::uintptr_t>(p) % 16uz, 0uz);
		EXPECT_EQ(snapshot(Tag::eRender).pages - before.pages, 3uLL);

		bump.release();
		arena.reset();
		EXPECT_EQ(snapshot(Tag::eRender).upstreamFrees - before.upstreamFrees, 1uLL);
	}

	TEST(Bump, UsedBytesPublishedOnRelease) {
		PagePool pool { Tag::eRender };
		Arena<BumpDomain> arena { pool };
		const auto before = snapshot(Tag::eRender);

		Bump<BumpDomain> bump { arena };
		(void)bump.allocate(100uz, 8uz);
		(void)bump.allocate(200uz, 8uz);
		EXPECT_EQ(bump.usedBytes(), 304uLL);
		bump.release();

		EXPECT_EQ(snapshot(Tag::eRender).usedBytes - before.usedBytes, 304uLL);
	}

	TEST(Bump, ReusableAfterRelease) {
		PagePool pool { Tag::eRender };
		Arena<BumpDomain> arena { pool };
		Bump<BumpDomain> bump { arena };

		(void)bump.allocate(8uz, 8uz);
		bump.release();
		EXPECT_NE(bump.allocate(8uz, 8uz), nullptr);
		bump.release();
		arena.reset();

		EXPECT_EQ(pool.outstandingPages(), 0uLL);
	}

	TEST(Bump, ReleaseOfMovedFromIsNoop) {
		PagePool pool { Tag::eRender };
		Arena<BumpDomain> arena { pool };
		Bump<BumpDomain> from { arena };
		(void)from.allocate(8uz, 8uz);

		Bump<BumpDomain> to { std::move(from) };
		from.release();
		EXPECT_GE(to.usedBytes(), 8uLL);
		to.release();
		arena.reset();

		EXPECT_EQ(pool.outstandingPages(), 0uLL);
	}

	TEST(Bump, PayloadBoundarySplitsPageFromSpan) {
		PagePool pool { Tag::eRender };
		Arena<BumpDomain> arena { pool };
		const auto before = snapshot(Tag::eRender);

		Bump<BumpDomain> bump { arena };
		EXPECT_NE(bump.allocate(PagePool::payload - 16uz, 16uz), nullptr);
		bump.release();
		arena.reset();
		EXPECT_EQ(snapshot(Tag::eRender).upstreamFrees - before.upstreamFrees, 0uLL);
		EXPECT_EQ(pool.heldPages(), 1uLL);

		EXPECT_NE(bump.allocate(PagePool::payload, 1uz), nullptr);
		bump.release();
		arena.reset();
		EXPECT_EQ(snapshot(Tag::eRender).upstreamFrees - before.upstreamFrees, 1uLL);
	}

	TEST(Bump, PeakUsedPublishedAtEndCycle) {
		PagePool pool { Tag::eRender };
		Arena<BumpDomain> arena { pool };
		// drop what earlier tests left in the tag-wide counter
		pool.endCycle();
		const auto baseline = snapshot(Tag::eRender);

		Bump<BumpDomain> bump { arena };
		(void)bump.allocate(100uz, 8uz);
		(void)bump.allocate(200uz, 8uz);
		bump.release();
		EXPECT_GT(snapshot(Tag::eRender).inPageWasteBytes - baseline.inPageWasteBytes, 0uLL);
		pool.endCycle();

		EXPECT_EQ(snapshot(Tag::eRender).inPageWasteBytes, 0uLL);
		EXPECT_EQ(snapshot(Tag::eRender).lastCycleUsedBytes, 304uLL);
		EXPECT_EQ(snapshot(Tag::eRender).usedBytes, 0uLL);
		arena.reset();
	}
}
