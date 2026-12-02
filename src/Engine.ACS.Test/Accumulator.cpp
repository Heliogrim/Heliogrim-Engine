#include "pch.h"

/**/

import Engine.ACS;
import Engine.Common;

using namespace hg::engine::acs;
using namespace hg;

namespace Acs {
	namespace {
		struct Vitals {
			s32 health;
			s32 incomingHeal;
			s32 lowest;
			f32 warmth;
		};

		struct Wind {
			math::vec3 drift;
		};

		struct World {
			Vector<Vitals> components;
			Vector<Uid> live;

			explicit World(u32 slots_) :
				components(slots_, Vitals { 0, 100, 7, 0.f }),
				live(slots_, Uid { 1uLL }) {}

			[[nodiscard]] ResolvedComponent resolve(Target subject_) {
				const auto slot = static_cast<u32>(subject_.handle.slot());
				if (slot >= live.size() || live[slot] != subject_.handle.uid()) {
					return { nullptr, false };
				}
				return { std::addressof(components[slot]), true };
			}
		};

		[[nodiscard]] Target target(u64 uid_, u32 slot_) {
			return Target { Handle::make(Uid { uid_ }, Location::make(DomainId { 1u }, SlotIndex { slot_ })) };
		}

		struct Fixture {
			MessageTable table;
			MessageId heal;
			MessageId lowest;
			MessageId health;

			Fixture() {
				heal = *table.registerAccumulator<&Vitals::incomingHeal, Sum>();
				lowest = *table.registerAccumulator<&Vitals::lowest, Min>();
				health = *table.registerAccumulator<&Vitals::health, Max>();
			}
		};

		void add(ref<AccumulatorWriter> w_, ref<Sender> s_, Target to_, MessageId id_, s32 v_) {
			std::byte bytes[4];
			std::memcpy(bytes, &v_, 4uz);
			w_.add(s_, to_, id_, bytes);
		}

		void fold(ref<const Fixture> fx_, ref<World> world_, ref<const CombinedSet> set_, ref<ApplyCounters> c_, u32& touched_) {
			foldCombined(
				fx_.table,
				set_,
				[&](Target subject_, ref<const MessageInfo>, u16) { return world_.resolve(subject_); },
				[&](Target, ptr<const void>) { ++touched_; },
				c_
			);
		}
	}

	TEST(Accumulator, OneOperationPerField) {
		auto table = MessageTable {};
		EXPECT_TRUE((table.registerAccumulator<&Vitals::incomingHeal, Sum>().has_value()));
		const auto conflict = table.registerAccumulator<&Vitals::incomingHeal, Max>();
		ASSERT_FALSE(conflict.has_value());
		EXPECT_EQ(conflict.error(), MessageError::eOperationConflict);
		const auto again = table.registerAccumulator<&Vitals::incomingHeal, Sum>();
		ASSERT_FALSE(again.has_value());
		EXPECT_EQ(again.error(), MessageError::eDuplicate);
		EXPECT_TRUE(table.find(&Vitals::incomingHeal).has_value());
		EXPECT_FALSE(table.find(&Vitals::lowest).has_value());
	}

	TEST(Accumulator, CombinesPerShard) {
		const auto fx = Fixture {};
		auto w = AccumulatorWriter { fx.table };
		auto s = Sender { Uid { 1uLL } };
		for (auto i = 0; i < 500; ++i) {
			add(w, s, target(1uLL, 3u), fx.heal, 1);
		}
		EXPECT_EQ(w.size(), 1u);
	}

