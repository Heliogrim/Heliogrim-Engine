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
			struct Damage {
				using component_type = Vitals;
				s32 amount;
			};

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

		struct Fixture {
		public:
			Fixture() {
				addHealth = *table.registerApplied<&Vitals::addHealth>();
				scale = *table.registerApplied<&Vitals::scale>();
				damage = *table.registerConsumed<Vitals::Damage>();
			}

		public:
			MessageTable table;
			MessageId addHealth;
			MessageId scale;
			MessageId damage;
		};

		[[nodiscard]] Target target(const u64 uid_, const u32 domain_, const u32 slot_);

		void send(ref<RecordWriter> writer_, ref<Sender> sender_, const Target to_, const MessageId id_, const s32 a_);

		void send(ref<RecordWriter> writer_, ref<Sender> sender_, const Target to_, const MessageId id_, const s32 a_, const s32 b_);

		template <typename Fn_>
		void barrier(ref<ShardBuffers<std::byte>> buffers_, ref<const Fixture> fx_, Fn_&& fn_);

		[[nodiscard]] s32 firstArg(const ptr<RecordHeader> header_);
	}

	static_assert(std::is_same_v<decltype(*std::declval<const Inbox<Vitals::Damage>&>().begin()), const Vitals::Damage&>);
	static_assert(std::is_same_v<decltype(*std::declval<Inbox<Vitals::Damage>&>().begin()), Vitals::Damage&>);

	TEST(Bucket, EmptyBarrier) {
		const auto fx = Fixture {};
		const auto result = bucket(fx.table, {}, MoveMap {});
		EXPECT_TRUE(result.applied.empty());
		EXPECT_TRUE(result.domains.empty());
		EXPECT_TRUE(result.consumed.empty());
		EXPECT_TRUE(cutBySubject({}, 100u).empty());
	}

	TEST(Bucket, DomainThenSlotThenKey) {
		const auto fx = Fixture {};
		auto buffers = ShardBuffers<std::byte> { 3u };
		{
			auto w0 = RecordWriter { buffers.claim(0u) };
			auto w1 = RecordWriter { buffers.claim(1u) };
			auto w2 = RecordWriter { buffers.claim(2u) };
			auto sender = Sender { senderKey(1uLL) };
			send(w0, sender, target(1uLL, 2u, 9u), fx.addHealth, 1);
			send(w1, sender, target(9uLL, 2u, 3u), fx.addHealth, 2);
			send(w2, sender, target(2uLL, 1u, 9u), fx.addHealth, 3);
			send(w0, sender, target(8uLL, 1u, 3u), fx.addHealth, 4);
		}
		barrier(
			buffers,
			fx,
			[](const Bucketed& result_) {
				ASSERT_EQ(result_.applied.size(), 4uz);
				EXPECT_EQ(firstArg(result_.applied[0]), 4);
				EXPECT_EQ(firstArg(result_.applied[1]), 3);
				EXPECT_EQ(firstArg(result_.applied[2]), 2);
				EXPECT_EQ(firstArg(result_.applied[3]), 1);
				ASSERT_EQ(result_.domains.size(), 2uz);
				EXPECT_EQ(result_.domains[0].domain, DomainId { 1u });
				EXPECT_EQ(result_.domains[0].first, 0u);
				EXPECT_EQ(result_.domains[0].count, 2u);
				EXPECT_EQ(result_.domains[1].domain, DomainId { 2u });
				EXPECT_EQ(result_.domains[1].first, 2u);
				EXPECT_EQ(result_.domains[1].count, 2u);
			}
		);
	}

	TEST(Bucket, StaleAndNewOwnerOfOneSlot) {
		const auto fx = Fixture {};
		auto buffers = ShardBuffers<std::byte> { 1u };
		{
			auto w = RecordWriter { buffers.claim(0u) };
			auto sender = Sender { senderKey(1uLL) };
			send(w, sender, target(8uLL, 1u, 3u), fx.damage, 80);
			send(w, sender, target(5uLL, 1u, 3u), fx.damage, 50);
			send(w, sender, target(8uLL, 1u, 3u), fx.damage, 81);
		}
		barrier(
			buffers,
			fx,
			[&](const Bucketed& result_) {
				ASSERT_EQ(result_.consumed.size(), 1uz);
				const auto& runs = result_.consumed[0].runs;
				ASSERT_EQ(runs.size(), 2uz);
				EXPECT_EQ(runs[0].subject.handle.uid(), Uid { 5uLL });
				EXPECT_EQ(runs[0].count, 1u);
				EXPECT_EQ(runs[1].subject.handle.uid(), Uid { 8uLL });
				EXPECT_EQ(runs[1].first, 1u);
				EXPECT_EQ(runs[1].count, 2u);
			}
		);
	}

	TEST(Bucket, MovedSubjectRekeyed) {
		const auto fx = Fixture {};
		auto buffers = ShardBuffers<std::byte> { 1u };
		{
			auto w = RecordWriter { buffers.claim(0u) };
			auto sender = Sender { senderKey(1uLL) };
			send(w, sender, target(7uLL, 1u, 3u), fx.addHealth, 1);
			send(w, sender, target(9uLL, 1u, 4u), fx.addHealth, 2);
			send(w, sender, target(7uLL, 2u, 5u), fx.addHealth, 3);
		}
		const auto moved = MoveMap { { Uid { 7uLL }, Location::make(DomainId { 2u }, SlotIndex { 5u }) } };
		buffers.drain(
			[&](const std::span<const std::span<std::byte>> shards_) {
				const auto result = bucket(fx.table, shards_, moved);
				ASSERT_EQ(result.domains.size(), 2uz);
				EXPECT_EQ(result.domains[0].domain, DomainId { 1u });
				EXPECT_EQ(result.domains[0].count, 1u);
				EXPECT_EQ(result.domains[1].domain, DomainId { 2u });
				ASSERT_EQ(result.domains[1].count, 2u);
				for (auto i = 0u; i < 2u; ++i) {
					EXPECT_EQ(result.applied[result.domains[1].first + i]->subject.handle, target(7uLL, 2u, 5u).handle);
				}
			}
		);
	}

	TEST(Bucket, MovedSubjectRekeyedConsumed) {
		const auto fx = Fixture {};
		auto buffers = ShardBuffers<std::byte> { 1u };
		{
			auto w = RecordWriter { buffers.claim(0u) };
			auto sender = Sender { senderKey(1uLL) };
			send(w, sender, target(7uLL, 1u, 3u), fx.damage, 10);
			send(w, sender, target(7uLL, 2u, 5u), fx.damage, 20);
		}
		const auto moved = MoveMap { { Uid { 7uLL }, Location::make(DomainId { 2u }, SlotIndex { 5u }) } };
		buffers.drain(
			[&](const std::span<const std::span<std::byte>> shards_) {
				const auto result = bucket(fx.table, shards_, moved);
				ASSERT_EQ(result.consumed.size(), 1uz);
				const auto& runs = result.consumed[0].runs;
				ASSERT_EQ(runs.size(), 1uz);
				EXPECT_EQ(runs[0].subject, target(7uLL, 2u, 5u));
				EXPECT_EQ(runs[0].count, 2u);
				ASSERT_EQ(result.consumed[0].payloads.size(), 2uz * sizeof(Vitals::Damage));
				auto amounts = std::array<Vitals::Damage, 2uz> {};
				std::memcpy(amounts.data(), result.consumed[0].payloads.data(), sizeof(amounts));
				EXPECT_EQ(amounts[0].amount, 10);
				EXPECT_EQ(amounts[1].amount, 20);
			}
		);
	}

	TEST(Bucket, EmptyMoveMapLeavesKeys) {
		const auto fx = Fixture {};
		auto buffers = ShardBuffers<std::byte> { 1u };
		{
			auto w = RecordWriter { buffers.claim(0u) };
			auto sender = Sender { senderKey(1uLL) };
			send(w, sender, target(7uLL, 1u, 3u), fx.addHealth, 1);
			send(w, sender, target(7uLL, 2u, 5u), fx.addHealth, 3);
		}
		buffers.drain(
			[&](const std::span<const std::span<std::byte>> shards_) {
				const auto result = bucket(fx.table, shards_, MoveMap {});
				ASSERT_EQ(result.domains.size(), 2uz);
				EXPECT_EQ(result.domains[0].count, 1u);
				EXPECT_EQ(result.domains[1].count, 1u);
			}
		);
	}

	TEST(Bucket, SenderOrderAcrossMethods) {
		const auto fx = Fixture {};
		auto buffers = ShardBuffers<std::byte> { 2u };
		{
			auto w0 = RecordWriter { buffers.claim(0u) };
			auto w1 = RecordWriter { buffers.claim(1u) };
			auto late = Sender { senderKey(7uLL) };
			auto early = Sender { senderKey(3uLL) };
			const auto to = target(1uLL, 1u, 1u);
			// the scale is written to the other shard and first in memory order; counters still decide
			send(w0, late, to, fx.addHealth, 5);
			send(w1, late, to, fx.scale, 2, 1);
			send(w1, early, to, fx.addHealth, 99);
		}
		barrier(
			buffers,
			fx,
			[&](const Bucketed& result_) {
				ASSERT_EQ(result_.applied.size(), 3uz);
				EXPECT_EQ(result_.applied[0]->source, senderKey(3uLL));
				EXPECT_EQ(result_.applied[1]->message, fx.addHealth);
				EXPECT_EQ(result_.applied[1]->source, senderKey(7uLL));
				EXPECT_EQ(result_.applied[2]->message, fx.scale);
			}
		);
	}

	TEST(Bucket, LeadingKeyBeforeSource) {
		const auto fx = Fixture {};
		auto buffers = ShardBuffers<std::byte> { 1u };
		{
			auto w = RecordWriter { buffers.claim(0u) };
			auto a = Sender { senderKey(1uLL), 0u, 20uLL };
			auto b = Sender { senderKey(9uLL), 0u, 10uLL };
			send(w, a, target(1uLL, 1u, 1u), fx.addHealth, 1);
			send(w, b, target(1uLL, 1u, 1u), fx.addHealth, 2);
		}
		barrier(
			buffers,
			fx,
			[&](const Bucketed& result_) {
				ASSERT_EQ(result_.applied.size(), 2uz);
				EXPECT_EQ(result_.applied[0]->key, 10uLL);
				EXPECT_EQ(result_.applied[1]->key, 20uLL);
			}
		);
	}

	TEST(Bucket, DuplicateCounterIsTotal) {
		const auto fx = Fixture {};
		auto orders = Vector<Vector<s32>> {};
		for (const auto swap : { false, true }) {
			auto buffers = ShardBuffers<std::byte> { 2u };
			{
				auto w0 = RecordWriter { buffers.claim(0u) };
				auto w1 = RecordWriter { buffers.claim(1u) };
				// two parallel ticks of one sender: equal (key, source, counter)
				auto t0 = Sender { senderKey(4uLL), 0u, 5uLL };
				auto t1 = Sender { senderKey(4uLL), 0u, 5uLL };
				send(swap ? w1 : w0, t0, target(1uLL, 1u, 1u), fx.addHealth, 7);
				send(swap ? w0 : w1, t1, target(1uLL, 1u, 1u), fx.addHealth, 3);
			}
			barrier(
				buffers,
				fx,
				[&](const Bucketed& result_) {
					auto& order = orders.emplace_back();
					ASSERT_EQ(result_.applied.size(), 2uz);
					for (const auto& header : result_.applied) {
						order.push_back(firstArg(header));
					}
				}
			);
		}
		ASSERT_EQ(orders.size(), 2uz);
		EXPECT_EQ(orders[0], orders[1]);
	}

	TEST(Bucket, ConsumedIsContiguous) {
		const auto fx = Fixture {};
		auto buffers = ShardBuffers<std::byte> { 4u };
		{
			auto w0 = RecordWriter { buffers.claim(0u) };
			auto w1 = RecordWriter { buffers.claim(1u) };
			auto w2 = RecordWriter { buffers.claim(2u) };
			auto w3 = RecordWriter { buffers.claim(3u) };
			ptr<RecordWriter> writers[4] = { &w0, &w1, &w2, &w3 };
			auto sender = Sender { senderKey(6uLL) };
			auto other = Sender { senderKey(2uLL) };
			auto n = 0u;
			for (const auto slot : { 7u, 2u, 5u }) {
				// per subject: sender 6 writes 100*slot+0, +1; sender 2 writes 100*slot+2 (sorts first)
				send(*writers[n++ % 4u], sender, target(slot, 1u, slot), fx.damage, static_cast<s32>(100u * slot));
				send(*writers[n++ % 4u], sender, target(slot, 1u, slot), fx.damage, static_cast<s32>(100u * slot + 1u));
				send(*writers[n++ % 4u], other, target(slot, 1u, slot), fx.damage, static_cast<s32>(100u * slot + 2u));
			}
		}
		barrier(
			buffers,
			fx,
			[&](const Bucketed& result_) {
				ASSERT_EQ(result_.consumed.size(), 1uz);
				const auto& runs = result_.consumed[0];
				ASSERT_EQ(runs.runs.size(), 3uz);
				EXPECT_EQ(runs.payloads.size(), 9uz * sizeof(Vitals::Damage));
				EXPECT_EQ(runs.components.size(), 9uz);
				const auto slots = std::array { 2u, 5u, 7u };
				for (auto i = 0uz; i < 3uz; ++i) {
					const auto& run = runs.runs[i];
					EXPECT_EQ(run.subject.handle.slot(), SlotIndex { slots[i] });
					ASSERT_EQ(run.count, 3u);
					auto inbox = Inbox<const Vitals::Damage> {
						std::span<const Vitals::Damage> {
							reinterpret_cast<ptr<const Vitals::Damage>>(runs.payloads.data()) + run.first,
							run.count
						}
					};
					auto seen = Vector<s32> {};
					for (const auto& damage : std::as_const(inbox)) {
						seen.push_back(damage.amount);
					}
					const auto base = static_cast<s32>(100u * slots[i]);
					EXPECT_EQ(seen, (Vector<s32> { base + 2, base, base + 1 }));
				}
			}
		);
	}

	TEST(Bucket, CutNeverSplitsSubject) {
		const auto fx = Fixture {};
		auto buffers = ShardBuffers<std::byte> { 1u };
		{
			auto w = RecordWriter { buffers.claim(0u) };
			auto sender = Sender { senderKey(1uLL) };
			auto n = 0u;
			for (const auto count : { 1u, 400u, 3u, 3u }) {
				++n;
				for (auto i = 0u; i < count; ++i) {
					send(w, sender, target(n, 1u, n), fx.addHealth, 1);
				}
			}
		}
		barrier(
			buffers,
			fx,
			[&](const Bucketed& result_) {
				ASSERT_EQ(result_.domains.size(), 1uz);
				const auto chunks = cutBySubject(result_.applied, 100u);
				ASSERT_EQ(chunks.size(), 3uz);
				EXPECT_EQ(chunks[0].count, 1u);
				EXPECT_EQ(chunks[1].count, 400u);
				EXPECT_EQ(chunks[2].count, 6u);
				EXPECT_EQ(chunks[1].first, 1u);
				EXPECT_EQ(chunks[2].first, 401u);
				auto total = 0u;
				for (const auto& chunk : chunks) {
					EXPECT_EQ(chunk.domain, DomainId { 1u });
					total += chunk.count;
				}
				EXPECT_EQ(total, 407u);
			}
		);
	}

	/**/

	namespace {
		Target target(const u64 uid_, const u32 domain_, const u32 slot_) {
			return Target { Handle::make(Uid { uid_ }, Location::make(static_cast<DomainId>(domain_), SlotIndex { slot_ })) };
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

		template <typename Fn_>
		void barrier(ref<ShardBuffers<std::byte>> buffers_, ref<const Fixture> fx_, Fn_&& fn_) {
			buffers_.drain([&](const std::span<const std::span<std::byte>> shards_) { fn_(bucket(fx_.table, shards_, MoveMap {})); });
		}

		s32 firstArg(const ptr<RecordHeader> header_) {
			auto value = s32 {};
			std::memcpy(&value, reinterpret_cast<ptr<std::byte>>(header_) + sizeof(RecordHeader), sizeof(value));
			return value;
		}
	}
}

/**/

namespace {
	Target senderKey(const u64 uid_) noexcept {
		return Target { Handle::make(Uid { uid_ }, Location::make(DomainId { 1u }, SlotIndex { 1u })) };
	}
}