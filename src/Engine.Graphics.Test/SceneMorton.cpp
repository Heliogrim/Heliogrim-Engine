#include "pch.h"

/**/

import Engine.Common;
import Engine.Graphics.Scene.Gpu;
import std;

using namespace hg;
using namespace hg::engine::graphics::scene;

namespace {
	[[nodiscard]] f64 blockVolume(std::span<const math::fvec3> centres_, std::span<const u32> order_);

	[[nodiscard]] Vector<u32> identity(const u32 count_);
}

namespace hg::test {
	TEST(SceneMorton, KnownCodesForUnitAxes) {
		EXPECT_EQ(mortonCode(0u, 0u, 0u), 0u);
		EXPECT_EQ(mortonCode(1u, 0u, 0u), 1u);
		EXPECT_EQ(mortonCode(0u, 1u, 0u), 2u);
		EXPECT_EQ(mortonCode(0u, 0u, 1u), 4u);
		EXPECT_EQ(mortonCode(2u, 0u, 0u), 8u);
		EXPECT_EQ(mortonCode(1023u, 1023u, 1023u), 0x3FFFFFFFu);

		// The maximum of the bounds stays in the last cell, an overflow would sort it to the front.
		const auto centres = Vector<math::fvec3> {
			{ 0.F, 0.F, 1.F }, { 0.F, 1.F, 0.F }, { 1.F, 0.F, 0.F }, { 0.F, 0.F, 0.F }
		};
		EXPECT_EQ(mortonOrder(centres), (Vector<u32> { 3u, 2u, 1u, 0u }));
	}

	TEST(SceneMorton, KeepsInputOrderOfEqualCentres) {
		auto centres = Vector<math::fvec3> {};
		auto expected = Vector<u32> {};
		for (auto i = 0u; i < 200u; ++i) {
			centres.emplace_back(i % 2u == 0u ? 1.F : 0.F);
		}
		for (auto i = 1u; i < 200u; i += 2u) {
			expected.push_back(i);
		}
		for (auto i = 0u; i < 200u; i += 2u) {
			expected.push_back(i);
		}

		EXPECT_EQ(mortonOrder(centres), expected);
	}

	TEST(SceneMorton, ShrinksBlockBounds) {
		auto random = std::mt19937 { 42u };
		auto distribution = std::uniform_real_distribution<f32> { -100.F, 100.F };
		auto centres = Vector<math::fvec3>(1024uz);
		for (auto& centre : centres) {
			centre.x = distribution(random);
			centre.y = distribution(random);
			centre.z = distribution(random);
		}

		const auto order = mortonOrder(centres);
		EXPECT_TRUE(std::ranges::is_permutation(order, identity(1024u)));
		EXPECT_LT(blockVolume(centres, order), blockVolume(centres, identity(1024u)));
	}

	TEST(SceneMorton, HandlesZeroExtent) {
		EXPECT_TRUE(mortonOrder({}).empty());

		const auto point = Vector<math::fvec3>(100uz, math::fvec3 { 5.F });
		EXPECT_EQ(mortonOrder(point), identity(100u));

		const auto line = Vector<math::fvec3> { { 2.F, 7.F, 7.F }, { 0.F, 7.F, 7.F }, { 1.F, 7.F, 7.F } };
		EXPECT_EQ(mortonOrder(line), (Vector<u32> { 1u, 2u, 0u }));
	}

	TEST(SceneMortonDeathTest, NonFiniteCentreAsserts) {
		const auto centres = Vector<math::fvec3> { { 0.F, std::numeric_limits<f32>::infinity(), 0.F } };
		EXPECT_DEATH(std::ignore = mortonOrder(centres), "");
	}
}

/**/

namespace {
	f64 blockVolume(std::span<const math::fvec3> centres_, std::span<const u32> order_) {
		auto volume = 0.0;
		for (auto first = 0uz; first < order_.size(); first += 64uz) {
			auto min = centres_[order_[first]];
			auto max = min;
			for (const auto index : order_.subspan(first, std::min(64uz, order_.size() - first))) {
				min = math::compMin<f32>(min, centres_[index]);
				max = math::compMax<f32>(max, centres_[index]);
			}

			volume += static_cast<f64>(max.x - min.x) * static_cast<f64>(max.y - min.y) * static_cast<f64>(max.z - min.z);
		}

		return volume;
	}

	Vector<u32> identity(const u32 count_) {
		auto result = Vector<u32>(count_);
		std::iota(result.begin(), result.end(), 0u);
		return result;
	}
}
