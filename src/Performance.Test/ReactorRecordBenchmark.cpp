#include "pch.h"

/**/

#include <cstdio>

import Engine.ACS;
import Engine.Common;
import std;

using namespace hg::engine::acs;
using namespace hg;

namespace {
	[[nodiscard]] Target senderKey(u64 uid_) noexcept;
}

/**
 * Reactor record path benchmarks; DISABLED by default, run with
 *	`--gtest_also_run_disabled_tests --gtest_filter=ReactorRecordBenchmark.*`
 * Only meaningful on an optimized build. Single thread: shards are written in turn, no contention is measured.
 * Per rep: untimed fill, timed phase; the first rep of each configuration is an untimed warm-up.
 */
namespace Performance {
	namespace {
		constexpr auto benchDomain = DomainId { 1u };
		constexpr u64 minRecords = 4'000'000uLL;

		volatile u64 sink = 0u;

		struct Unit {
		public:
			struct Damage {
				using component_type = Unit;
				s32 amount;
			};

		public:
			s32 health;
			s32 incomingHeal;

		public:
			void addHealth(const s32 a_) {
				health += a_;
			}
		};

		struct Fixture {
		public:
			Fixture() {
				std::ignore = table.registerApplied<&Unit::addHealth>();
				damage = *table.registerConsumed<Unit::Damage>();
				heal = *table.registerAccumulator<&Unit::incomingHeal, Sum>();
			}

		public:
			MessageTable table;
			MessageId damage;
			MessageId heal;
		};

		struct Timer {
		public:
			u64 nanos = 0u;
			std::chrono::steady_clock::time_point start;

		public:
			void begin() {
				start = std::chrono::steady_clock::now();
			}

			void end() {
				nanos += static_cast<u64>(
					std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count()
				);
			}

			[[nodiscard]] double per(const u64 records_) const {
				return static_cast<double>(nanos) / static_cast<double>(records_);
			}
		};

		struct World {
		public:
			explicit World(const u32 subjects_) :
				units(subjects_, Unit { 0, 0 }) {}

		public:
			Vector<Unit> units;

		public:
			[[nodiscard]] ResolvedComponent resolve(const Target subject_) {
				const auto slot = static_cast<u32>(subject_.handle.slot());
				if (slot >= units.size() || subject_.handle.uid() != Uid { slot + 1uLL }) {
					return { nullptr, false };
				}

				return { std::addressof(units[slot]), true };
			}
		};

		void report(ptr<const char> name_, u32 records_, u16 shards_, ptr<const char> spread_, double value_, ptr<const char> unit_);

		[[nodiscard]] Target target(u32 slot_);

		[[nodiscard]] Vector<Target> targets(u32 records_, u32 subjects_);

		[[nodiscard]] bool before(ptr<const RecordHeader> a_, ptr<const RecordHeader> b_);

		void sendAll(
			ref<const Fixture> fx_,
			ref<ShardBuffers<std::byte>> buffers_,
			ref<const Vector<Target>> targets_,
			MessageId id_,
			bool lookup_,
			ptr<Timer> timer_
		);

		void runConfig(u32 records_, u16 shards_, bool hot_);
	}

