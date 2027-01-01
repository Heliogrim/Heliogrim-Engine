#include "pch.h"

/**/

import Engine.ACS;
import Engine.ACS.Reactor;
import Engine.Common;

using namespace hg::engine::acs;
using namespace hg;

namespace {
	[[nodiscard]] Target senderKey(const u64 uid_) noexcept;
}

namespace Acs {
	namespace {
		struct Plain {
			u64 time;
			u64 tag;
		};

		struct Unit {
		public:
			struct Damage {
				using component_type = Unit;
				s32 amount;
			};

		public:
			s32 health;
			s32 incomingHeal;
			s32 lowest;
			s32 highest;
			Plain last;
			f32 warmth;

		public:
			void addHealth(const s32 a_) {
				health += a_;
			}

			void scale(const s32 mul_, const s32 div_) {
				health = health * mul_ / div_;
			}
		};

		constexpr auto subjects = 2'000u;
		constexpr auto domains = 3u;
		constexpr auto sources = 400u;
		constexpr auto sends = 200'000u;

		struct Fixture {
		public:
			Fixture() {
				addHealth = *table.registerApplied<&Unit::addHealth>();
				scale = *table.registerApplied<&Unit::scale>();
				damage = *table.registerConsumed<Unit::Damage>();
				heal = *table.registerAccumulator<&Unit::incomingHeal, Sum>();
				lowest = *table.registerAccumulator<&Unit::lowest, Min>();
				highest = *table.registerAccumulator<&Unit::highest, Max>();
				last = *table.registerAccumulator<&Unit::last, MaxBy<&Plain::time>>();
				warmth = *table.registerAccumulator<&Unit::warmth, Sum>();
			}

		public:
			MessageTable table;
			MessageId addHealth, scale, damage, heal, lowest, highest, last, warmth;
		};

		struct World {
		public:
			World() {
				for (auto& d : units) {
					d.assign(subjects / domains + 1u, Unit { 0, 0, 1'000'000, -1'000'000, Plain { 0uLL, 0uLL }, 0.f });
				}
			}

		public:
			Array<Vector<Unit>, domains> units;

		public:
			/** Uid of subject i is i + 1; every 97th send aims at a wrong uid (stale). */
			[[nodiscard]] ResolvedComponent resolve(const Target subject_) {
				const auto i = static_cast<u32>(subject_.handle.slot()) * domains + (static_cast<u32>(subject_.handle.domain()) - 1u);
				if (i >= subjects || subject_.handle.uid() != Uid { i + 1uLL }) {
					return { nullptr, false };
				}

				return { std::addressof(units[static_cast<u32>(subject_.handle.domain()) - 1u][static_cast<u32>(subject_.handle.slot())]), true };
			}
		};

		struct Send {
			u32 source;
			u32 kind;
			u32 subject;
			s32 a;
			s32 b;
			u64 key;
			bool stale;
		};

		/** Fixed seed; per source the sends stay in generation order. */
		[[nodiscard]] Vector<Send> generate() {
			auto rng = std::mt19937_64 { 20'261'130uLL };
			auto result = Vector<Send> {};
			result.reserve(sends);
			for (auto i = 0u; i < sends; ++i) {
				auto s = Send {};
				s.source = static_cast<u32>(rng() % sources);
				s.kind = static_cast<u32>(rng() % 8u);
				s.subject = static_cast<u32>(rng() % subjects);
				s.a = static_cast<s32>(rng() % 2'001u) - 1'000;
				const auto mul = static_cast<s32>(rng() % 4u) + 1;
				s.b = mul + static_cast<s32>(rng() % 4u);
				if (s.kind == 1u) {
					s.a = mul;
				}
				s.key = (rng() % 3u == 0u) ? 1uLL + rng() % 4u : 0uLL;
				s.stale = rng() % 97u == 0u;
				result.push_back(s);
			}
			return result;
		}

		struct Outcome {
			World world;
			ApplyCounters counters;
			Vector<ConsumedRuns> consumed;
		};

		[[nodiscard]] Target subjectOf(u32 i_, bool stale_);

		[[nodiscard]] Outcome run(ref<const Fixture> fx_, std::span<const Send> all_, std::span<const u16> shardOf_, u16 shards_);

		[[nodiscard]] Vector<u16> dealt(u16 shards_, u64 seed_ = 0uLL);

		void expectNonTrivial(ref<const Outcome> o_);

		void expectSame(ref<const Outcome> a_, ref<const Outcome> b_);
	}

