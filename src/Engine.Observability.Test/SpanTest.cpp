#include "pch.h"

/**/

import std;
import Engine.Common;
import Engine.Observability;

using namespace hg::engine::obs;
using namespace hg;

namespace hg::test {
	namespace {
		struct EpochGuard {
			EpochGuard() {
				stubReset();
			}

			~EpochGuard() {
				captureEpoch.store(0);
				stubReset();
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
		EXPECT_EQ(stubCount.load(), 0u);
	}

	TEST(Span, GateOnBalanced) {
		EpochGuard guard {};
		captureEpoch.store(1);
		{
			CoarseSpan<"A"> outer {};
			CoarseSpan<"B"> inner {};
		}
		ASSERT_EQ(stubCount.load(), 4u);
		EXPECT_TRUE(stubEvents[0].begin);
		EXPECT_TRUE(stubEvents[1].begin);
		EXPECT_FALSE(stubEvents[2].begin);
		EXPECT_FALSE(stubEvents[3].begin);
		EXPECT_EQ(stubEvents[2].id, stubEvents[1].id);
		EXPECT_EQ(stubEvents[3].id, stubEvents[0].id);
		EXPECT_NE(stubEvents[0].id, stubEvents[1].id);
	}

	TEST(Span, StartMidSpanSkipsEnd) {
		EpochGuard guard {};
		{
			CoarseSpan<"A"> a {};
			captureEpoch.store(1);
		}
		EXPECT_EQ(stubCount.load(), 0u);
	}

	TEST(Span, StopMidSpanKeepsEnd) {
		EpochGuard guard {};
		captureEpoch.store(1);
		{
			CoarseSpan<"A"> a {};
			captureEpoch.store(0);
		}
		ASSERT_EQ(stubCount.load(), 2u);
		EXPECT_TRUE(stubEvents[0].begin);
		EXPECT_FALSE(stubEvents[1].begin);
		EXPECT_EQ(stubEvents[0].id, stubEvents[1].id);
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
}
