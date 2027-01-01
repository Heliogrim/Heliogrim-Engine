#include "pch.h"

/**/

import Engine.Common;
import Engine.Graphics.Scene.Gpu;
import std;

using namespace hg;
using namespace hg::engine::graphics::scene;

namespace {
	/** Every key is found, the ranges cover all slots in ascending order, and spare slots carry their bin. */
	void expectValid(ref<const DrawSlots> slots_, const std::span<const DrawSlot> keys_);

	[[nodiscard]] Vector<DrawSlot> keysOf(const u32 bin_, const u32 first_, const u32 count_);
}

namespace hg::test {
	TEST(SceneDrawSlots, EmptyTableFindsNothing) {
		auto slots = DrawSlots {};
		EXPECT_FALSE(slots.find({ 0u, 0u }).has_value());
		EXPECT_TRUE(slots.slots().empty());
	}

	TEST(SceneDrawSlots, ShadowBinsComeAfterAllOthers) {
		EXPECT_LT(slotBinOf(511u, true, false), slotBinOf(0u, false, true));
		EXPECT_NE(slotBinOf(3u, true, false), slotBinOf(3u, false, false));
	}

	TEST(SceneDrawSlots, NewKeyInAnEarlyBinIsASmallAppend) {
		auto slots = DrawSlots {};
		auto keys = keysOf(0u, 0u, 100u);
		keys.append_range(keysOf(4u, 0u, 1000u));
		EXPECT_TRUE(slots.add(keys).layout);
		const auto later = slots.find({ .section = 999u, .bin = 4u }).value();

		const auto key = DrawSlot { .section = 500u, .bin = 0u };
		const auto added = slots.add(std::array { key, key });
		EXPECT_FALSE(added.layout);
		EXPECT_EQ(added.slots, Vector<u32> { 100u });
		EXPECT_EQ(added.entries.size(), 1uz);
		EXPECT_EQ(slots.find({ 999u, 4u }).value(), later);
		keys.push_back(key);
		expectValid(slots, keys);

		const auto again = slots.add(keys);
		EXPECT_FALSE(again.layout);
		EXPECT_TRUE(again.slots.empty());
		EXPECT_TRUE(again.entries.empty());
	}

	TEST(SceneDrawSlots, HalfFullIndexAloneLaysOutAgain) {
		auto slots = DrawSlots {};
		auto keys = Vector<DrawSlot> {};
		for (auto bin = 0u; bin < 4u; ++bin) {
			keys.append_range(keysOf(bin, 0u, 1u));
		}

		EXPECT_TRUE(slots.add(keys).layout);

		constexpr auto perBin = 32u;
		auto fresh = Vector<DrawSlot> {};
		for (auto bin = 0u; bin < 4u; ++bin) {
			fresh.append_range(keysOf(bin, 1u, perBin));
		}

		// Every bin has room, only the index gets more than half full.
		ASSERT_EQ(slots.ranges().size(), 4uz);
		for (const auto& range : slots.ranges()) {
			ASSERT_LE(perBin, range.capacity - range.used);
		}

		ASSERT_GT((slots.used() + fresh.size()) * 2uz, slots.index().size());
		EXPECT_TRUE(slots.add(fresh).layout);
		keys.append_range(fresh);
		expectValid(slots, keys);
	}

	TEST(SceneDrawSlots, FullBinAndNewBinLayOutAgainAndKeepTheKeys) {
		auto slots = DrawSlots {};
		auto keys = keysOf(2u, 0u, 1u);
		EXPECT_TRUE(slots.add(keys).layout);

		const auto room = keysOf(2u, 1u, 64u);
		EXPECT_FALSE(slots.add(room).layout);
		keys.append_range(room);
		const auto over = keysOf(2u, 65u, 1u);
		EXPECT_TRUE(slots.add(over).layout);
		keys.append_range(over);
		expectValid(slots, keys);

		const auto other = keysOf(1u, 0u, 1u);
		EXPECT_TRUE(slots.add(other).layout);
		keys.append_range(other);
		expectValid(slots, keys);
	}

	TEST(SceneDrawSlots, IndexStaysAtMostHalfFull) {
		auto slots = DrawSlots {};
		auto keys = Vector<DrawSlot> {};
		for (auto i = 0u; i < 400u; ++i) {
			const auto fresh = keysOf(i % 5u, i * 50u, 50u);
			std::ignore = slots.add(fresh);
			keys.append_range(fresh);
			ASSERT_LE(slots.used() * 2uz, slots.index().size());
		}
		expectValid(slots, keys);
	}

	TEST(SceneDrawSlots, ClearedTableTakesTheKeysAnew) {
		auto slots = DrawSlots {};
		std::ignore = slots.add(keysOf(0u, 0u, 10u));
		slots.clear();
		EXPECT_FALSE(slots.find({ 0u, 0u }).has_value());

		const auto keys = keysOf(1u, 0u, 3u);
		EXPECT_TRUE(slots.add(keys).layout);
		expectValid(slots, keys);
	}
}

/**/

namespace {
	void expectValid(ref<const DrawSlots> slots_, const std::span<const DrawSlot> keys_) {
		EXPECT_EQ(slots_.used(), keys_.size());
		for (const auto& key : keys_) {
			const auto slot = slots_.find(key);
			ASSERT_TRUE(slot.has_value());
			EXPECT_EQ(slots_.slots()[*slot], key);
		}

		auto next = 0u;
		auto lastBin = Opt<u32> {};
		for (const auto& range : slots_.ranges()) {
			EXPECT_EQ(range.first, next);
			EXPECT_TRUE(not lastBin.has_value() || *lastBin < range.bin);
			EXPECT_GE(range.capacity, range.used);
			for (auto i = 0u; i < range.capacity; ++i) {
				const auto& slot = slots_.slots()[range.first + i];
				ASSERT_EQ(slot.bin, range.bin);
				ASSERT_EQ(slot.section == u32_max, i >= range.used);
			}
			next += range.capacity;
			lastBin = SomeVal<u32>(range.bin);
		}
		EXPECT_EQ(next, slots_.slots().size());
	}

	Vector<DrawSlot> keysOf(const u32 bin_, const u32 first_, const u32 count_) {
		auto out = Vector<DrawSlot> {};
		for (auto i = 0u; i < count_; ++i) {
			out.emplace_back(first_ + i, bin_);
		}
		return out;
	}
}