	TEST(ReactorDeterminism, SameEndStateForOneAndManyShards) {
		const auto fx = Fixture {};
		const auto all = generate();
		const auto reference = run(fx, all, dealt(1u), 1u);
		expectNonTrivial(reference);
		for (const auto n : { 2u, 3u, 8u }) {
			expectSame(reference, run(fx, all, dealt(static_cast<u16>(n)), static_cast<u16>(n)));
		}
	}

	TEST(ReactorDeterminism, ShuffledSourceAssignment) {
		const auto fx = Fixture {};
		const auto all = generate();
		const auto reference = run(fx, all, dealt(1u), 1u);
		expectNonTrivial(reference);
		for (const auto seed : { 1uLL, 2uLL, 3uLL, 4uLL, 5uLL }) {
			expectSame(reference, run(fx, all, dealt(8u, seed), 8u));
		}
	}

	TEST(ReactorDeterminism, FloatSumIsNotCompared) {
		const auto fx = Fixture {};
		const auto all = generate();
		const auto one = run(fx, all, dealt(1u), 1u);
		const auto many = run(fx, all, dealt(8u, 9uLL), 8u);
		expectNonTrivial(one);
		expectNonTrivial(many);
		// pitfall [32]: float addition is not associative, so no equality is asserted, only closeness
		for (auto d = 0uz; d < domains; ++d) {
			for (auto i = 0uz; i < one.world.units[d].size(); ++i) {
				const auto a = one.world.units[d][i].warmth;
				const auto b = many.world.units[d][i].warmth;
				ASSERT_TRUE(std::isfinite(a) && std::isfinite(b));
				EXPECT_NEAR(a, b, 1e-3f * std::max(1.f, std::abs(a)));
			}
		}
	}

	/**/

	namespace {
		[[nodiscard]] Target subjectOf(const u32 i_, const bool stale_) {
			return Target {
				Handle::make(
					Uid { i_ + 1uLL + (stale_ ? 1uLL : 0uLL) },
					Location::make(DomainId { 1u + i_ % domains }, SlotIndex { i_ / domains })
				)
			};
		}