	TEST(Accumulator, SumAcrossShards) {
		const auto fx = Fixture {};
		auto world = World { 8u };
		auto shards = Vector<AccumulatorWriter> {};
		for (auto i = 0; i < 4; ++i) {
			shards.emplace_back(fx.table);
		}
		for (auto i = 0u; i < 4u; ++i) {
			auto s = Sender { Uid { 1uLL + i } };
			for (auto n = 0; n < 250; ++n) {
				add(shards[i], s, target(1uLL, 3u), fx.heal, 2);
			}
		}
		const auto set = combineShards(fx.table, shards);
		EXPECT_EQ(shards[0].size(), 0u);
		auto counters = ApplyCounters {};
		auto touched = 0u;
		fold(fx, world, set, counters, touched);
		EXPECT_EQ(world.components[3].incomingHeal, 100 + 2'000);
		EXPECT_EQ(counters.folded, 1uLL);
		EXPECT_EQ(touched, 1u);
	}

	TEST(Accumulator, MinMaxIncludeField) {
		const auto fx = Fixture {};
		auto world = World { 8u };
		auto w = Vector<AccumulatorWriter> {};
		w.emplace_back(fx.table);
		auto s = Sender { Uid { 1uLL } };
		for (const auto v : { 9, 4, 11 }) {
			add(w[0], s, target(1uLL, 1u), fx.lowest, v);
			add(w[0], s, target(1uLL, 1u), fx.health, v);
		}
		for (const auto v : { 9, 11 }) {
			add(w[0], s, target(1uLL, 2u), fx.lowest, v);
		}
		const auto set = combineShards(fx.table, w);
		auto counters = ApplyCounters {};
		auto touched = 0u;
		fold(fx, world, set, counters, touched);
		EXPECT_EQ(world.components[1].lowest, 4);
		EXPECT_EQ(world.components[1].health, 11);
		EXPECT_EQ(world.components[2].lowest, 7);
	}

	TEST(Accumulator, EntriesInSubjectOrder) {
		const auto fx = Fixture {};
		auto shards = Vector<AccumulatorWriter> {};
		shards.emplace_back(fx.table);
		shards.emplace_back(fx.table);
		auto s = Sender { Uid { 1uLL } };
		add(shards[0], s, target(1uLL, 9u), fx.heal, 1);
		add(shards[1], s, target(1uLL, 3u), fx.heal, 1);
		add(shards[0], s, target(1uLL, 5u), fx.heal, 1);
		const auto set = combineShards(fx.table, shards);
		ASSERT_EQ(set.entries.size(), 3uz);
		EXPECT_EQ(set.entries[0].key.subject, target(1uLL, 3u));
		EXPECT_EQ(set.entries[1].key.subject, target(1uLL, 5u));
		EXPECT_EQ(set.entries[2].key.subject, target(1uLL, 9u));
	}

	TEST(Accumulator, StaleSubjectDropped) {
		const auto fx = Fixture {};
		auto world = World { 8u };
		world.live[7] = Uid { 9uLL };
		auto shards = Vector<AccumulatorWriter> {};
		shards.emplace_back(fx.table);
		auto s = Sender { Uid { 1uLL } };
		add(shards[0], s, target(4uLL, 7u), fx.heal, 5);
		const auto set = combineShards(fx.table, shards);
		auto counters = ApplyCounters {};
		auto touched = 0u;
		fold(fx, world, set, counters, touched);
		EXPECT_EQ(counters.staleSubject, 1uLL);
		EXPECT_EQ(counters.folded, 0uLL);
		EXPECT_EQ(world.components[7].incomingHeal, 100);
		EXPECT_EQ(touched, 0u);
	}

	TEST(Accumulator, SumOnVector) {
		auto table = MessageTable {};
		const auto id = *table.registerAccumulator<&Wind::drift, Sum>();
		auto shards = Vector<AccumulatorWriter> {};
		shards.emplace_back(table);
		shards.emplace_back(table);
		auto s = Sender { Uid { 1uLL } };
		const auto a = math::vec3 { 1.f, 2.f, 3.f };
		const auto b = math::vec3 { 10.f, 20.f, 30.f };
		shards[0].add(s, target(1uLL, 0u), id, std::as_bytes(std::span { &a, 1uz }));
		shards[1].add(s, target(1uLL, 0u), id, std::as_bytes(std::span { &b, 1uz }));
		const auto set = combineShards(table, shards);
		auto winds = Vector<Wind> { Wind { math::vec3 { 100.f, 0.f, 0.f } } };
		auto counters = ApplyCounters {};
		foldCombined(
			table,
			set,
			[&](Target, ref<const MessageInfo>, u16) { return ResolvedComponent { std::addressof(winds[0]), true }; },
			[](Target, ptr<const void>) {},
			counters
		);
		EXPECT_EQ(winds[0].drift, (math::vec3 { 111.f, 22.f, 33.f }));
	}
}
