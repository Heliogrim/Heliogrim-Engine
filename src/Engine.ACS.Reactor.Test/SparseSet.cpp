#include "pch.h"

/**/

import Engine.ACS;
import Engine.ACS.Reactor;
import Engine.Common;

using namespace hg::engine::acs;
using namespace hg;

namespace Acs {
	namespace {
		constexpr auto testDomain = DomainId { 3u };

		[[nodiscard]] Handle key(const u64 uid_, const u32 slot_, const DomainId domain_ = testDomain) {
			return Handle::make(Uid { uid_ }, Location::make(domain_, SlotIndex { slot_ }));
		}
	}

	TEST(SparseSet, InsertContainsErase) {
		auto set = SparseSet { testDomain };
		const auto h = key(1uL, 5u);

		EXPECT_TRUE(set.insert(h));
		EXPECT_FALSE(set.insert(h));
		EXPECT_TRUE(set.contains(h));
		EXPECT_EQ(set.size(), 1u);

		EXPECT_TRUE(set.erase(h));
		EXPECT_FALSE(set.erase(h));
		EXPECT_FALSE(set.contains(h));
		EXPECT_EQ(set.size(), 0u);
	}

	TEST(SparseSet, EraseSwapsLast) {
		auto set = SparseSet { testDomain };
		const auto a = key(1uL, 1u), b = key(2uL, 2u), c = key(3uL, 3u);
		set.insert(a);
		set.insert(b);
		set.insert(c);

		ASSERT_TRUE(set.erase(a));
		const auto dense = set.dense();
		ASSERT_EQ(dense.size(), 2u);
		EXPECT_EQ(dense[0].uid(), c.uid());
		EXPECT_EQ(dense[1].uid(), b.uid());
		EXPECT_TRUE(set.contains(b));
		EXPECT_TRUE(set.contains(c));
	}

	TEST(SparseSet, StaleUidIsAbsent) {
		auto set = SparseSet { testDomain };
		ASSERT_TRUE(set.insert(key(1uL, 7u)));

		EXPECT_FALSE(set.contains(key(2uL, 7u)));
		EXPECT_FALSE(set.erase(key(2uL, 7u)));
		EXPECT_FALSE(set.insert(key(2uL, 7u)));
		EXPECT_EQ(set.size(), 1u);
		EXPECT_TRUE(set.contains(key(1uL, 7u)));
	}

	TEST(SparseSet, WrongDomainRejected) {
		auto set = SparseSet { testDomain };
		const auto other = key(1uL, 1u, DomainId { 4u });

		EXPECT_FALSE(set.insert(other));
		EXPECT_FALSE(set.contains(other));
		EXPECT_EQ(set.size(), 0u);
	}

	TEST(SparseSet, InvalidKeyRejected) {
		auto set = SparseSet { testDomain };

		EXPECT_FALSE(set.insert(Handle {}));
		EXPECT_FALSE(set.insert(key(1uL, Location::slotMask)));
		EXPECT_EQ(set.size(), 0u);
	}

	TEST(SparseSet, SparsePagesOnDemand) {
		auto set = SparseSet { testDomain };
		const auto lo = key(1uL, 0u), hi = key(2uL, Location::slotMask - 1u);

		EXPECT_TRUE(set.insert(lo));
		EXPECT_TRUE(set.insert(hi));
		EXPECT_TRUE(set.contains(lo));
		EXPECT_TRUE(set.contains(hi));
		EXPECT_EQ(set.size(), 2u);
	}

	TEST(SparseSet, ClearKeepsWorking) {
		auto set = SparseSet { testDomain };
		for (u32 i = 0; i < 10'000u; ++i) {
			ASSERT_TRUE(set.insert(key(i + 1uL, i)));
		}

		set.clear();
		EXPECT_EQ(set.size(), 0u);
		for (u32 i = 0; i < 10'000u; ++i) {
			ASSERT_FALSE(set.contains(key(i + 1uL, i)));
		}

		EXPECT_TRUE(set.insert(key(1uL, 0u)));
		EXPECT_TRUE(set.contains(key(1uL, 0u)));
	}
}
