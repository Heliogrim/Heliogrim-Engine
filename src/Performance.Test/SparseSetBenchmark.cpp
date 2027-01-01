#include "pch.h"

/**/

#include <cstdio>

import Engine.ACS;
import Engine.ACS.Reactor;
import Engine.Common;
import std;

using namespace hg::engine::acs;
using namespace hg;

/**
 * Sparse set lookup benchmarks; DISABLED by default, run with
 *	`--gtest_also_run_disabled_tests --gtest_filter=SparseSetBenchmark.*`
 * Only meaningful on an optimized build.
 */
namespace Performance {
	namespace {
		constexpr auto benchDomain = DomainId { 3u };
		constexpr u32 minProbes = 4'000'000u;

		volatile u64 sink = 0u;

		void report(ptr<const char> name_, double nanos_);

		void reportSized(ptr<const char> name_, u32 size_, double nanos_);

		[[nodiscard]] Handle key(u32 slot_, u64 uid_);

		[[nodiscard]] Vector<Handle> evenMembers(u32 size_);

		[[nodiscard]] Vector<Handle> members(u32 size_);

		[[nodiscard]] Vector<Handle> shuffled(Vector<Handle> keys_);

		[[nodiscard]] SparseSet filled(ref<const Vector<Handle>> keys_);

		[[nodiscard]] Vector<Handle> spreadKeys();

		/* Deduced return type: defined ahead of its first use rather than at the file end. */
		[[nodiscard]] auto containsFn(const ref<const SparseSet> set_) {
			return [&set_](const Vector<Handle>& ks_) {
				auto acc = u64 { 0u };
				for (const auto& k : ks_) {
					acc += set_.contains(k) ? 1u : 0u;
				}
				return acc;
			};
		}

		/** Like perProbe, but sweeps a buffer larger than the LLC before every (timed) pass, outside the timer. */
		template <typename Fn_>
		[[nodiscard]] double perProbeCold(const ref<const Vector<Handle>> keys_, Fn_&& fn_) {
			constexpr u32 passes = 100u;
			auto flush = Vector<u64>(16'777'216uLL, 1uLL); // 128 MiB
			auto acc = u64 { 0u };
			auto nanos = u64 { 0u };
			for (u32 p = 0u; p < passes; ++p) {
				for (auto& v : flush) {
					v += p;
				}
				acc += flush[p];
				const auto start = std::chrono::steady_clock::now();
				acc += fn_(keys_);
				nanos += static_cast<u64>(
					std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count()
				);
			}
			sink = sink + acc;
			return static_cast<double>(nanos) / (static_cast<double>(passes) * static_cast<double>(keys_.size()));
		}

		/** Runs `fn_(keys_)` (returns a u64 accumulator) enough passes for >= minProbes probes, returns ns per probe. */
		template <typename Fn_>
		[[nodiscard]] double perProbe(const ref<const Vector<Handle>> keys_, Fn_&& fn_) {
			const auto passes = std::max(1u, minProbes / static_cast<u32>(keys_.size()));
			sink = sink + fn_(keys_);
			const auto start = std::chrono::steady_clock::now();
			auto acc = u64 { 0u };
			for (u32 p = 0u; p < passes; ++p) {
				acc += fn_(keys_);
			}
			const auto took = std::chrono::steady_clock::now() - start;
			sink = sink + acc;
			return static_cast<double>(std::chrono::duration_cast<std::chrono::nanoseconds>(took).count()) /
				(static_cast<double>(passes) * static_cast<double>(keys_.size()));
		}

		constexpr std::array<u32, 3> sizes { 1'000u, 100'000u, 1'000'000u };
		// the even layout needs slot 2*(n-1) <= slotMask, so its large size is 500'000
		constexpr std::array<u32, 3> evenSizes { 1'000u, 100'000u, 500'000u };

		template <typename Make_>
		void containsCase(const ptr<const char> name_, Make_&& make_, const bool even_ = false) {
			for (const auto size : even_ ? evenSizes : sizes) {
				const auto base = even_ ? evenMembers(size) : members(size);
				const auto set = filled(base);
				const auto probes = make_(base);
				reportSized(
					name_,
					size,
					perProbe(
						probes,
						[&](const Vector<Handle>& ks_) {
							auto acc = u64 { 0u };
							for (const auto& k : ks_) {
								acc += set.contains(k) ? 1u : 0u;
							}
							return acc;
						}
					)
				);
			}
		}
	}

