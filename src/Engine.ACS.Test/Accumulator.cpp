#include "pch.h"

/**/

import Engine.ACS;
import Engine.Common;
import Engine.Common.Math;

using namespace hg::engine::acs;
using namespace hg;

namespace {
	[[nodiscard]] Target senderKey(const u64 uid_) noexcept;
}

namespace Acs {
	namespace {
		struct LastHit {
			u64 time;
			Target source;
			s32 amount;
		};

		/** No padding: record bytes take part in the tie-break. */
		struct Plain {
			u64 time;
			u64 tag;
		};

		struct PlainHolder {
			Plain rec;
		};

		struct Vitals {
			s32 health;
			s32 incomingHeal;
			s32 lowest;
			f32 warmth;
			LastHit lastHit;
		};

		struct Wind {
			math::vec3 drift;
		};

		struct World {
		public:
			explicit World(const u32 slots_) :
				components(slots_, Vitals { 0, 100, 7, 0.f }),
				live(slots_, Uid { 1uLL }) {}

		public:
			Vector<Vitals> components;
			Vector<Uid> live;

		public:
			[[nodiscard]] ResolvedComponent resolve(const Target subject_) {
				const auto slot = static_cast<u32>(subject_.handle.slot());
				if (slot >= live.size() || live[slot] != subject_.handle.uid()) {
					return { nullptr, false };
				}

				return { std::addressof(components[slot]), true };
			}
		};

		struct Fixture {
		public:
			Fixture() {
				heal = *table.registerAccumulator<&Vitals::incomingHeal, Sum>();
				lowest = *table.registerAccumulator<&Vitals::lowest, Min>();
				health = *table.registerAccumulator<&Vitals::health, Max>();
			}

		public:
			MessageTable table;
			MessageId heal;
			MessageId lowest;
			MessageId health;
		};

		[[nodiscard]] Target target(const u64 uid_, const u32 slot_);

		void add(ref<AccumulatorWriter> w_, ref<Sender> s_, const Target to_, const MessageId id_, const s32 v_);

		template <typename R_>
		void addRec(ref<AccumulatorWriter> w_, ref<Sender> s_, const Target to_, const MessageId id_, ref<const R_> v_);

		[[nodiscard]] LastHit hit(const u64 time_, const s32 amount_);

		void foldTable(
			ref<const MessageTable> table_,
			ref<World> world_,
			ref<const CombinedSet> set_,
			ref<ApplyCounters> c_,
			ref<u32> touched_
		);

		void fold(
			ref<const Fixture> fx_,
			ref<World> world_,
			ref<const CombinedSet> set_,
			ref<ApplyCounters> c_,
			ref<u32> touched_
		);

		/** Runs the hits through `shards_` writers (assignment[i] = shard of hit i) and folds into slot 1. */
		template <typename Op_>
		[[nodiscard]] LastHit runBy(const std::initializer_list<std::tuple<u32, u64, u64, s32>> hits_, ref<const LastHit> initial_);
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

		EXPECT_TRUE((table.registerAccumulator<&Vitals::lastHit, MaxBy<&LastHit::time>>().has_value()));
		const auto byConflict = table.registerAccumulator<&Vitals::lastHit, MaxBy<&LastHit::amount>>();
		ASSERT_FALSE(byConflict.has_value());
		EXPECT_EQ(byConflict.error(), MessageError::eOperationConflict);
		const auto minConflict = table.registerAccumulator<&Vitals::lastHit, MinBy<&LastHit::time>>();
		ASSERT_FALSE(minConflict.has_value());
		EXPECT_EQ(minConflict.error(), MessageError::eOperationConflict);
		const auto byAgain = table.registerAccumulator<&Vitals::lastHit, MaxBy<&LastHit::time>>();
		ASSERT_FALSE(byAgain.has_value());
		EXPECT_EQ(byAgain.error(), MessageError::eDuplicate);
	}

