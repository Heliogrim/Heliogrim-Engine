#include <gtest/gtest.h>

/**/

#include "TestSchedulerEngine.hpp"

import std;
import Engine.Common;
import Engine.Memory;
import Engine.Scheduler;

using namespace hg::engine::memory;
using namespace hg::engine::scheduler;
using namespace hg;

namespace HgMemory {
	namespace {
		struct AllocDomain {
			constexpr static Tag tag = Tag::eRender;
		};
	}

	namespace {
		template <typename Value_>
		[[nodiscard]] Vector<Value_> toPlain(const std::span<const Value_> from_) {
			return Vector<Value_>(from_.begin(), from_.end());
		}
	}

	TEST(Arena, ConcurrentTakeReturn) {
		PagePool pool { Tag::eRender };
		std::atomic<u32> clashes { 0uL };
		std::atomic<u32> arrived { 0uL };
		{
			Arena<AllocDomain> arena { pool };
			SchedulerModule::structuredRuntimeTest(
				4u,
				[&](nmpt<engine::Scheduler> s_) {
					JoinCounter done { 8u };
					for (auto id = 1uz; id <= 8uz; ++id) {
						s_->exec(
							task::make_task(
								[&, id] {
									for (auto i = 0uz; i < 10000uz; ++i) {
										auto* page = arena.takePage();
										auto* mark = reinterpret_cast<std::atomic<std::size_t>*>(page + 1);
										// a page handed to two fibers would hold a foreign id after the yield
										new (mark) std::atomic<std::size_t> { id };
										if (i == 0uz) {
											// every fiber holds a page at once before any returns
											arrived.fetch_add(1uL);
											while (arrived.load() < 8uL) {
												fiber::self::yield();
											}
										}
										fiber::self::yield();
										if (mark->load() != id) {
											clashes.fetch_add(1uL);
										}
										arena.returnPages(page);
									}
									done.done();
								}
							)
						);
					}
					done.wait();
				}
			);
		}
		EXPECT_EQ(clashes.load(), 0uL);
		EXPECT_EQ(arrived.load(), 8uL);
		EXPECT_EQ(pool.outstandingPages(), 0uLL);
	}

	TEST(ArenaVector, UsesTheBump) {
		PagePool pool { Tag::eRender };
		Arena<AllocDomain> arena { pool };
		const auto before = snapshot(Tag::eRender);

		Bump<AllocDomain> bump { arena };
		ArenaVector<u64, Bump<AllocDomain>> values { alloc<u64>(bump) };
		for (auto i = 0uLL; i < 1000uLL; ++i) {
			values.push_back(i);
		}

		// growth 1,2,4..1024 u64 sums to under 16 KiB: one page, one upstream call
		EXPECT_EQ(snapshot(Tag::eRender).upstreamAllocs - before.upstreamAllocs, 1uLL);
		const auto at = reinterpret_cast<std::uintptr_t>(values.data());
		const auto page = at & ~(PagePool::pageSize - 1uLL);
		EXPECT_GT(at, page);
		EXPECT_LT(at, page + PagePool::pageSize);
		EXPECT_EQ(values[999uz], 999uLL);
	}

	TEST(ArenaVector, MoveKeepsSource) {
		PagePool pool { Tag::eRender };
		Arena<AllocDomain> arena { pool };
		Bump<AllocDomain> bump { arena };

		ArenaVector<u64, Bump<AllocDomain>> a { alloc<u64>(bump) };
		a.push_back(1uLL);
		auto b = std::move(a);
		EXPECT_EQ(b.get_allocator(), alloc<u64>(bump));
	}

	TEST(ArenaVector, CopyKeepsSource) {
		PagePool pool { Tag::eRender };
		Arena<AllocDomain> arena { pool };
		Bump<AllocDomain> bump { arena };

		ArenaVector<u64, Bump<AllocDomain>> a { alloc<u64>(bump) };
		a.push_back(1uLL);
		auto b = a;
		EXPECT_EQ(b.get_allocator(), a.get_allocator());
		EXPECT_EQ(b, a);
	}

	TEST(ArenaVector, ToPlainYieldsStdAllocator) {
		static_assert(std::same_as<decltype(toPlain(std::span<const u64> {})), Vector<u64>>);

		PagePool pool { Tag::eRender };
		Arena<AllocDomain> arena { pool };
		Bump<AllocDomain> bump { arena };

		ArenaVector<u64, Bump<AllocDomain>> a { alloc<u64>(bump) };
		a.push_back(7uLL);
		a.push_back(9uLL);
		const auto plain = toPlain(std::span<const u64> { a });
		EXPECT_EQ(plain.size(), 2uz);
		EXPECT_EQ(plain[1uz], 9uLL);
	}

	TEST(ArenaVector, SwapExchangesAllocatorsAndStorage) {
		PagePool pool { Tag::eRender };
		Arena<AllocDomain> arena { pool };
		Bump<AllocDomain> first { arena };
		Bump<AllocDomain> second { arena };

		ArenaVector<u64, Bump<AllocDomain>> a { alloc<u64>(first) };
		ArenaVector<u64, Bump<AllocDomain>> b { alloc<u64>(second) };
		a.push_back(1uLL);
		b.push_back(2uLL);
		b.push_back(3uLL);
		const auto* aData = a.data();
		const auto* bData = b.data();

		a.swap(b);

		EXPECT_EQ(a.get_allocator(), alloc<u64>(second));
		EXPECT_EQ(b.get_allocator(), alloc<u64>(first));
		EXPECT_EQ(a.data(), bData);
		EXPECT_EQ(b.data(), aData);
		EXPECT_EQ(a.size(), 2uz);
	}

	TEST(ArenaVector, MoveAssignPropagatesCopyAssignDoesNot) {
		PagePool pool { Tag::eRender };
		Arena<AllocDomain> arena { pool };
		Bump<AllocDomain> first { arena };
		Bump<AllocDomain> second { arena };

		ArenaVector<u64, Bump<AllocDomain>> a { alloc<u64>(first) };
		a.push_back(1uLL);
		ArenaVector<u64, Bump<AllocDomain>> copied { alloc<u64>(second) };
		copied = a;
		EXPECT_EQ(copied.get_allocator(), alloc<u64>(second));
		EXPECT_EQ(copied, a);

		ArenaVector<u64, Bump<AllocDomain>> moved { alloc<u64>(second) };
		moved = std::move(a);
		EXPECT_EQ(moved.get_allocator(), alloc<u64>(first));
		EXPECT_EQ(moved.size(), 1uz);
	}
}
