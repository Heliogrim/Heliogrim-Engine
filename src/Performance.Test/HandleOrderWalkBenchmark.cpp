#include "pch.h"

/**/

#include <cstdio>

#include "Timer.hpp"

import Engine.ACS;
import Engine.ACS.Reactor;
import Engine.Common;
import std;

using namespace hg::engine::acs;
using namespace hg;

/**
 * HandleOrderWalk benchmark (W02.20.8, gate for ruling 28); DISABLED cases run with
 *	`--gtest_also_run_disabled_tests --gtest_filter=HandleOrderWalkBenchmark.*`
 * Only meaningful on an optimized build. `HG_BENCH_SMALL=1` skips N = 1M.
 * Walk: resolve a handle, read-modify-write 16 bytes at the slot (stand-in for apply), per order over the same subjects.
 * Slots are payload bytes; no actor is constructed (benchmark only: the resolved address is read as bytes).
 */
namespace Performance {
	namespace {
		constexpr u64 minRecords = 4'000'000uLL;
		constexpr u64 seed = 0x5eed;

		volatile u64 sink = 0u;

		/** Releases the domain on scope exit. */
		struct DomainGuard {
		public:
			DomainGuard() = default;

			DomainGuard(ref<const DomainGuard>) = delete;

			~DomainGuard() {
				releaseDomain(id);
			}

		public:
			ref<DomainGuard> operator=(ref<const DomainGuard>) = delete;

		public:
			DomainId id = acquireDomain();
		};

		/** One domain: table plus the region of one archetype. */
		struct Home {
		public:
			explicit Home(const ClusterDesc desc_) :
				region(desc_, table) {}

		public:
			DomainGuard domain {};
			HandleTable table { domain.id };
			ClusterRegion region;
		};

		struct Live {
			Handle handle;
			ptr<std::byte> slot = nullptr;
		};

		/** Pooled value: stand-in for a `Pool<ActorGuid, T>` page entry. */
		struct Payload {
			alignas(16) u64 words[16];
		};

		struct PooledLive {
			Handle handle;
			uptr<Payload> payload;
		};

		struct Orders {
			Vector<Handle> handle;
			Vector<Handle> memory;
			Vector<Handle> random;
		};

		struct Checksum {
			u64 addresses = 0u;
			u64 uids = 0u;
			u64 count = 0u;

			[[nodiscard]] bool operator==(const Checksum&) const noexcept = default;
		};

		[[nodiscard]] bool smallOnly();

		void report(
			const ptr<const char> name_,
			const u64 n_,
			const u32 stride_,
			const u32 subjects_,
			const ptr<const char> order_,
			const double ns_
		);

		[[nodiscard]] ptr<std::byte> place(const ref<Home> home_, const u32 stride_, const ref<Handle> out_);

		void populate(const ref<Home> home_, const u32 n_, const u32 stride_, const ref<Vector<Live>> live_);

		void moveEmptiestChunks(const ref<Home> home_, const u32 stride_, const ref<Vector<Live>> live_);

		void churn(const ref<Home> home_, const ref<Home> away_, const u32 stride_, const ref<Vector<Live>> live_);

		void churnPooled(const ref<HandleTable> table_, const ref<HandleTable> away_, const u32 n_, const ref<Vector<PooledLive>> live_);

		/** Fresh region, slots allocated in (location, uid) order of the old handles; `keys_` is indexed like `live_`. */
		void compact(const ref<Home> out_, const u32 stride_, const std::span<const Live> live_, const ref<Vector<Handle>> keys_);

		[[nodiscard]] Vector<u32> pick(const u64 live_, const u32 percent_);

		[[nodiscard]] Vector<Handle> keysOf(const std::span<const Handle> live_, const std::span<const u32> pick_);

		void sortByHandle(const ref<Vector<Handle>> keys_);

		[[nodiscard]] Orders makeOrders(const ref<const HandleTable> table_, const ref<const Vector<Handle>> subjects_);

		[[nodiscard]] Checksum checksum(const ref<const HandleTable> table_, const std::span<const Handle> keys_);

		[[nodiscard]] double walk(const ref<const HandleTable> table_, const std::span<const Handle> keys_);

		[[nodiscard]] double resolveOnly(const ref<const HandleTable> table_, const std::span<const Handle> keys_);