	TEST(Accumulator, CombinesPerShard) {
		const auto fx = Fixture {};
		auto w = AccumulatorWriter { fx.table };
		auto s = Sender { senderKey(1uLL) };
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
			auto s = Sender { senderKey(1uLL + i) };
			for (auto n = 0; n < 250; ++n) {
				add(shards[i], s, target(1uLL, 3u), fx.heal, 2);
			}
		}
		const auto set = combineShards(fx.table, shards, MoveMap {});
		EXPECT_EQ(shards[0].size(), 0u);
		auto counters = ApplyCounters {};
		auto touched = 0u;
		fold(fx, world, set, counters, touched);
		EXPECT_EQ(world.components[3].incomingHeal, 100 + 2'000);
		EXPECT_EQ(counters.folded, 1uLL);
		EXPECT_EQ(touched, 1u);
	}

	TEST(Accumulator, MovedSubjectCombinesOnce) {
		const auto fx = Fixture {};
		auto w = Vector<AccumulatorWriter> {};
		w.emplace_back(fx.table);
		w.emplace_back(fx.table);
		auto s = Sender { senderKey(1uLL) };
		const auto after = Target { Handle::make(Uid { 7uLL }, Location::make(DomainId { 2u }, SlotIndex { 5u })) };
		add(w[0], s, target(7uLL, 3u), fx.heal, 3);
		add(w[1], s, after, fx.heal, 4);
		const auto moved = MoveMap { { Uid { 7uLL }, after.handle.location() } };
		const auto set = combineShards(fx.table, w, moved);
		ASSERT_EQ(set.entries.size(), 1uz);
		EXPECT_EQ(set.entries[0].key.subject.handle, after.handle);
		auto value = 0;
		std::memcpy(&value, set.values.data() + set.entries[0].valueOffset, sizeof(value));
		EXPECT_EQ(value, 7);
	}

	TEST(Accumulator, MinMaxIncludeField) {
		const auto fx = Fixture {};
		auto world = World { 8u };
		auto w = Vector<AccumulatorWriter> {};
		w.emplace_back(fx.table);
		auto s = Sender { senderKey(1uLL) };
		for (const auto v : { 9, 4, 11 }) {
			add(w[0], s, target(1uLL, 1u), fx.lowest, v);
			add(w[0], s, target(1uLL, 1u), fx.health, v);
		}
		for (const auto v : { 9, 11 }) {
			add(w[0], s, target(1uLL, 2u), fx.lowest, v);
		}
		const auto set = combineShards(fx.table, w, MoveMap {});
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
		auto s = Sender { senderKey(1uLL) };
		add(shards[0], s, target(1uLL, 9u), fx.heal, 1);
		add(shards[1], s, target(1uLL, 3u), fx.heal, 1);
		add(shards[0], s, target(1uLL, 5u), fx.heal, 1);
		const auto set = combineShards(fx.table, shards, MoveMap {});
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
		auto s = Sender { senderKey(1uLL) };
		add(shards[0], s, target(4uLL, 7u), fx.heal, 5);
		const auto set = combineShards(fx.table, shards, MoveMap {});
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
		auto s = Sender { senderKey(1uLL) };
		const auto a = math::vec3 { 1.f, 2.f, 3.f };
		const auto b = math::vec3 { 10.f, 20.f, 30.f };
		shards[0].add(s, target(1uLL, 0u), id, std::as_bytes(std::span { &a, 1uz }));
		shards[1].add(s, target(1uLL, 0u), id, std::as_bytes(std::span { &b, 1uz }));
		const auto set = combineShards(table, shards, MoveMap {});
		auto winds = Vector<Wind> { Wind { math::vec3 { 100.f, 0.f, 0.f } } };
		auto counters = ApplyCounters {};
		foldCombined(
			table,
			set,
			[&](Target, ref<const MessageInfo>, u16) { return ResolvedComponent { std::addressof(winds[0]), true }; },
			[](Target, ComponentTag) {},
			counters
		);
		EXPECT_EQ(winds[0].drift, (math::vec3 { 111.f, 22.f, 33.f }));
	}

