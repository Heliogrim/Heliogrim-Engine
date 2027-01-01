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
		struct Vitals {
		public:
			s32 health;

		public:
			void addHealth(const s32 a_) {
				health += a_;
			}

			void scale(const s32 mul_, const s32 div_) {
				health = health * mul_ / div_;
			}
		};

		struct World {
		public:
			explicit World(const u32 slots_, const s32 health_ = 0) :
				components(slots_, Vitals { health_ }),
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
				addHealth = *table.registerApplied<&Vitals::addHealth>();
				scale = *table.registerApplied<&Vitals::scale>();
			}

		public:
			MessageTable table;
			MessageId addHealth;
			MessageId scale;
		};

		struct Touch {
			Vector<std::pair<Target, ComponentTag>> calls;
		};

		[[nodiscard]] Target target(const u64 uid_, const u32 slot_);

		void send(ref<RecordWriter> writer_, ref<Sender> sender_, const Target to_, const MessageId id_, const s32 a_);

		void send(ref<RecordWriter> writer_, ref<Sender> sender_, const Target to_, const MessageId id_, const s32 a_, const s32 b_);

		void run(
			ref<const Fixture> fx_,
			ref<World> world_,
			ref<ApplyCounters> counters_,
			ref<Touch> touch_,
			std::span<const ptr<RecordHeader>> records_
		);

		template <typename Fn_>
		void barrier(ref<ShardBuffers<std::byte>> buffers_, ref<const Fixture> fx_, Fn_&& fn_);
	}

	TEST(ReactorApply, AppliesInSortedOrder) {
		const auto fx = Fixture {};
		auto world = World { 8u, 10 };
		auto buffers = ShardBuffers<std::byte> { 1u };
		{
			auto w = RecordWriter { buffers.claim(0u) };
			auto s2 = Sender { senderKey(2uLL) };
			auto s1 = Sender { senderKey(1uLL) };
			send(w, s2, target(1uLL, 3u), fx.addHealth, 5);
			send(w, s1, target(1uLL, 3u), fx.scale, 2, 1);
		}
		auto counters = ApplyCounters {};
		auto touch = Touch {};
		barrier(
			buffers,
			fx,
			[&](const Bucketed& result_) { run(fx, world, counters, touch, result_.applied); }
		);
		EXPECT_EQ(world.components[3].health, 25);
		EXPECT_EQ(counters.applied, 2uLL);
	}

	TEST(ReactorApply, StaleSubjectDropped) {
		const auto fx = Fixture {};
		auto world = World { 8u, 10 };
		world.live[7] = Uid { 9uLL };
		auto buffers = ShardBuffers<std::byte> { 1u };
		{
			auto w = RecordWriter { buffers.claim(0u) };
			auto s = Sender { senderKey(1uLL) };
			send(w, s, target(4uLL, 7u), fx.addHealth, 5);
		}
		auto counters = ApplyCounters {};
		auto touch = Touch {};
		barrier(
			buffers,
			fx,
			[&](const Bucketed& result_) { run(fx, world, counters, touch, result_.applied); }
		);
		EXPECT_EQ(counters.staleSubject, 1uLL);
		EXPECT_EQ(counters.applied, 0uLL);
		EXPECT_EQ(world.components[7].health, 10);
		EXPECT_TRUE(touch.calls.empty());
	}

	TEST(ReactorApply, UnansweredDropped) {
		const auto fx = Fixture {};
		auto buffers = ShardBuffers<std::byte> { 1u };
		{
			auto w = RecordWriter { buffers.claim(0u) };
			auto s = Sender { senderKey(1uLL) };
			send(w, s, target(1uLL, 1u), fx.addHealth, 5);
		}
		auto counters = ApplyCounters {};
		auto touched = 0u;
		barrier(
			buffers,
			fx,
			[&](const Bucketed& result_) {
				applyRecords(
					fx.table,
					result_.applied,
					[](Target, ref<const MessageInfo>, u16) { return ResolvedComponent { nullptr, true }; },
					[&](Target, ComponentTag) { ++touched; },
					counters
				);
			}
		);
		EXPECT_EQ(counters.unanswered, 1uLL);
		EXPECT_EQ(counters.staleSubject, 0uLL);
		EXPECT_EQ(counters.applied, 0uLL);
		EXPECT_EQ(touched, 0u);
	}

	TEST(ReactorApply, TouchedOncePerRecord) {
		const auto fx = Fixture {};
		auto world = World { 8u };
		auto buffers = ShardBuffers<std::byte> { 1u };
		{
			auto w = RecordWriter { buffers.claim(0u) };
			auto s = Sender { senderKey(1uLL) };
			for (auto i = 0; i < 3; ++i) {
				send(w, s, target(1uLL, 2u), fx.addHealth, 1);
			}
		}
		auto counters = ApplyCounters {};
		auto touch = Touch {};
		barrier(
			buffers,
			fx,
			[&](const Bucketed& result_) { run(fx, world, counters, touch, result_.applied); }
		);
		ASSERT_EQ(touch.calls.size(), 3uz);
		for (const auto& [subject, tag] : touch.calls) {
			EXPECT_EQ(subject, target(1uLL, 2u));
			EXPECT_EQ(tag, fx.table.info(fx.addHealth).component);
		}
	}

	TEST(ReactorApply, ChunksGiveSameState) {
		constexpr auto subjects = 50u;
		const auto fx = Fixture {};
		auto buffers = ShardBuffers<std::byte> { 1u };
		{
			auto w = RecordWriter { buffers.claim(0u) };
			// order-sensitive per subject (add/scale mix); distinct senders so counters do not decide alone
			for (auto i = 0u; i < 2'000u; ++i) {
				auto sender = Sender { senderKey(1uLL + (i * 7u) % 5u), i / 5u };
				const auto to = target(1uLL, (i * 13u) % subjects);
				if (i % 3u == 0u) {
					send(w, sender, to, fx.scale, 3, 2);

				} else {
					send(w, sender, to, fx.addHealth, static_cast<s32>(i % 11u));
				}
			}
		}
		barrier(
			buffers,
			fx,
			[&](const Bucketed& result_) {
				auto reference = World { subjects, 7 };
				auto counters = ApplyCounters {};
				auto touch = Touch {};
				run(fx, reference, counters, touch, result_.applied);
				ASSERT_EQ(counters.applied, 2'000uLL);

				for (const auto maxRecords : { 37u, 100u }) {
				const auto chunks = cutBySubject(result_.applied, maxRecords);
				ASSERT_GT(chunks.size(), 2uz);
				for (const auto reverse : { false, true }) {
					auto world = World { subjects, 7 };
					auto c = ApplyCounters {};
					auto t = Touch {};
					for (auto i = 0uz; i < chunks.size(); ++i) {
						const auto& chunk = chunks[reverse ? chunks.size() - 1uz - i : i];
						run(fx, world, c, t, std::span { result_.applied }.subspan(chunk.first, chunk.count));
					}
					EXPECT_EQ(c.applied, 2'000uLL);
					for (auto s = 0u; s < subjects; ++s) {
						EXPECT_EQ(world.components[s].health, reference.components[s].health);
					}
				}
				}
				// the reference must not be trivially equal to an untouched world
				EXPECT_NE(reference.components[0].health, 7);
			}
		);
	}

	/**/

	namespace {
		Target target(const u64 uid_, const u32 slot_) {
			return Target { Handle::make(Uid { uid_ }, Location::make(DomainId { 1u }, SlotIndex { slot_ })) };
		}

		void send(ref<RecordWriter> writer_, ref<Sender> sender_, const Target to_, const MessageId id_, const s32 a_) {
			std::byte slot[4];
			packPayload(std::span<std::byte> { slot }, a_);
			writer_.write(sender_, to_, id_, slot);
		}

		void send(ref<RecordWriter> writer_, ref<Sender> sender_, const Target to_, const MessageId id_, const s32 a_, const s32 b_) {
			std::byte slot[8];
			packPayload(std::span<std::byte> { slot }, a_, b_);
			writer_.write(sender_, to_, id_, slot);
		}

		void run(
			ref<const Fixture> fx_,
			ref<World> world_,
			ref<ApplyCounters> counters_,
			ref<Touch> touch_,
			std::span<const ptr<RecordHeader>> records_
		) {
			applyRecords(
				fx_.table,
				records_,
				[&](const Target subject_, ref<const MessageInfo>, u16) { return world_.resolve(subject_); },
				[&](const Target subject_, const ComponentTag tag_) { touch_.calls.emplace_back(subject_, tag_); },
				counters_
			);
		}

		template <typename Fn_>
		void barrier(ref<ShardBuffers<std::byte>> buffers_, ref<const Fixture> fx_, Fn_&& fn_) {
			buffers_.drain([&](const std::span<const std::span<std::byte>> shards_) { fn_(bucket(fx_.table, shards_, MoveMap {})); });
		}
	}
}

/**/

namespace {
	Target senderKey(const u64 uid_) noexcept {
		return Target { Handle::make(Uid { uid_ }, Location::make(DomainId { 1u }, SlotIndex { 1u })) };
	}
}