	TEST(SparseSetBenchmark, DISABLED_ContainsHitSequential) {
		containsCase("contains hit sequential", [](const Vector<Handle>& b_) { return b_; });
	}

	TEST(SparseSetBenchmark, DISABLED_ContainsHitRandom) {
		containsCase("contains hit random", [](const Vector<Handle>& b_) { return shuffled(b_); });
	}

	TEST(SparseSetBenchmark, DISABLED_ContainsMiss) {
		// members on even slots, probes on the odd slots between them
		containsCase(
			"contains miss (absent slot) random",
			[](const Vector<Handle>& b_) {
				auto out = Vector<Handle> {};
				for (const auto& h : b_) {
					out.push_back(key(static_cast<u32>(h.slot()) + 1u, static_cast<u64>(h.uid())));
				}
				return shuffled(std::move(out));
			},
			true
		);
	}

	TEST(SparseSetBenchmark, DISABLED_ContainsMissStale) {
		containsCase(
			"contains miss (stale uid) random",
			[](const Vector<Handle>& b_) {
				auto out = Vector<Handle> {};
				for (const auto& h : b_) {
					out.push_back(key(static_cast<u32>(h.slot()), static_cast<u64>(h.uid()) + 10'000'000uLL));
				}
				return shuffled(std::move(out));
			}
		);
	}