	TEST(Accumulator, MaxByKeepsLargestKey) {
		const auto r = runBy<MaxBy<&LastHit::time>>({ { 0u, 1uLL, 5uLL, 50 }, { 1u, 2uLL, 9uLL, 90 }, { 2u, 3uLL, 7uLL, 70 } }, hit(0uLL, 0));
		EXPECT_EQ(r.time, 9uLL);
		EXPECT_EQ(r.amount, 90);
	}

	TEST(Accumulator, MaxByTieBySourceCounter) {
		// Source B (2) wins over A (1), for both shard assignments.
		const auto ab = runBy<MaxBy<&LastHit::time>>({ { 0u, 1uLL, 9uLL, 10 }, { 1u, 2uLL, 9uLL, 20 } }, hit(0uLL, 0));
		const auto ba = runBy<MaxBy<&LastHit::time>>({ { 1u, 1uLL, 9uLL, 10 }, { 0u, 2uLL, 9uLL, 20 } }, hit(0uLL, 0));
		EXPECT_EQ(ab.amount, 20);
		EXPECT_EQ(ba.amount, 20);
		// Same source, counters 0 (shard 0) and 1 (same shard, second add): counter 1 wins.
		const auto sc = runBy<MaxBy<&LastHit::time>>({ { 0u, 1uLL, 9uLL, 10 }, { 0u, 1uLL, 9uLL, 30 } }, hit(0uLL, 0));
		EXPECT_EQ(sc.amount, 30);
	}

	TEST(Accumulator, MaxByTieByRecordBytes) {
		auto table = MessageTable {};
		const auto id = *table.registerAccumulator<&PlainHolder::rec, MaxBy<&Plain::time>>();
		for (const auto order : { 0u, 1u }) {
			auto shards = Vector<AccumulatorWriter> {};
			shards.emplace_back(table);
			shards.emplace_back(table);
			// Equal key, source and counter 0 in both shards: the larger record bytes win.
			auto a = Sender { senderKey(1uLL) };
			auto b = Sender { senderKey(1uLL) };
			addRec(shards[order], a, target(1uLL, 0u), id, Plain { 9uLL, 3uLL });
			addRec(shards[1u - order], b, target(1uLL, 0u), id, Plain { 9uLL, 8uLL });
			const auto set = combineShards(table, shards, MoveMap {});
			auto holders = Vector<PlainHolder> { PlainHolder { Plain { 0uLL, 0uLL } } };
			auto counters = ApplyCounters {};
			foldCombined(
				table,
				set,
				[&](Target, ref<const MessageInfo>, u16) { return ResolvedComponent { std::addressof(holders[0]), true }; },
				[](Target, ComponentTag) {},
				counters
			);
			EXPECT_EQ(holders[0].rec.tag, 8uLL);
		}
	}

	TEST(Accumulator, MinByMirror) {
		const auto r = runBy<MinBy<&LastHit::time>>(
			{ { 0u, 1uLL, 5uLL, 50 }, { 1u, 2uLL, 3uLL, 30 }, { 2u, 3uLL, 3uLL, 31 }, { 0u, 4uLL, 7uLL, 70 } },
			hit(100uLL, 0)
		);
		EXPECT_EQ(r.time, 3uLL);
		EXPECT_EQ(r.amount, 30);
		const auto sc = runBy<MinBy<&LastHit::time>>({ { 0u, 1uLL, 4uLL, 10 }, { 0u, 1uLL, 4uLL, 30 } }, hit(100uLL, 0));
		EXPECT_EQ(sc.amount, 10);
	}

	TEST(Accumulator, FieldWinsTie) {
		const auto tie = runBy<MaxBy<&LastHit::time>>({ { 0u, 1uLL, 9uLL, 11 } }, hit(9uLL, 5));
		EXPECT_EQ(tie.amount, 5);
		const auto won = runBy<MaxBy<&LastHit::time>>({ { 0u, 1uLL, 10uLL, 11 } }, hit(9uLL, 5));
		EXPECT_EQ(won.amount, 11);
	}

