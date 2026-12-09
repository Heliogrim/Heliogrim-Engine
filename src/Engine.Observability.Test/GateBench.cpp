#include "pch.h"

/**/

#include "CaptureGuard.hpp"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

import std;
import Engine.Common;
import Engine.Observability;

using namespace hg::engine::obs;
using namespace hg;

/* The test tier is wired by the HELIOGRIM_TRACE_TIER cache variable; RelWithDebInfo needs -DHELIOGRIM_TRACE_TIER=Full. */
static_assert(traceTier == TraceTier::eFull, "Observability tests need the Full tier");

namespace hg::test {
	namespace {
		[[gnu::noinline]] void work(ref<u64> sink_, const u64 i_) noexcept {
			sink_ += i_ * 0x9E3779B97F4A7C15uLL;
		}

		[[gnu::noinline]] void bodyBaseline(const u64 n_, ref<u64> sink_) {
			for (u64 i = 0; i < n_; ++i) {
				work(sink_, i);
			}
		}

		[[gnu::noinline]] void bodySpan(const u64 n_, ref<u64> sink_) {
			for (u64 i = 0; i < n_; ++i) {
				const CoarseSpan<"Bench.Span"> span {};
				work(sink_, i);
			}
		}

		double nsPerOp(void (*body_)(u64, ref<u64>), const u64 n_) {
			u64 sink = 0uLL;
			const auto t0 = std::chrono::steady_clock::now();
			body_(n_, sink);
			const auto t1 = std::chrono::steady_clock::now();
			if (sink == 42uLL) {
				std::puts("");
			}
			return std::chrono::duration<double, std::nano>(t1 - t0).count() / static_cast<double>(n_);
		}

		/* Median of 9 after a warm-up. */
		double median(void (*body_)(u64, ref<u64>), const u64 n_) {
			std::ignore = nsPerOp(body_, n_ / 10uLL);
			std::array<double, 9> v {};
			for (auto& x : v) {
				x = nsPerOp(body_, n_);
			}
			std::ranges::sort(v);
			return v[4];
		}
	}

	TEST(GateBench, GateBenchWithinBudget) {
#if not defined(NDEBUG)
		GTEST_SKIP() << "gate timings are only meaningful in RelWithDebInfo or Profile builds";
#else
		constexpr u64 n = 50'000'000uLL;
#if defined(_WIN32)
		SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
#endif
		const CaptureGuard guard { 0u };

		const auto base = median(bodyBaseline, n);
		const auto off = median(bodySpan, n) - base;

		ASSERT_TRUE(startCapture(CaptureOptions { .sampleEveryFrames = 0u }).has_value());
		const auto on = median(bodySpan, n) - base;
		std::ignore = stopCapture();

		std::println("GateBench tier {} baseline {:.3f} ns, gate off +{:.3f} ns, gate on +{:.3f} ns per span", static_cast<int>(traceTier), base, off, on);
		EXPECT_LE(off, 1.0);
		EXPECT_LE(on, 30.0);
#endif
	}
}