	TEST(SparseSetBenchmark, DISABLED_ContainsPageSpreadWarm) {
		const auto keys = spreadKeys();
		const auto set = filled(keys);
		reportSized("contains page-spread (256 pages, warm cache)", 10'000u, perProbe(shuffled(keys), containsFn(set)));
	}

	TEST(SparseSetBenchmark, DISABLED_ContainsColdPages) {
		const auto keys = spreadKeys();
		const auto set = filled(keys);
		reportSized("contains cold (256 pages, LLC swept)", 10'000u, perProbeCold(shuffled(keys), containsFn(set)));
	}

	TEST(SparseSetBenchmark, DISABLED_InsertErase) {
		for (const auto size : sizes) {
			const auto keys = shuffled(members(size));
			auto set = SparseSet { benchDomain };
			const auto passes = std::max(1u, minProbes / (2u * size));
			// untimed warm-up pass: page allocation and dense growth
			for (const auto& k : keys) {
				(void)set.insert(k);
			}
			for (const auto& k : keys) {
				(void)set.erase(k);
			}
			const auto start = std::chrono::steady_clock::now();
			for (u32 p = 0u; p < passes; ++p) {
				for (const auto& k : keys) {
					(void)set.insert(k);
				}
				for (const auto& k : keys) {
					(void)set.erase(k);
				}
			}
			const auto took = std::chrono::steady_clock::now() - start;
			sink = sink + set.size();
			reportSized(
				"insert + erase (per op, random order)",
				size,
				static_cast<double>(std::chrono::duration_cast<std::chrono::nanoseconds>(took).count()) /
				(static_cast<double>(passes) * 2.0 * size)
			);
		}
	}

	TEST(SparseSetBenchmark, DISABLED_IterateDense) {
		for (const auto size : sizes) {
			const auto set = filled(members(size));
			const auto passes = std::max(1u, minProbes / size);
			const auto start = std::chrono::steady_clock::now();
			auto acc = u64 { 0u };
			for (u32 p = 0u; p < passes; ++p) {
				for (const auto& h : set.dense()) {
					acc += static_cast<u64>(h.slot());
				}
			}
			const auto took = std::chrono::steady_clock::now() - start;
			sink = sink + acc;
			reportSized(
				"iterate dense (per element)",
				size,
				static_cast<double>(std::chrono::duration_cast<std::chrono::nanoseconds>(took).count()) /
				(static_cast<double>(passes) * size)
			);
		}
	}

	TEST(SparseSetBenchmark, DISABLED_Merge) {
		constexpr u32 ops = 100'000u;
		constexpr u16 shards = 8u;
		constexpr u32 rounds = 20u;
		const auto keys = members(ops);
		auto deferred = DeferredSparseSet { benchDomain, shards };

		auto nanos = u64 { 0u };
		auto order = u32 { 0u };
		for (u32 round = 0u; round < rounds; ++round) {
			// even rounds insert all, odd rounds erase all; both are merged
			const auto insert = (round % 2u) == 0u;
			for (u16 s = 0u; s < shards; ++s) {
				auto writer = deferred.claim(s);
				for (u32 i = s; i < ops; i += shards) {
					writer.push(SetOp { keys[i], order++, insert });
				}
			}
			const auto start = std::chrono::steady_clock::now();
			sink = sink + deferred.merge();
			nanos += static_cast<u64>(
				std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count()
			);
		}
		reportSized("merge (per op, 8 shards)", ops, static_cast<double>(nanos) / (static_cast<double>(rounds) * ops));
	}

	TEST(SparseSetBenchmark, DISABLED_BaselineHandleTableResolve) {
		for (const auto size : sizes) {
			auto table = HandleTable { benchDomain };
			auto keys = Vector<Handle> {};
			keys.reserve(size);
			for (u32 i = 0u; i < size; ++i) {
				keys.push_back(table.acquire(reinterpret_cast<ptr<Actor>>(static_cast<std::uintptr_t>(0x1000u + i * alignof(Actor))) /* never dereferenced */, Uid { i + 1uLL }));
			}
			const auto rnd = shuffled(keys);
			const auto run = [&](const Vector<Handle>& ks_) {
				auto acc = u64 { 0u };
				for (const auto& k : ks_) {
					acc += table.resolve(k) != nullptr ? 1u : 0u;
				}
				return acc;
			};
			reportSized("HandleTable resolve hit sequential", size, perProbe(keys, run));
			reportSized("HandleTable resolve hit random", size, perProbe(rnd, run));
		}
	}

	/**/

	namespace {
		void report(const ptr<const char> name_, const double nanos_) {
			std::printf("[ BENCH    ] %-48s %10.1f ns/op\n", name_, nanos_);
		}

		void reportSized(const ptr<const char> name_, const u32 size_, const double nanos_) {
			auto label = std::array<char, 96> {};
			std::snprintf(label.data(), label.size(), "%s n=%u", name_, size_);
			report(label.data(), nanos_);
		}

		[[nodiscard]] Handle key(const u32 slot_, const u64 uid_) {
			return Handle::make(Uid { uid_ }, Location::make(benchDomain, SlotIndex { slot_ }));
		}

		/** Members on the even slots 0, 2, ..: odd slots are empty positions on allocated pages, without wrap. */
		[[nodiscard]] Vector<Handle> evenMembers(const u32 size_) {
			::hg::assertrt(2u * size_ <= Location::slotMask);
			auto result = Vector<Handle> {};
			result.reserve(size_);
			for (u32 i = 0u; i < size_; ++i) {
				result.push_back(key(2u * i, i + 1uLL));
			}
			return result;
		}

		/** Members are slots 0..size_-1 with uid slot+1. */
		[[nodiscard]] Vector<Handle> members(const u32 size_) {
			auto result = Vector<Handle> {};
			result.reserve(size_);
			for (u32 i = 0u; i < size_; ++i) {
				result.push_back(key(i, i + 1uLL));
			}
			return result;
		}

		[[nodiscard]] Vector<Handle> shuffled(Vector<Handle> keys_) {
			auto rng = std::mt19937_64 { 0x5eed };
			std::ranges::shuffle(keys_, rng);
			return keys_;
		}

		[[nodiscard]] SparseSet filled(const ref<const Vector<Handle>> keys_) {
			auto set = SparseSet { benchDomain };
			for (const auto& k : keys_) {
				::hg::assertrt(set.insert(k));
			}
			return set;
		}

		[[nodiscard]] Vector<Handle> spreadKeys() {
			constexpr u32 count = 10'000u;
			constexpr u32 stride = (Location::slotMask - 1u) / count;
			auto keys = Vector<Handle> {};
			for (u32 i = 0u; i < count; ++i) {
				keys.push_back(key(i * stride, i + 1uLL));
			}
			return keys;
		}
	}
}
