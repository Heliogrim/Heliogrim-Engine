#include "pch.h"

/**/

import Engine.Common;

using namespace hg;

namespace Common {
	TEST(GuidOps, DefaultIsZeroAndFalsy) {
		const Guid guid {};

		EXPECT_EQ(guid.pre, 0u);
		EXPECT_EQ(guid.c0, 0u);
		EXPECT_EQ(guid.c1, 0u);
		EXPECT_EQ(guid.post, 0uLL);
		EXPECT_FALSE(static_cast<bool>(guid));
		EXPECT_TRUE(not guid);
	}

	TEST(GuidOps, AnyNonZeroComponentIsTruthy) {
		EXPECT_TRUE(static_cast<bool>(Guid { 1u, 0u, 0u, 0uLL }));
		EXPECT_TRUE(static_cast<bool>(Guid { 0u, 1u, 0u, 0uLL }));
		EXPECT_TRUE(static_cast<bool>(Guid { 0u, 0u, 1u, 0uLL }));
		EXPECT_TRUE(static_cast<bool>(Guid { 0u, 0u, 0u, 1uLL }));
	}

	TEST(GuidOps, EqualityComparesAllComponents) {
		const Guid base { 1u, 2u, 3u, 4uLL };

		EXPECT_EQ(base, (Guid { 1u, 2u, 3u, 4uLL }));
		EXPECT_NE(base, (Guid { 9u, 2u, 3u, 4uLL }));
		EXPECT_NE(base, (Guid { 1u, 9u, 3u, 4uLL }));
		EXPECT_NE(base, (Guid { 1u, 2u, 9u, 4uLL }));
		EXPECT_NE(base, (Guid { 1u, 2u, 3u, 9uLL }));
	}

	TEST(GuidOps, GenerateYieldsDistinctNonZeroGuids) {
		Guid a {}, b {};
		GuidGenerate(a);
		GuidGenerate(b);

		EXPECT_TRUE(static_cast<bool>(a));
		EXPECT_NE(a, b);
	}

	TEST(GuidOps, HashIsStableAndSpreads) {
		const Guid a { 1u, 2u, 3u, 4uLL };
		const Guid b { 1u, 2u, 3u, 5uLL };

		EXPECT_EQ(std::hash<Guid> {}(a), std::hash<Guid> {}(Guid { 1u, 2u, 3u, 4uLL }));
		EXPECT_NE(std::hash<Guid> {}(a), std::hash<Guid> {}(b));
	}

	TEST(GuidOps, UsableAsUnorderedKey) {
		std::unordered_set<Guid> set {};
		Guid a {}, b {};
		GuidGenerate(a);
		GuidGenerate(b);

		set.insert(a);
		set.insert(b);
		set.insert(a);

		EXPECT_EQ(set.size(), 2uLL);
		EXPECT_TRUE(set.contains(a));
	}

	TEST(GuidOps, OrderingIsStrictAndConsistent) {
		const Guid low { 1u, 0u, 0u, 0uLL };
		const Guid high { 2u, 0u, 0u, 0uLL };

		EXPECT_TRUE(low < high);
		EXPECT_FALSE(high < low);
		EXPECT_FALSE(low < low);
		EXPECT_TRUE(high > low);
		EXPECT_TRUE((low <=> high) < 0);
		EXPECT_TRUE((low <=> low) == 0);
	}

	// Ordering is defined on the binary representation: two adjacent u64, first one dominates.
	TEST(GuidOps, OrderingFollowsBinaryRepresentation) {
		const Guid a { 0u, 0u, 0u, 1uLL };
		const Guid b { 0u, 0u, 0u, 2uLL };
		const Guid c { 1u, 0u, 0u, 0uLL };

		EXPECT_TRUE(a < b);
		EXPECT_TRUE(b > a);
		EXPECT_FALSE(b < a);

		// Second u64 (post) is only a tie breaker for the first one (pre, c0, c1).
		EXPECT_TRUE(a < c);
		EXPECT_TRUE(b < c);
		EXPECT_FALSE(c < b);
	}

	TEST(GuidFormatTest, EncodeJoinsComponentsWithDash) {
		EXPECT_EQ(encodeGuid4228(Guid { 1u, 2u, 3u, 4uLL }), "1-2-3-4");
	}

	TEST(GuidFormatTest, DecodeRoundTrip) {
		const Guid guid { 0xDEADBEEFu, 0x1234u, 0x5678u, 0x0123456789ABCDEFuLL };

		EXPECT_EQ(decodeGuid4228(encodeGuid4228(guid)), guid);
	}

	TEST(GuidFormatTest, DecodeZeroGuid) {
		EXPECT_EQ(decodeGuid4228("0-0-0-0"), (Guid {}));
	}

	TEST(GuidFormatTest, DecodeMaximumComponents) {
		const Guid guid { 0xFFFFFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFFFFFFFFFFFFFuLL };

		EXPECT_EQ(decodeGuid4228(encodeGuid4228(guid)), guid);
	}

	TEST(GuidFormatTest, TryDecodeIsStrict) {
		const auto guid = Guid { 1u, 2u, 3u, 4uLL };
		const auto ok = try_decode_guid4228(encodeGuid4228(guid));
		ASSERT_TRUE(ok.has_value());
		EXPECT_EQ(ok.value(), guid);
		for (const auto* bad : { "12", "1.5", "2-sided", "1-2-3", "1-2-3-4-5", "", "-1-2-3-4", "1-2-3-" }) {
			EXPECT_FALSE(try_decode_guid4228(bad).has_value()) << bad;
		}
	}

	TEST(GuidFormatTest, DecodeGarbageThrows) {
		EXPECT_ANY_THROW((void)decodeGuid4228("not-a-guid"));
	}

	TEST(GuidFromNameTest, DeterministicAndNameSensitive) {
		EXPECT_EQ(guidFromName("world/a"), guidFromName("world/a"));
		EXPECT_NE(guidFromName("world/a"), guidFromName("world/b"));
	}
}
