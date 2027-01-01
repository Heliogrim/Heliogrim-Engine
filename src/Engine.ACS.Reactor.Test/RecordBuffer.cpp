#include "pch.h"

/**/

import Engine.ACS;
import Engine.ACS.Reactor;
import Engine.Common;

using namespace hg::engine::acs;
using namespace hg;

namespace {
	/** Sender key from a numeric uid; any fixed location. */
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

			void mixed(const u8 a_, const u32 b_) {
				health = a_ + static_cast<s32>(b_);
			}
		};

		[[nodiscard]] Target target();
	}

	static_assert(not std::same_as<Target, Handle>);

	TEST(RecordBuffer, RegisterAndFind) {
		auto table = MessageTable {};
		EXPECT_FALSE(table.find(&Vitals::scale).has_value());

		const auto id = table.registerApplied<&Vitals::addHealth>();
		ASSERT_TRUE(id.has_value());
		EXPECT_EQ(table.find(&Vitals::addHealth), *id);
		EXPECT_EQ(table.size(), 1u);

		const auto again = table.registerApplied<&Vitals::addHealth>();
		ASSERT_FALSE(again.has_value());
		EXPECT_EQ(again.error(), MessageError::eDuplicate);

		const auto consumed = table.registerConsumed<Vitals::Damage>();
		ASSERT_TRUE(consumed.has_value());
		EXPECT_EQ(table.find<Vitals::Damage>(), *consumed);
		EXPECT_EQ(table.info(*consumed).kind, MessageKind::eConsumed);
	}

	TEST(RecordBuffer, ApplyThunkCallsMethod) {
		auto table = MessageTable {};
		const auto id = table.registerApplied<&Vitals::scale>();
		ASSERT_TRUE(id.has_value());
		EXPECT_EQ(table.info(*id).payloadSize, 8u);

		std::byte payload[8];
		packPayload(std::span<std::byte> { payload }, s32 { 3 }, s32 { 2 });

		auto vitals = Vitals { 10 };
		table.info(*id).apply(&vitals, payload);
		EXPECT_EQ(vitals.health, 15);
	}

	TEST(RecordBuffer, WriteStampsSender) {
		auto buffers = ShardBuffers<std::byte> { 1u };
		auto sender = Sender { senderKey(5uLL), 0u, 99uLL };
		{
			auto writer = RecordWriter { buffers.claim(0u) };
			const std::byte four[4] {};
			const std::byte eight[8] {};
			writer.write(sender, target(), MessageId { 0u }, four);
			writer.write(sender, target(), MessageId { 1u }, eight);
		}
		EXPECT_EQ(sender.counter, 2u);

		auto sizes = Vector<u32> {};
		buffers.drain(
			[&](const std::span<const std::span<std::byte>> shards_) {
				forEachRecord(
					shards_[0],
					[&](ref<RecordHeader> header_, const std::span<std::byte> payload_) {
						EXPECT_EQ(header_.counter, sizes.size());
						EXPECT_EQ(header_.key, 99uLL);
						EXPECT_EQ(header_.source, senderKey(5uLL));
						sizes.push_back(static_cast<u32>(payload_.size()));
					}
				);
			}
		);
		EXPECT_EQ(sizes, (Vector<u32> { 4u, 8u }));
	}

	TEST(RecordBuffer, WalkRoundTrip) {
		auto buffers = ShardBuffers<std::byte> { 1u };
		auto sender = Sender { senderKey(5uLL), 0u, 99uLL };
		{
			auto writer = RecordWriter { buffers.claim(0u) };
			for (auto i = 0u; i < 1000u; ++i) {
				auto payload = Vector<std::byte>(i % 13u);
				for (auto j = 0uz; j < payload.size(); ++j) {
					payload[j] = static_cast<std::byte>(i + j);
				}
				writer.write(sender, target(), MessageId { static_cast<u16>(i % 7u) }, payload, static_cast<u16>(i % 3u));
			}
		}

		auto seen = 0u;
		buffers.drain(
			[&](const std::span<const std::span<std::byte>> shards_) {
				forEachRecord(
					shards_[0],
					[&](ref<RecordHeader> header_, const std::span<std::byte> payload_) {
						EXPECT_EQ(header_.counter, seen);
						EXPECT_EQ(header_.source, senderKey(5uLL));
						EXPECT_EQ(header_.key, 99uLL);
						EXPECT_EQ(header_.subject, target());
						EXPECT_EQ(header_.message, MessageId { static_cast<u16>(seen % 7u) });
						EXPECT_EQ(header_.component, seen % 3u);
						ASSERT_EQ(payload_.size(), seen % 13u);
						for (auto j = 0uz; j < payload_.size(); ++j) {
							EXPECT_EQ(payload_[j], static_cast<std::byte>(seen + j));
						}
						++seen;
					}
				);
			}
		);
		EXPECT_EQ(seen, 1000u);
	}

	TEST(RecordBuffer, PaddingIsZero) {
		auto table = MessageTable {};
		const auto id = table.registerApplied<&Vitals::mixed>();
		ASSERT_TRUE(id.has_value());
		EXPECT_EQ(table.info(*id).payloadSize, 8u);

		std::byte slot[8];
		std::memset(slot, 0xCD, sizeof(slot));
		packPayload(std::span<std::byte> { slot }, u8 { 1u }, u32 { 2u });
		EXPECT_EQ(slot[1], std::byte { 0 });
		EXPECT_EQ(slot[2], std::byte { 0 });
		EXPECT_EQ(slot[3], std::byte { 0 });

		auto vitals = Vitals { 0 };
		table.info(*id).apply(&vitals, slot);
		EXPECT_EQ(vitals.health, 3);
	}

	/**/

	namespace {
		Target target() {
			return Target { Handle::make(Uid { 7uLL }, Location::make(DomainId { 1u }, SlotIndex { 2u })) };
		}
	}
}

/**/

namespace {
	Target senderKey(const u64 uid_) noexcept {
		return Target { Handle::make(Uid { uid_ }, Location::make(DomainId { 1u }, SlotIndex { 1u })) };
	}
}
