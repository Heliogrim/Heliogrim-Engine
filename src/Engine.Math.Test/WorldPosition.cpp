#include "pch.h"

/**/

#include <type_traits>

import Engine.Common;

using namespace hg::math;
using namespace hg;

namespace hg::test {
	template <typename Type_>
	concept CanAdd = requires(const Type_& a_, const Type_& b_) { a_ + b_; };

	static_assert(not CanAdd<WorldPosition>);
	static_assert(CanAdd<dvec3>);

	TEST(WorldPosition, RelativeToRoundsOnce) {
		const auto subject = WorldPosition { dvec3 { 100'000.25, 0, 0 } };
		const auto origin = WorldPosition { dvec3 { 100'000.0, 0, 0 } };

		EXPECT_EQ(subject.relativeTo(origin), (fvec3 { 0.25f, 0, 0 }));

		// A float cannot hold 1e7 + 0.3, so narrowing the operands first would yield 0.
		const auto farSubject = WorldPosition { dvec3 { 10'000'000.3, 0, 0 } };
		const auto farOrigin = WorldPosition { dvec3 { 10'000'000.0, 0, 0 } };

		EXPECT_EQ(farSubject.relativeTo(farOrigin).x, static_cast<f32>(10'000'000.3 - 10'000'000.0));
		EXPECT_NE(farSubject.relativeTo(farOrigin).x, 0.f);
	}

	TEST(WorldPosition, DifferenceIsDouble) {
		const auto lhs = WorldPosition { dvec3 { 10'000'000.3, 1.0, 0 } };
		const auto rhs = WorldPosition { dvec3 { 10'000'000.0, 0.5, 0 } };

		const auto diff = lhs - rhs;
		static_assert(std::is_same_v<decltype(diff), const dvec3>);

		EXPECT_EQ(diff.x, 10'000'000.3 - 10'000'000.0);
		EXPECT_EQ(diff.y, 0.5);
		EXPECT_NE(diff.x, static_cast<f64>(static_cast<f32>(10'000'000.3) - static_cast<f32>(10'000'000.0)));
	}

	TEST(WorldPosition, PlusFloatOffsetWidensFirst) {
		const auto base = WorldPosition { dvec3 { 10'000'000.0, 0, 0 } };

		// 1e7 + 0.5 only survives when the sum is formed in double (a float sum rounds back to 1e7).
		const auto sum = base + fvec3 { 0.5f, 0, 0 };
		EXPECT_EQ(sum.asDouble().x, 10'000'000.5);

		const auto doubled = base + dvec3 { 0.25, 0, 0 };
		EXPECT_EQ(doubled.asDouble().x, 10'000'000.25);
		EXPECT_EQ((doubled - dvec3 { 0.25, 0, 0 }), base);
	}

	TEST(WorldPosition, Equality) {
		const auto lhs = WorldPosition { dvec3 { 1.0, 2.0, 3.0 } };
		const auto same = WorldPosition { dvec3 { 1.0, 2.0, 3.0 } };
		const auto otherZ = WorldPosition { dvec3 { 1.0, 2.0, 4.0 } };

		EXPECT_TRUE(lhs == same);
		EXPECT_FALSE(lhs != same);
		EXPECT_TRUE(lhs != otherZ);
		EXPECT_FALSE(lhs == otherZ);

		EXPECT_TRUE((WorldPosition {} == WorldPosition { dvec3 { 0.0, 0.0, 0.0 } }));
	}
}
