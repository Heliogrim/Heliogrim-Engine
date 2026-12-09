#include "pch.h"

/**/

import std;
import Engine.Common;
import Engine.Logging;
import Engine.Observability;

using namespace hg::engine::obs;
using namespace hg;

namespace hg::test {
	namespace {
		// Real capture path without a scheduler: the gate is opened directly, spans land in the thread's pool ring.
		struct EpochGuard {
			EpochGuard() {
				initObservability(0u, 256u);
				(void)drainAll();
			}

			~EpochGuard() {
				captureEpoch.store(0);
				shutdownObservability();
			}

			static Vector<Record> drainAll() {
				Vector<Record> all {};
				std::array<Record, 256> out {};
				for (auto& ring : rings()) {
					u64 dropped = 0uL;
					const auto n = ring.drain(out, dropped);
					all.insert(all.end(), out.begin(), out.begin() + n);
				}
				return all;
			}
		};
	}

	TEST(Span, GateOffWritesNothing) {
		EpochGuard guard {};
		{
			CoarseSpan<"A"> a {};
			CoarseSpan<"B"> b {};
			CoarseSpan<"C"> c {};
		}
		EXPECT_TRUE(EpochGuard::drainAll().empty());
	}

	TEST(Span, GateOnBalanced) {
		EpochGuard guard {};
		captureEpoch.store(1);
		{
			CoarseSpan<"A"> outer {};
			CoarseSpan<"B"> inner {};
		}
		const auto r = EpochGuard::drainAll();
		ASSERT_EQ(r.size(), 4uz);
		EXPECT_EQ(r[0].kind, RecordKind::eBegin);
		EXPECT_EQ(r[1].kind, RecordKind::eBegin);
		EXPECT_EQ(r[2].kind, RecordKind::eEnd);
		EXPECT_EQ(r[3].kind, RecordKind::eEnd);
		EXPECT_EQ(r[2].id, r[1].id);
		EXPECT_EQ(r[3].id, r[0].id);
		EXPECT_NE(r[0].id, r[1].id);
	}

	TEST(Span, StartMidSpanSkipsEnd) {
		EpochGuard guard {};
		{
			CoarseSpan<"A"> a {};
			captureEpoch.store(1);
		}
		EXPECT_TRUE(EpochGuard::drainAll().empty());
	}

	TEST(Span, StopMidSpanKeepsEnd) {
		EpochGuard guard {};
		captureEpoch.store(1);
		{
			CoarseSpan<"A"> a {};
			captureEpoch.store(0);
		}
		const auto r = EpochGuard::drainAll();
		ASSERT_EQ(r.size(), 2uz);
		EXPECT_EQ(r[0].kind, RecordKind::eBegin);
		EXPECT_EQ(r[1].kind, RecordKind::eEnd);
		EXPECT_EQ(r[0].id, r[1].id);
	}

	TEST(Span, SameNameSameSite) {
		EXPECT_EQ(&DetailSpan<"A">::site, &DetailSpan<"A">::site);
		EXPECT_NE(&DetailSpan<"A">::site, &DetailSpan<"B">::site);
		EXPECT_STREQ(DetailSpan<"A">::site.name, "A");
	}

	TEST(Span, DetailSpanEmptyBelowProfile) {
		if constexpr (traceTier != TraceTier::eFull) {
			EXPECT_TRUE(std::is_empty_v<DetailSpan<"A">>);
			EXPECT_TRUE(std::is_trivially_destructible_v<DetailSpan<"A">>);
			EXPECT_TRUE(std::is_trivially_default_constructible_v<DetailSpan<"A">>);
		} else {
			EXPECT_FALSE(std::is_empty_v<DetailSpan<"A">>);
		}
	}

	TEST(Span, DetailSpanLocalDoesNotWarn) {
		DetailSpan<"X"> span {};
	}

	TEST(Span, EmptyNameNeedsSite) {
		EXPECT_FALSE(std::is_default_constructible_v<CoarseSpan<>>);
		EXPECT_FALSE(std::is_default_constructible_v<DetailSpan<>>);
		EXPECT_TRUE((std::is_constructible_v<CoarseSpan<>, ref<const SpanSite>>));
	}

	TEST(Span, RegisterSiteCutsAtNul) {
		const auto& cut = registerSite(std::string_view { "Nul\0Tail", 8 });
		EXPECT_EQ(&cut, &registerSite("Nul"));
	}

	TEST(Span, CoarseSpanInEveryTier) {
		EXPECT_FALSE(std::is_empty_v<CoarseSpan<"A">>);
	}

	TEST(Span, RegisterSiteStable) {
		const auto& first = registerSite("Runtime.Name");
		const auto& second = registerSite(std::string("Runtime.Name"));
		EXPECT_EQ(&first, &second);
		EXPECT_STREQ(first.name, "Runtime.Name");
		EXPECT_NE(&first, &registerSite("Runtime.Other"));
	}

	TEST(Span, FullArenaFallsBackToUnregistered) {
		// The arena is process-global and never reset: fill it in a child so later tests keep registering.
		EXPECT_EXIT(
			{
				Logger::setup();// the arena-full warning needs the logger
				bool fell = false;
				for (auto i = 0; i < 4096 && not fell; ++i) {
					fell = std::string_view { registerSite(std::format("Fill.Site.{}", i)).name } == "<unregistered>";
				}
				std::exit(fell ? 0 : 1);
			},
			::testing::ExitedWithCode(0),
			""
		);
	}
}
