#include "pch.h"

import Engine.ACS;
import Engine.Common;

using namespace hg::engine::acs;
using namespace hg;

namespace {
	/** Sender key from a numeric uid; any fixed location. */
	[[nodiscard]] Target senderKey(const u64 uid_) noexcept {
		return Target { Handle::make(Uid { uid_ }, Location::make(DomainId { 1u }, SlotIndex { 1u })) };
	}
}

namespace Acs {
	namespace {
		struct Vitals {
			s32 health;
			s32 incomingHeal;
			u8 small;
			s64 wide;

			void addHealth(s32 a_) {
				health += a_;
			}

			void setHealth(s32 a_) {
				health = a_;
			}

			void unregistered(s32 a_) {
				health = a_;
			}

			void setSmall(u8 a_, s64 b_) {
				small = a_;
				wide = b_;
			}
		};

		struct Damage {
			using component_type = Vitals;

			s32 amount;
		};

		struct World {
			Vector<Vitals> components;

			explicit World(u32 slots_) :
				components(slots_, Vitals { 10, 0, 0, 0 }) {}

			[[nodiscard]] ResolvedComponent resolve(Target subject_) {
				const auto slot = static_cast<u32>(subject_.handle.slot());
				if (slot >= components.size()) {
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
			ShardBuffers<std::byte> buffers { 1u };
			AccumulatorWriter accumulator { table };
			SendCounters counters {};

			Fixture() {
				(void)table.registerApplied<&Vitals::addHealth>();
				(void)table.registerApplied<&Vitals::setHealth>();
				(void)table.registerApplied<&Vitals::setSmall>();
				(void)table.registerConsumed<Damage>();
				(void)table.registerAccumulator<&Vitals::incomingHeal, Sum>();
			}

			template <typename Fn_>
			void send(const Target source_, Fn_&& fn_) {
				auto shard = SendShard { RecordWriter { buffers.claim(0u) }, accumulator };
				auto scope = SendScope { table, shard, source_, counters };
				fn_(scope);
			}

			[[nodiscard]] BarrierResult barrier(ref<World> world_, ref<ApplyCounters> applied_) {
				auto result = runApplyBarrier(
					table,
					buffers,
					std::span<AccumulatorWriter> { &accumulator, 1uz },
					[&](Target subject_, ref<const MessageInfo>, u16) { return world_.resolve(subject_); },
					[](Target, ptr<const void>) {}
				);
				applied_ = result.counters;
				return result;
			}
		};

		constexpr bool assertsLive =
		#if defined(_DEBUG) && !defined(NDEBUG)
			true;
		#else
			false;
		#endif
	}

	TEST(TargetSend, SendAppliedReachesComponent) {
		auto fx = Fixture {};
		auto world = World { 4u };
		auto applied = ApplyCounters {};
		fx.send(senderKey(1uLL), [&](auto&) { target(1uLL, 2u).send(&Vitals::addHealth, 5); });
		(void)fx.barrier(world, applied);
		EXPECT_EQ(world.components[2].health, 15);
		EXPECT_EQ(applied.applied, 1uLL);
	}

	TEST(TargetSend, AccumulateReachesField) {
		auto fx = Fixture {};
		auto world = World { 4u };
		auto applied = ApplyCounters {};
		fx.send(
			senderKey(1uLL),
			[&](auto&) {
				target(1uLL, 1u).accumulate(&Vitals::incomingHeal, 3);
				target(1uLL, 1u).accumulate(&Vitals::incomingHeal, 3);
			}
		);
		(void)fx.barrier(world, applied);
		EXPECT_EQ(world.components[1].incomingHeal, 6);
	}

	TEST(TargetSend, SendConsumedStaysInBucket) {
		auto fx = Fixture {};
		auto world = World { 4u };
		auto applied = ApplyCounters {};
		fx.send(senderKey(1uLL), [&](auto&) { target(1uLL, 1u).send(Damage { 12 }); });
		const auto result = fx.barrier(world, applied);
		ASSERT_EQ(result.bucketed.consumed.size(), 1uz);
		EXPECT_EQ(result.bucketed.consumed[0].runs.size(), 1uz);
		EXPECT_EQ(result.bucketed.consumed[0].runs[0].subject, target(1uLL, 1u));
	}