		[[nodiscard]] Vector<RecordHeader> headers(
			const ref<const HandleTable> table_,
			const std::span<const Handle> keys_,
			const bool address_
		);

		[[nodiscard]] double addressSortTime(const ref<const HandleTable> table_, const std::span<const Handle> subjects_);

		template <typename Less_>
		[[nodiscard]] double sortTime(std::span<const RecordHeader> input_, Less_ less_);

		[[nodiscard]] bool byLocation(const ref<const RecordHeader> a_, const ref<const RecordHeader> b_);

		[[nodiscard]] bool byAddress(const ref<const RecordHeader> a_, const ref<const RecordHeader> b_);

		void measure(
			const ptr<const char> name_,
			const u32 stride_,
			const u32 percent_,
			const ref<const HandleTable> table_,
			const std::span<const Handle> live_
		);

		void measureCompacted(
			const u32 stride_,
			const u32 percent_,
			const ref<const HandleTable> table_,
			const std::span<const Handle> live_
		);

		void runArchetype(const u32 n_, const u32 stride_);

		void runPooled(const u32 n_);
	}

	TEST(HandleOrderWalkBenchmark, OrdersVisitSameRecords) {
		constexpr auto stride = 128u;
		const auto desc = ClusterDesc { stride, 64u, 0u };
		auto home = Home { desc };
		auto away = Home { desc };
		auto live = Vector<Live> {};
		populate(home, 1'000u, stride, live);
		churn(home, away, stride, live);

		auto handles = Vector<Handle> {};
		for (const auto& entry : live) {
			handles.push_back(entry.handle);
		}
		const auto all = pick(handles.size(), 100u);
		const auto subjects = keysOf(handles, all);
		const auto orders = makeOrders(home.table, subjects);

		const auto expected = checksum(home.table, subjects);
		ASSERT_EQ(expected.count, handles.size());
		EXPECT_EQ(checksum(home.table, orders.handle), expected);
		EXPECT_EQ(checksum(home.table, orders.memory), expected);
		EXPECT_EQ(checksum(home.table, orders.random), expected);
		for (auto i = 1uz; i < orders.handle.size(); ++i) {
			EXPECT_LE(orders.handle[i - 1uz].location().bits, orders.handle[i].location().bits);
		}
		EXPECT_GT(walk(home.table, orders.handle), 0.0);

		auto previous = std::uintptr_t {};
		for (const auto key : orders.memory) {
			const auto address = reinterpret_cast<std::uintptr_t>(home.table.resolve(key));
			EXPECT_GT(address, previous);
			previous = address;
		}

		auto compacted = Home { desc };
		auto keys = Vector<Handle> {};
		compact(compacted, stride, live, keys);
		auto compactSubjects = keysOf(keys, all);
		sortByHandle(compactSubjects);
		const auto after = checksum(compacted.table, compactSubjects);
		EXPECT_EQ(after.count, expected.count);
		EXPECT_EQ(after.uids, expected.uids);

		// chunks need not rise across allocations: check the order within each chunk only
		auto ranges = Vector<std::pair<std::uintptr_t, std::uintptr_t>> {};
		compacted.region.forEachChunk(
			[&](const ptr<std::byte> base_, const u32 count_, const u32 stride_, const ptr<const u64>) {
				const auto base = reinterpret_cast<std::uintptr_t>(base_);
				ranges.push_back({ base, base + static_cast<std::uintptr_t>(count_) * stride_ });
			}
		);
		const auto chunkOf = [&](const std::uintptr_t address_) {
			for (auto i = 0uz; i < ranges.size(); ++i) {
				if (address_ >= ranges[i].first && address_ < ranges[i].second) {
					return i;
				}
			}
			return ranges.size();
		};
		previous = 0u;
		auto previousChunk = ranges.size();
		for (const auto key : compactSubjects) {
			const auto address = reinterpret_cast<std::uintptr_t>(compacted.table.resolve(key));
			const auto chunk = chunkOf(address);
			ASSERT_LT(chunk, ranges.size());
			if (chunk == previousChunk) {
				EXPECT_GT(address, previous);
			}
			previous = address;
			previousChunk = chunk;
		}
	}

	TEST(HandleOrderWalkBenchmark, DISABLED_Walk) {
		for (const auto stride : { 128u, 512u }) {
			for (const auto n : { 10'000u, 100'000u, 1'000'000u }) {
				if (n >= 1'000'000u && smallOnly()) {
					continue;
				}
				runArchetype(n, stride);
			}
		}
		for (const auto n : { 10'000u, 100'000u, 1'000'000u }) {
			if (n >= 1'000'000u && smallOnly()) {
				continue;
			}
			runPooled(n);
		}
	}

	TEST(HandleOrderWalkBenchmark, DISABLED_SortKeys) {
		for (const auto n : { 1'000u, 10'000u, 100'000u }) {
			auto rng = std::mt19937_64 { seed };
			auto input = Vector<RecordHeader> {};
			input.reserve(n);
			for (u32 i = 0u; i < n; ++i) {
				auto header = RecordHeader {};
				header.subject = Target { Handle::make(Uid { rng() | 1uLL }, Location { static_cast<u32>(rng()) }) };
				input.push_back(header);
			}
			report("SortKeys", n, 0u, 100u, "random", sortTime(input, byLocation));

			std::ranges::sort(input, byLocation);
			for (u32 i = 0u; i < n / 20u; ++i) {
				std::swap(input[rng() % n], input[rng() % n]);
			}
			report("SortKeys", n, 0u, 100u, "nearly-sorted", sortTime(input, byLocation));
		}
	}

	/**/

	namespace {
		bool smallOnly() {
			const auto* env = std::getenv("HG_BENCH_SMALL");
			return env != nullptr && std::string_view { env } == "1";
		}

		void report(const ptr<const char> name_, const u64 n_, const u32 stride_, const u32 subjects_, const ptr<const char> order_, const double ns_) {
			std::printf(
				"[ BENCH    ] %s n=%llu stride=%u subjects=%u%% order=%s %.2f ns/record\n",
				name_,
				static_cast<unsigned long long>(n_),
				stride_,
				subjects_,
				order_,
				ns_
			);
		}

		ptr<std::byte> place(const ref<Home> home_, const u32 stride_, const ref<Handle> out_) {
			const auto slot = home_.region.allocate(nextUid(), out_);
			::hg::assertrt(slot != nullptr);
			std::memset(slot, 0, stride_);
			return slot;
		}

		void populate(const ref<Home> home_, const u32 n_, const u32 stride_, const ref<Vector<Live>> live_) {
			live_.reserve(n_);
			for (u32 i = 0u; i < n_; ++i) {
				auto entry = Live {};
				entry.slot = place(home_, stride_, entry.handle);
				live_.push_back(entry);
			}
		}

		void moveEmptiestChunks(const ref<Home> home_, const u32 stride_, const ref<Vector<Live>> live_) {
			for (auto round = 0u; round < 2u; ++round) {
				auto best = ~0u;
				auto holes = 0u;
				for (u32 chunk = 0u; chunk < home_.region.chunkCount(); ++chunk) {
					const auto stats = home_.region.stats(chunk);
					if (stats.live > 0u && stats.holes > holes) {
						best = chunk;
						holes = stats.holes;
					}
				}
				if (best == ~0u) {
					return;
				}

				const auto moved = home_.region.debugMoveChunk(
					best,
					[&](const ptr<std::byte> from_, const ptr<std::byte> to_) {
						std::memcpy(to_, from_, stride_);
					}
				);
				for (auto& entry : live_) {
					if (const auto next = moved.lookup(entry.slot)) {
						entry.slot = next;
					}
				}
			}
		}

		void churn(const ref<Home> home_, const ref<Home> away_, const u32 stride_, const ref<Vector<Live>> live_) {
			auto rng = std::mt19937_64 { seed };
			for (auto round = 0u; round < 4u; ++round) {
				// free a random 30 %, allocate the same count under new uids
				std::ranges::shuffle(live_, rng);
				const auto count = live_.size() * 3uz / 10uz;
				for (auto i = 0uz; i < count; ++i) {
					home_.region.free(live_.back().slot);
					live_.pop_back();
				}
				for (auto i = 0uz; i < count; ++i) {
					auto entry = Live {};
					entry.slot = place(home_, stride_, entry.handle);
					live_.push_back(entry);
				}

				// move a random 10 % to the second domain and back: table slots are reused
				std::ranges::shuffle(live_, rng);
				for (auto i = 0uz; i < live_.size() / 10uz; ++i) {
					auto& entry = live_[i];
					const auto uid = entry.handle.uid();
					auto there = Handle {};
					const auto parked = away_.region.allocate(uid, there);
					::hg::assertrt(parked != nullptr);
					home_.region.free(entry.slot);
					entry.slot = home_.region.allocate(uid, entry.handle);
					::hg::assertrt(entry.slot != nullptr);
					std::memset(entry.slot, 0, stride_);
					away_.region.free(parked);
				}

				moveEmptiestChunks(home_, stride_, live_);
			}
		}

		void churnPooled(const ref<HandleTable> table_, const ref<HandleTable> away_, const u32 n_, const ref<Vector<PooledLive>> live_) {
			const auto add = [&]() {
				auto entry = PooledLive { Handle {}, make_uptr<Payload>() };
				entry.handle = table_.acquire(reinterpret_cast<ptr<Actor>>(entry.payload.get()), nextUid());
				::hg::assertrt(entry.handle.uid() != invalidUid);
				live_.push_back(::hg::move(entry));
			};

			live_.reserve(n_);
			for (u32 i = 0u; i < n_; ++i) {
				add();
			}

			auto rng = std::mt19937_64 { seed };
			for (auto round = 0u; round < 4u; ++round) {
				std::ranges::shuffle(live_, rng);
				const auto count = live_.size() * 3uz / 10uz;
				for (auto i = 0uz; i < count; ++i) {
					table_.release(live_.back().handle);
					live_.pop_back();
				}
				for (auto i = 0uz; i < count; ++i) {
					add();
				}

				std::ranges::shuffle(live_, rng);
				for (auto i = 0uz; i < live_.size() / 10uz; ++i) {
					auto& entry = live_[i];
					const auto uid = entry.handle.uid();
					const auto address = reinterpret_cast<ptr<Actor>>(entry.payload.get());
					const auto there = away_.acquire(address, uid);
					table_.release(entry.handle);
					entry.handle = table_.acquire(address, uid);
					away_.release(there);
				}
			}
		}

		void compact(const ref<Home> out_, const u32 stride_, const std::span<const Live> live_, const ref<Vector<Handle>> keys_) {
			auto order = Vector<u32> {};
			order.reserve(live_.size());
			for (auto i = 0uz; i < live_.size(); ++i) {
				order.push_back(static_cast<u32>(i));
			}
			std::ranges::sort(
				order,
				[&](const u32 a_, const u32 b_) {
					return live_[a_].handle.location().bits < live_[b_].handle.location().bits;
				}
			);

			keys_.resize(live_.size());
			for (const auto index : order) {
				const auto slot = out_.region.allocate(live_[index].handle.uid(), keys_[index]);
				::hg::assertrt(slot != nullptr);
				std::memset(slot, 0, stride_);
			}
		}

		Vector<u32> pick(const u64 live_, const u32 percent_) {
			auto result = Vector<u32> {};
			result.reserve(live_);
			for (u64 i = 0u; i < live_; ++i) {
				result.push_back(static_cast<u32>(i));
			}
			std::ranges::shuffle(result, std::mt19937_64 { seed ^ percent_ });
			result.resize(static_cast<size_t>(live_ * percent_ / 100uLL));
			return result;
		}

		Vector<Handle> keysOf(const std::span<const Handle> live_, const std::span<const u32> pick_) {
			auto result = Vector<Handle> {};
			result.reserve(pick_.size());
			for (const auto index : pick_) {
				result.push_back(live_[index]);
			}
			return result;
		}

		void sortByHandle(const ref<Vector<Handle>> keys_) {
			std::ranges::sort(
				keys_,
				[](const Handle a_, const Handle b_) {
					if (a_.location().bits != b_.location().bits) {
						return a_.location().bits < b_.location().bits;
					}
					return static_cast<u64>(a_.uid()) < static_cast<u64>(b_.uid());
				}
			);
		}

		Orders makeOrders(const ref<const HandleTable> table_, const ref<const Vector<Handle>> subjects_) {
			auto result = Orders {};
			result.handle = subjects_;
			sortByHandle(result.handle);

			auto addressed = Vector<std::pair<std::uintptr_t, Handle>> {};
			addressed.reserve(subjects_.size());
			for (const auto key : subjects_) {
				addressed.push_back({ reinterpret_cast<std::uintptr_t>(table_.resolve(key)), key });
			}
			std::ranges::sort(addressed, {}, &std::pair<std::uintptr_t, Handle>::first);
			result.memory.reserve(addressed.size());
			for (const auto& [address, key] : addressed) {
				result.memory.push_back(key);
			}

			result.random = subjects_;
			std::ranges::shuffle(result.random, std::mt19937_64 { seed });
			return result;
		}

		Checksum checksum(const ref<const HandleTable> table_, const std::span<const Handle> keys_) {
			auto result = Checksum {};
			for (const auto key : keys_) {
				const auto address = table_.resolve(key);
				if (address == nullptr) {
					continue;
				}
				result.addresses += reinterpret_cast<std::uintptr_t>(address);
				result.uids += static_cast<u64>(key.uid());
				++result.count;
			}
			return result;
		}

		double walk(const ref<const HandleTable> table_, const std::span<const Handle> keys_) {
			const auto reps = static_cast<u32>(std::max(1uLL, minRecords / keys_.size()));
			auto timer = Timer {};
			auto acc = u64 { 0u };
			// rep 0 is the warm-up
			for (u32 rep = 0u; rep <= reps; ++rep) {
				if (rep != 0u) {
					timer.begin();
				}
				for (const auto key : keys_) {
					const auto words = reinterpret_cast<ptr<u64>>(table_.resolve(key));
					if (words == nullptr) {
						continue;
					}
					words[0] += 1u;
					words[1] += 3u;
					acc += words[0];
				}
				if (rep != 0u) {
					timer.end();
				}
			}
			sink = acc;
			return timer.per(static_cast<u64>(keys_.size()) * reps);
		}

		double resolveOnly(const ref<const HandleTable> table_, const std::span<const Handle> keys_) {
			const auto reps = static_cast<u32>(std::max(1uLL, minRecords / keys_.size()));
			auto timer = Timer {};
			auto acc = u64 { 0u };
			for (u32 rep = 0u; rep <= reps; ++rep) {
				if (rep != 0u) {
					timer.begin();
				}
				for (const auto key : keys_) {
					acc += reinterpret_cast<std::uintptr_t>(table_.resolve(key));
				}
				if (rep != 0u) {
					timer.end();
				}
			}
			sink = acc;
			return timer.per(static_cast<u64>(keys_.size()) * reps);
		}

		Vector<RecordHeader> headers(const ref<const HandleTable> table_, const std::span<const Handle> keys_, const bool address_) {
			auto result = Vector<RecordHeader> {};
			result.reserve(keys_.size());
			for (const auto key : keys_) {
				auto header = RecordHeader {};
				header.subject = Target { key };
				header.key = address_ ? static_cast<u64>(reinterpret_cast<std::uintptr_t>(table_.resolve(key))) : 0uLL;
				result.push_back(header);
			}
			return result;
		}

		template <typename Less_>
		double sortTime(const std::span<const RecordHeader> input_, Less_ less_) {
			const auto reps = static_cast<u32>(std::max(3uLL, minRecords / input_.size()));
			auto timer = Timer {};
			for (u32 rep = 0u; rep < reps; ++rep) {
				auto copy = Vector<RecordHeader> { input_.begin(), input_.end() };
				timer.begin();
				std::ranges::sort(copy, less_);
				timer.end();
				sink = static_cast<u64>(copy.front().subject.handle.location().bits);
			}
			return timer.per(static_cast<u64>(input_.size()) * reps);
		}

		double addressSortTime(const ref<const HandleTable> table_, const std::span<const Handle> subjects_) {
			// the resolve pass that builds the address keys is part of the cost
			const auto reps = static_cast<u32>(std::max(3uLL, minRecords / subjects_.size()));
			auto timer = Timer {};
			for (u32 rep = 0u; rep < reps; ++rep) {
				timer.begin();
				auto keyed = headers(table_, subjects_, true);
				std::ranges::sort(keyed, byAddress);
				timer.end();
				sink = keyed.front().key;
			}
			return timer.per(static_cast<u64>(subjects_.size()) * reps);
		}

		bool byLocation(const ref<const RecordHeader> a_, const ref<const RecordHeader> b_) {
			const auto ha = a_.subject.handle;
			const auto hb = b_.subject.handle;
			if (ha.location().bits != hb.location().bits) {
				return ha.location().bits < hb.location().bits;
			}
			return static_cast<u64>(ha.uid()) < static_cast<u64>(hb.uid());
		}

		bool byAddress(const ref<const RecordHeader> a_, const ref<const RecordHeader> b_) {
			if (a_.key != b_.key) {
				return a_.key < b_.key;
			}
			return static_cast<u64>(a_.subject.handle.uid()) < static_cast<u64>(b_.subject.handle.uid());
		}

		double median(Vector<double> values_) {
			std::ranges::sort(values_);
			return values_[values_.size() / 2uz];
		}

		void measure(const ptr<const char> name_, const u32 stride_, const u32 percent_, const ref<const HandleTable> table_, const std::span<const Handle> live_) {
			const auto n = live_.size();
			const auto chosen = pick(n, percent_);
			const auto subjects = keysOf(live_, chosen);
			const auto orders = makeOrders(table_, subjects);
			::hg::assertrt(checksum(table_, subjects).count == subjects.size());

			// alternate handle/memory (ABAB...) so drift and thermal state hit both; within-run median
			constexpr auto trials = 5u;
			auto handleTrials = Vector<double> {};
			auto memoryTrials = Vector<double> {};
			for (auto trial = 0u; trial < trials; ++trial) {
				handleTrials.push_back(walk(table_, orders.handle));
				memoryTrials.push_back(walk(table_, orders.memory));
			}
			const auto handle = median(handleTrials);
			const auto memory = median(memoryTrials);
			report(name_, n, stride_, percent_, "handle", handle);
			report(name_, n, stride_, percent_, "memory", memory);
			report(name_, n, stride_, percent_, "random", walk(table_, orders.random));
			report(name_, n, stride_, percent_, "gain(handle-memory)", handle - memory);

			// bucket sort of the subjects in arrival (random) order, 56 byte records
			const auto byLoc = sortTime(headers(table_, subjects, false), byLocation);
			const auto byAddr = addressSortTime(table_, subjects);
			report(name_, n, stride_, percent_, "sort-location", byLoc);
			report(name_, n, stride_, percent_, "sort-resolve+address", byAddr);
			report(name_, n, stride_, percent_, "resolve", resolveOnly(table_, subjects));
			report(name_, n, stride_, percent_, "cost(resolve+address-location)", byAddr - byLoc);
		}

		void measureCompacted(const u32 stride_, const u32 percent_, const ref<const HandleTable> table_, const std::span<const Handle> live_) {
			auto subjects = keysOf(live_, pick(live_.size(), percent_));
			sortByHandle(subjects);
			::hg::assertrt(checksum(table_, subjects).count == subjects.size());
			report("Walk-archetype", live_.size(), stride_, percent_, "handle-after-ordered-compaction", walk(table_, subjects));
		}

		void runArchetype(const u32 n_, const u32 stride_) {
			const auto desc = ClusterDesc { stride_, 64u, 0u };
			auto home = Home { desc };
			auto away = Home { desc };
			auto live = Vector<Live> {};
			populate(home, n_, stride_, live);
			churn(home, away, stride_, live);

			auto handles = Vector<Handle> {};
			handles.reserve(live.size());
			for (const auto& entry : live) {
				handles.push_back(entry.handle);
			}

			for (const auto percent : { 100u, 10u }) {
				measure("Walk-archetype", stride_, percent, home.table, handles);
			}

			// built after the plain walks so the extra region is not alive during them
			auto compacted = Home { desc };
			auto keys = Vector<Handle> {};
			compact(compacted, stride_, live, keys);
			for (const auto percent : { 100u, 10u }) {
				measureCompacted(stride_, percent, compacted.table, keys);
			}
		}

		void runPooled(const u32 n_) {
			const auto domain = DomainGuard {};
			const auto awayDomain = DomainGuard {};
			auto table = HandleTable { domain.id };
			auto away = HandleTable { awayDomain.id };
			auto live = Vector<PooledLive> {};
			churnPooled(table, away, n_, live);

			auto handles = Vector<Handle> {};
			handles.reserve(live.size());
			for (const auto& entry : live) {
				handles.push_back(entry.handle);
			}

			for (const auto percent : { 100u, 10u }) {
				measure("Walk-pooled", static_cast<u32>(sizeof(Payload)), percent, table, handles);
			}
		}
	}
}