		[[nodiscard]] Outcome run(ref<const Fixture> fx_, const std::span<const Send> all_, const std::span<const u16> shardOf_, const u16 shards_) {
			auto buffers = ShardBuffers<std::byte> { shards_ };
			auto accs = Vector<AccumulatorWriter> {};
			for (u16 i = 0u; i < shards_; ++i) {
				accs.emplace_back(fx_.table);
			}
			{
				auto threads = Vector<std::jthread> {};
				for (u16 shardIndex = 0u; shardIndex < shards_; ++shardIndex) {
					threads.emplace_back(
						[&, shardIndex] {
							auto shard = SendShard { RecordWriter { buffers.claim(shardIndex) }, accs[shardIndex] };
							auto senders = Vector<Sender> {};
							for (auto s = 0u; s < sources; ++s) {
								senders.push_back(Sender { senderKey(1uLL + s) });
							}
							for (const auto& send : all_) {
								if (shardOf_[send.source] != shardIndex) {
									continue;
								}

								auto& sender = senders[send.source];
								sender.key = send.key;
								const auto to = subjectOf(send.subject, send.stale);
								std::byte slot[8];
								switch (send.kind) {
									case 0u:
										packPayload(std::span<std::byte> { slot }, send.a);
										shard.records.write(sender, to, fx_.addHealth, std::span<const std::byte> { slot, 4uz });
										break;
									case 1u:
										packPayload(std::span<std::byte> { slot }, send.a, send.b);
										shard.records.write(sender, to, fx_.scale, slot);
										break;
									case 2u:
										packPayload(std::span<std::byte> { slot }, send.a);
										shard.records.write(sender, to, fx_.damage, std::span<const std::byte> { slot, 4uz });
										break;
									case 3u:
										packPayload(std::span<std::byte> { slot }, send.a);
										shard.accumulators.add(sender, to, fx_.heal, std::span<const std::byte> { slot, 4uz });
										break;
									case 4u:
										packPayload(std::span<std::byte> { slot }, send.a);
										shard.accumulators.add(sender, to, fx_.lowest, std::span<const std::byte> { slot, 4uz });
										break;
									case 5u:
										packPayload(std::span<std::byte> { slot }, send.a);
										shard.accumulators.add(sender, to, fx_.highest, std::span<const std::byte> { slot, 4uz });
										break;
									case 6u: {
										const auto rec = Plain { static_cast<u64>(send.a + 1'000) / 7uLL, static_cast<u64>(send.b) };
										shard.accumulators.add(sender, to, fx_.last, std::as_bytes(std::span { &rec, 1uz }));
										break;
									}
									default: {
										const auto v = static_cast<f32>(send.a) * 0.001f + 0.1f;
										shard.accumulators.add(sender, to, fx_.warmth, std::as_bytes(std::span { &v, 1uz }));
										break;
									}
								}
							}
						}
					);
				}
			}

			auto outcome = Outcome {};
			auto result = runApplyBarrier(
				fx_.table,
				buffers,
				accs,
				MoveMap {},
				[&](const Target subject_, ref<const MessageInfo>, u16) { return outcome.world.resolve(subject_); },
				[](Target, ComponentTag) {}
			);
			outcome.counters = result.counters;
			outcome.consumed = std::move(result.bucketed.consumed);
			return outcome;
		}

		[[nodiscard]] Vector<u16> dealt(const u16 shards_, const u64 seed_) {
			auto result = Vector<u16> {};
			for (auto s = 0u; s < sources; ++s) {
				result.push_back(static_cast<u16>(s % shards_));
			}
			if (seed_ != 0uLL) {
				std::ranges::shuffle(result, std::mt19937_64 { seed_ });
			}
			return result;
		}

		void expectNonTrivial(ref<const Outcome> o_) {
			EXPECT_GT(o_.counters.applied, 10'000uLL);
			EXPECT_GT(o_.counters.staleSubject, 0uLL);
			EXPECT_GT(o_.counters.folded, 1'000uLL);
			ASSERT_EQ(o_.consumed.size(), 1uz);
			EXPECT_NE(o_.world.units[0][0].health, 0);
			EXPECT_NE(o_.world.units[0][0].warmth, 0.f);
		}

		void expectSame(ref<const Outcome> a_, ref<const Outcome> b_) {
			EXPECT_EQ(a_.counters.applied, b_.counters.applied);
			EXPECT_EQ(a_.counters.staleSubject, b_.counters.staleSubject);
			EXPECT_EQ(a_.counters.unanswered, b_.counters.unanswered);
			EXPECT_EQ(a_.counters.folded, b_.counters.folded);
			for (auto d = 0uz; d < domains; ++d) {
				ASSERT_EQ(a_.world.units[d].size(), b_.world.units[d].size());
				for (auto i = 0uz; i < a_.world.units[d].size(); ++i) {
					const auto& x = a_.world.units[d][i];
					const auto& y = b_.world.units[d][i];
					EXPECT_EQ(x.health, y.health);
					EXPECT_EQ(x.incomingHeal, y.incomingHeal);
					EXPECT_EQ(x.lowest, y.lowest);
					EXPECT_EQ(x.highest, y.highest);
					EXPECT_EQ(x.last.time, y.last.time);
					EXPECT_EQ(x.last.tag, y.last.tag);
				}
			}
			ASSERT_EQ(a_.consumed.size(), b_.consumed.size());
			for (auto i = 0uz; i < a_.consumed.size(); ++i) {
				EXPECT_EQ(a_.consumed[i].message, b_.consumed[i].message);
				EXPECT_EQ(a_.consumed[i].payloads, b_.consumed[i].payloads);
				EXPECT_EQ(a_.consumed[i].components, b_.consumed[i].components);
				ASSERT_EQ(a_.consumed[i].runs.size(), b_.consumed[i].runs.size());
				for (auto r = 0uz; r < a_.consumed[i].runs.size(); ++r) {
					const auto& p = a_.consumed[i].runs[r];
					const auto& q = b_.consumed[i].runs[r];
					EXPECT_EQ(p.subject, q.subject);
					EXPECT_EQ(p.first, q.first);
					EXPECT_EQ(p.count, q.count);
				}
			}
		}
	}
}

/**/

namespace {
	/** Sender key from a numeric uid; any fixed location. */
	[[nodiscard]] Target senderKey(const u64 uid_) noexcept {
		return Target { Handle::make(Uid { uid_ }, Location::make(DomainId { 1u }, SlotIndex { 1u })) };
	}
}