	TEST(TargetSend, NestedScopeRestores) {
		auto fx = Fixture {};
		auto sources = Vector<u64> {};
		fx.send(
			senderKey(1uLL),
			[&](auto&) {
				target(1uLL, 1u).send(&Vitals::addHealth, 1);
				{
					auto inner = ShardBuffers<std::byte> { 1u };
					auto innerAcc = AccumulatorWriter { fx.table };
					auto innerCounters = SendCounters {};
					{
						auto shard = SendShard { RecordWriter { inner.claim(0u) }, innerAcc };
						auto scope = SendScope { fx.table, shard, senderKey(2uLL), innerCounters };
						target(1uLL, 1u).send(&Vitals::addHealth, 1);
					}
					inner.drain(
						[&](const std::span<const std::span<std::byte>> shards_) {
							forEachRecord(
								shards_[0],
								[&](ref<RecordHeader> header_, std::span<std::byte>) { sources.push_back(static_cast<u64>(header_.source.handle.uid())); }
							);
						}
					);
				}
				target(1uLL, 1u).send(&Vitals::addHealth, 1);
			}
		);
		fx.buffers.drain(
			[&](const std::span<const std::span<std::byte>> shards_) {
				forEachRecord(
					shards_[0],
					[&](ref<RecordHeader> header_, std::span<std::byte>) { sources.push_back(static_cast<u64>(header_.source.handle.uid())); }
				);
			}
		);
		// inner first (drained first), then the outer's two sends
		ASSERT_EQ(sources.size(), 3uz);
		EXPECT_EQ(sources[0], 2uLL);
		EXPECT_EQ(sources[1], 1uLL);
		EXPECT_EQ(sources[2], 1uLL);
		EXPECT_EQ(SendScope::current(), nullptr);
	}

	TEST(TargetSend, KeyOrdersSends) {
		auto fx = Fixture {};
		auto world = World { 4u };
		auto applied = ApplyCounters {};
		fx.send(
			senderKey(1uLL),
			[&](ref<SendScope> scope_) {
				scope_.setKey(20uLL);
				target(1uLL, 1u).send(&Vitals::setHealth, 1);
				scope_.setKey(10uLL);
				target(1uLL, 1u).send(&Vitals::setHealth, 2);
			}
		);
		(void)fx.barrier(world, applied);
		// key 10 applies first, key 20 last
		EXPECT_EQ(world.components[1].health, 1);
	}

	TEST(TargetSend, PackUsesMethodParameterTypes) {
		auto fx = Fixture {};
		auto world = World { 4u };
		auto applied = ApplyCounters {};
		fx.send(senderKey(1uLL), [&](auto&) { target(1uLL, 1u).send(&Vitals::setSmall, 200, 7); });
		(void)fx.barrier(world, applied);
		EXPECT_EQ(world.components[1].small, 200u);
		EXPECT_EQ(world.components[1].wide, 7);
	}

	TEST(TargetSend, NoScopeCounts) {
		if constexpr (assertsLive) {
			GTEST_SKIP() << "asserts are live";
		}
		const auto before = SendScope::noScopeSends();
		target(1uLL, 1u).send(&Vitals::addHealth, 1);
		EXPECT_EQ(SendScope::noScopeSends(), before + 1uLL);
	}

	TEST(TargetSend, AccumulateWithWrongOperationDrops) {
		if constexpr (assertsLive) {
			GTEST_SKIP() << "asserts are live";
		}
		auto fx = Fixture {};
		auto world = World { 4u };
		auto applied = ApplyCounters {};
		fx.send(senderKey(1uLL), [&](auto&) { target(1uLL, 1u).accumulate<Max>(&Vitals::incomingHeal, 3); });
		(void)fx.barrier(world, applied);
		EXPECT_EQ(fx.counters.unregistered, 1uLL);
		EXPECT_EQ(world.components[1].incomingHeal, 0);
	}

	TEST(TargetSend, UnregisteredMethodCounts) {
		if constexpr (assertsLive) {
			GTEST_SKIP() << "asserts are live";
		}
		auto fx = Fixture {};
		auto world = World { 4u };
		auto applied = ApplyCounters {};
		fx.send(senderKey(1uLL), [&](auto&) { target(1uLL, 1u).send(&Vitals::unregistered, 1); });
		(void)fx.barrier(world, applied);
		EXPECT_EQ(fx.counters.unregistered, 1uLL);
		EXPECT_EQ(applied.applied, 0uLL);
	}
}