	TEST(Accumulator, ByAndSumOnOneSubject) {
		auto table = MessageTable {};
		const auto heal = *table.registerAccumulator<&Vitals::incomingHeal, Sum>();
		const auto last = *table.registerAccumulator<&Vitals::lastHit, MaxBy<&LastHit::time>>();
		auto shards = Vector<AccumulatorWriter> {};
		shards.emplace_back(table);
		shards.emplace_back(table);
		auto s = Sender { senderKey(1uLL) };
		add(shards[0], s, target(1uLL, 1u), heal, 4);
		addRec(shards[0], s, target(1uLL, 1u), last, hit(5uLL, 1));
		EXPECT_EQ(shards[0].size(), 2u);
		auto t = Sender { senderKey(2uLL) };
		add(shards[1], t, target(1uLL, 1u), heal, 6);
		addRec(shards[1], t, target(1uLL, 1u), last, hit(8uLL, 2));
		const auto set = combineShards(table, shards, MoveMap {});
		auto world = World { 4u };
		auto counters = ApplyCounters {};
		auto touched = 0u;
		foldTable(table, world, set, counters, touched);
		EXPECT_EQ(world.components[1].incomingHeal, 110);
		EXPECT_EQ(world.components[1].lastHit.time, 8uLL);
		EXPECT_EQ(world.components[1].lastHit.amount, 2);
	}

	/**/

	namespace {
		Target target(const u64 uid_, const u32 slot_) {
			return Target { Handle::make(Uid { uid_ }, Location::make(DomainId { 1u }, SlotIndex { slot_ })) };
		}

		void add(ref<AccumulatorWriter> w_, ref<Sender> s_, const Target to_, const MessageId id_, const s32 v_) {
			std::byte bytes[4];
			std::memcpy(bytes, &v_, 4uz);
			w_.add(s_, to_, id_, bytes);
		}

		template <typename R_>
		void addRec(ref<AccumulatorWriter> w_, ref<Sender> s_, const Target to_, const MessageId id_, ref<const R_> v_) {
			w_.add(s_, to_, id_, std::as_bytes(std::span { &v_, 1uz }));
		}

		LastHit hit(const u64 time_, const s32 amount_) {
			return LastHit { time_, target(1uLL, 0u), amount_ };
		}

		void foldTable(
			ref<const MessageTable> table_,
			ref<World> world_,
			ref<const CombinedSet> set_,
			ref<ApplyCounters> c_,
			ref<u32> touched_
		) {
			foldCombined(
				table_,
				set_,
				[&](const Target subject_, ref<const MessageInfo>, u16) { return world_.resolve(subject_); },
				[&](Target, ComponentTag) { ++touched_; },
				c_
			);
		}

		void fold(
			ref<const Fixture> fx_,
			ref<World> world_,
			ref<const CombinedSet> set_,
			ref<ApplyCounters> c_,
			ref<u32> touched_
		) {
			foldTable(fx_.table, world_, set_, c_, touched_);
		}

		template <typename Op_>
		LastHit runBy(const std::initializer_list<std::tuple<u32, u64, u64, s32>> hits_, ref<const LastHit> initial_) {
			auto table = MessageTable {};
			const auto id = *table.registerAccumulator<&Vitals::lastHit, Op_>();
			auto shards = Vector<AccumulatorWriter> {};
			for (auto i = 0; i < 3; ++i) {
				shards.emplace_back(table);
			}
			// shortcut: key packs the shard into the low 2 bits (3 shards), sources stay below 2^62.
			auto counters = DenseMap<u64, u32> {};
			for (const auto& [shard, source, time, amount] : hits_) {
				auto s = Sender { senderKey(source) };
				s.counter = counters[(source << 2uLL) | shard]++;
				addRec(shards[shard], s, target(1uLL, 1u), id, hit(time, amount));
			}
			const auto set = combineShards(table, shards, MoveMap {});
			auto world = World { 4u };
			world.components[1].lastHit = initial_;
			auto c = ApplyCounters {};
			auto touched = 0u;
			foldTable(table, world, set, c, touched);
			return world.components[1].lastHit;
		}
	}
}

/**/

namespace {
	Target senderKey(const u64 uid_) noexcept {
		return Target { Handle::make(Uid { uid_ }, Location::make(DomainId { 1u }, SlotIndex { 1u })) };
	}
}