	TEST(ReactorRecordBenchmark, DISABLED_RecordPath) {
		for (const auto records : { 10'000u, 1'000'000u }) {
			for (const auto shards : { u16 { 1u }, u16 { 8u } }) {
				for (const auto hot : { false, true }) {
					runConfig(records, shards, hot);
				}
			}
		}
	}

	/**/

	namespace {
		void report(const ptr<const char> name_, const u32 records_, const u16 shards_, const ptr<const char> spread_, const double value_, const ptr<const char> unit_) {
			std::printf("[ BENCH    ] %-26s R=%-8u shards=%u %-5s %10.2f %s\n", name_, records_, shards_, spread_, value_, unit_);
		}

		[[nodiscard]] Target target(const u32 slot_) {
			return Target { Handle::make(Uid { slot_ + 1uLL }, Location::make(benchDomain, SlotIndex { slot_ })) };
		}

		/** Precomputed outside every timer: the target of record i (random subject order). */
		[[nodiscard]] Vector<Target> targets(const u32 records_, const u32 subjects_) {
			::hg::assertrt(subjects_ <= Location::slotMask);
			auto slots = Vector<u32> {};
			slots.reserve(records_);
			for (u32 i = 0u; i < records_; ++i) {
				slots.push_back(i % subjects_);
			}
			std::ranges::shuffle(slots, std::mt19937_64 { 0x5eed });
			auto result = Vector<Target> {};
			result.reserve(records_);
			for (const auto slot : slots) {
				result.push_back(target(slot));
			}
			return result;
		}

		[[nodiscard]] bool before(const ptr<const RecordHeader> a_, const ptr<const RecordHeader> b_) {
			const auto ha = a_->subject.handle;
			const auto hb = b_->subject.handle;
			if (ha.domain() != hb.domain()) {
				return ha.domain() < hb.domain();
			}

			if (ha.slot() != hb.slot()) {
				return ha.slot() < hb.slot();
			}

			if (ha.uid() != hb.uid()) {
				return static_cast<u64>(ha.uid()) < static_cast<u64>(hb.uid());
			}

			if (a_->key != b_->key) {
				return a_->key < b_->key;
			}

			if (a_->source.handle.uid() != b_->source.handle.uid()) {
				return static_cast<u64>(a_->source.handle.uid()) < static_cast<u64>(b_->source.handle.uid());
			}

			if (a_->counter != b_->counter) {
				return a_->counter < b_->counter;
			}

			if (a_->message != b_->message) {
				return static_cast<u16>(a_->message) < static_cast<u16>(b_->message);
			}

			return std::memcmp(a_ + 1, b_ + 1, a_->size) < 0;
		}

		/** Fills the shard buffers round robin (the timed part when timer_ is set). */
		void sendAll(
			const ref<const Fixture> fx_,
			const ref<ShardBuffers<std::byte>> buffers_,
			const ref<const Vector<Target>> targets_,
			const MessageId id_,
			const bool lookup_,
			const ptr<Timer> timer_
		) {
			const auto shards = buffers_.shards();
			auto writers = Vector<RecordWriter> {};
			for (u16 s = 0u; s < shards; ++s) {
				writers.emplace_back(buffers_.claim(s));
			}
			auto senders = Vector<Sender> {};
			for (u32 s = 0u; s < 64u; ++s) {
				senders.push_back(Sender { senderKey(1uLL + s) });
			}
			if (timer_ != nullptr) {
				timer_->begin();
			}
			for (auto i = 0uz; i < targets_.size(); ++i) {
				const auto id = lookup_ ? *fx_.table.find(&Unit::addHealth) : id_;
				std::byte slot[4];
				packPayload(std::span<std::byte> { slot }, static_cast<s32>(i & 15uz));
				writers[i % shards].write(senders[i & 63uz], targets_[i], id, slot);
			}
			if (timer_ != nullptr) {
				timer_->end();
			}
		}

		void runConfig(const u32 records_, const u16 shards_, const bool hot_) {
			const auto fx = Fixture {};
			const auto subjects = hot_ ? std::max(1u, records_ / 1'000u) : records_;
			const auto spread = hot_ ? "hot" : "quiet";
			const auto to = targets(records_, subjects);
			const auto applied = *fx.table.find(&Unit::addHealth);
			auto world = World { subjects };
			const auto reps = static_cast<u32>(std::max(1uLL, minRecords / records_));

			auto buffers = ShardBuffers<std::byte> { shards_ };
			auto consumedBuffers = ShardBuffers<std::byte> { shards_ };
			auto accs = Vector<AccumulatorWriter> {};
			for (u16 s = 0u; s < shards_; ++s) {
				accs.emplace_back(fx.table);
			}

			auto send = Timer {};
			auto bucketT = Timer {};
			auto sortT = Timer {};
			auto applyT = Timer {};
			auto gatherT = Timer {};
			auto addT = Timer {};
			auto combineT = Timer {};
			auto foldT = Timer {};
			auto bytes = u64 { 0u };
			auto acc = u64 { 0u };

			for (u32 rep = 0u; rep <= reps; ++rep) {
				const auto timed = rep != 0u; // rep 0 is the warm-up
				/**/
				// applied: send (with the member-pointer lookup per send)
				sendAll(fx, buffers, to, applied, true, timed ? &send : nullptr);
				buffers.drain(
					[&](const std::span<const std::span<std::byte>> shards_) {
						auto total = 0uz;
						auto pointers = Vector<ptr<RecordHeader>> {};
						pointers.reserve(records_);
						for (const auto bytesOfShard : shards_) {
							total += bytesOfShard.size();
							forEachRecord(
								bytesOfShard,
								[&](const ref<RecordHeader> h_, const std::span<std::byte>) { pointers.push_back(std::addressof(h_)); }
							);
						}
						bytes = total;

						/**/
						// std::sort alone, same key order, on the arrival order (untimed copy)
						auto copy = pointers;
						auto s = Timer {};
						s.begin();
						std::ranges::sort(copy, before);
						s.end();
						if (timed) {
							sortT.nanos += s.nanos;
						}
						acc += reinterpret_cast<u64>(copy.front());

						auto b = Timer {};
						b.begin();
						auto result = bucket(fx.table, shards_, MoveMap {});
						b.end();
						auto a = Timer {};
						a.begin();
						auto counters = ApplyCounters {};
						applyRecords(
							fx.table,
							result.applied,
							[&](const Target subject_, const ref<const MessageInfo>, const u16) { return world.resolve(subject_); },
							[](const Target, const ComponentTag) {},
							counters
						);
						a.end();
						acc += counters.applied;
						if (timed) {
							bucketT.nanos += b.nanos;
							applyT.nanos += a.nanos;
						}
					}
				);

				/**/
				// consumed bucket+gather: bucket over consumed records only (send untimed)
				sendAll(fx, consumedBuffers, to, fx.damage, false, nullptr);
				consumedBuffers.drain(
					[&](const std::span<const std::span<std::byte>> shards_) {
						auto g = Timer {};
						g.begin();
						auto result = bucket(fx.table, shards_, MoveMap {});
						g.end();
						acc += result.consumed.size();
						if (timed) {
							gatherT.nanos += g.nanos;
						}
					}
				);

				/**/
				// accumulator: add, combine, fold
				{
					auto senders = Vector<Sender> {};
					for (u32 s = 0u; s < 64u; ++s) {
						senders.push_back(Sender { senderKey(1uLL + s) });
					}
					auto a = Timer {};
					a.begin();
					for (auto i = 0uz; i < to.size(); ++i) {
						const auto v = static_cast<s32>(i & 15uz);
						accs[i % shards_].add(senders[i & 63uz], to[i], fx.heal, std::as_bytes(std::span { &v, 1uz }));
					}
					a.end();
					auto c = Timer {};
					c.begin();
					const auto set = combineShards(fx.table, accs, MoveMap {});
					c.end();
					auto f = Timer {};
					auto counters = ApplyCounters {};
					f.begin();
					foldCombined(
						fx.table,
						set,
						[&](const Target subject_, const ref<const MessageInfo>, const u16) { return world.resolve(subject_); },
						[](const Target, const ComponentTag) {},
						counters
					);
					f.end();
					acc += counters.folded;
					if (timed) {
						addT.nanos += a.nanos;
						combineT.nanos += c.nanos;
						foldT.nanos += f.nanos;
					}
				}
			}
			sink = sink + acc + static_cast<u64>(world.units[0].health);

			const auto n = static_cast<u64>(records_) * reps;
			report("send (incl. find)", records_, shards_, spread, send.per(n), "ns/record");
			report("bucket (incl. sort)", records_, shards_, spread, bucketT.per(n), "ns/record");
			report("std::sort alone", records_, shards_, spread, sortT.per(n), "ns/record");
			report("apply (array resolver)", records_, shards_, spread, applyT.per(n), "ns/record");
			report("consumed bucket+gather", records_, shards_, spread, gatherT.per(n), "ns/record");
			report("accumulator add", records_, shards_, spread, addT.per(n), "ns/record");
			report("combine", records_, shards_, spread, combineT.per(n), "ns/record");
			report("fold", records_, shards_, spread, foldT.per(n), "ns/record");
			report("applied total", records_, shards_, spread, (send.nanos + bucketT.nanos + applyT.nanos) / static_cast<double>(n), "ns/record");
			report("bytes per record", records_, shards_, spread, static_cast<double>(bytes) / records_, "bytes");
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
