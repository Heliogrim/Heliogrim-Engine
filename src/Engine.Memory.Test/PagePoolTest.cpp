#include <gtest/gtest.h>

/**/

import std;
import Engine.Common;
import Engine.Memory;

using namespace hg::engine::memory;
using namespace hg;

namespace HgMemory {
	TEST(PagePool, AcquireIsPageAligned) {
		PagePool pool { Tag::eRender };
		auto* page = pool.acquire();
		EXPECT_EQ(reinterpret_cast<std::uintptr_t>(page) % PagePool::pageSize, 0uLL);
		pool.release(page);
	}

	TEST(PagePool, ReleasedPageIsReused) {
		PagePool pool { Tag::eRender };
		const auto before = snapshot(Tag::eRender);

		auto* first = pool.acquire();
		pool.release(first);
		auto* second = pool.acquire();

		EXPECT_EQ(first, second);
		EXPECT_EQ(snapshot(Tag::eRender).upstreamAllocs - before.upstreamAllocs, 1uLL);
		pool.release(second);
	}

	TEST(PagePool, HeldCountsFreePages) {
		PagePool pool { Tag::eRender };
		const auto before = snapshot(Tag::eRender);

		auto* a = pool.acquire();
		auto* b = pool.acquire();
		auto* c = pool.acquire();
		pool.release(a);
		pool.release(b);

		EXPECT_EQ(pool.heldPages(), 3uLL);
		EXPECT_EQ(pool.outstandingPages(), 1uLL);
		EXPECT_EQ(snapshot(Tag::eRender).heldBytes - before.heldBytes, 3uLL * PagePool::pageSize);
		pool.release(c);
	}

	TEST(PagePool, LargeSpanCoversRequest) {
		PagePool pool { Tag::eRender };
		const auto before = snapshot(Tag::eRender);

		auto* span = pool.acquireLarge(200uLL * 1024uLL);
		EXPECT_EQ(pool.heldPages(), 0uLL);
		EXPECT_EQ(span->pages, 4u);
		EXPECT_EQ(reinterpret_cast<std::uintptr_t>(span) % PagePool::pageSize, 0uLL);

		pool.releaseLarge(span);
		EXPECT_EQ(snapshot(Tag::eRender).upstreamFrees - before.upstreamFrees, 1uLL);
	}

	TEST(PagePool, DestructorReturnsAll) {
		const auto before = snapshot(Tag::eRender);
		{
			PagePool pool { Tag::eRender };
			std::array<ptr<PageHeader>, 5uz> pages {};
			for (auto& page : pages) {
				page = pool.acquire();
			}
			for (auto* page : pages) {
				pool.release(page);
			}
		}

		const auto after = snapshot(Tag::eRender);
		EXPECT_EQ(after.heldBytes, before.heldBytes);
		EXPECT_EQ(after.upstreamFrees - before.upstreamFrees, after.upstreamAllocs - before.upstreamAllocs);
	}
}
