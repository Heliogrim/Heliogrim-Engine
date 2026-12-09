#include "pch.h"

/**/

#include "CaptureGuard.hpp"

import std;
import Engine.Common;
import Engine.Observability;

using namespace hg::engine::obs;
using namespace hg;

namespace hg::test {
	namespace {
		struct FakeSink final : LabelSink {
			u32 begins = 0u;
			u32 ends = 0u;
			ptr<const char> lastName = nullptr;

			void beginLabel(ref<const SpanSite> site_) noexcept override {
				++begins;
				lastName = site_.name;
			}

			void endLabel() noexcept override {
				++ends;
			}
		};

		constexpr u32 expected = traceTier == TraceTier::eCoarse ? 0u : 1u;
	}

	TEST(Label, LabelEmittedWithGateOff) {
		captureEpoch.store(0);
		FakeSink sink {};
		static const SpanSite site { "pass" };
		{
			LabeledSpan span { site, sink };
			EXPECT_EQ(sink.ends, 0u);
		}
		// Labels ignore the capture gate; Coarse compiles them out.
		EXPECT_EQ(sink.begins, expected);
		EXPECT_EQ(sink.ends, expected);
		if constexpr (expected != 0u) {
			EXPECT_STREQ(sink.lastName, "pass");
		}
	}

	TEST(Label, NullSinkIsNoop) {
		// With a null sink only the coarse span remains: same records as a live sink, and the sink is never called.
		const auto countRecords = [](const ptr<LabelSink> sink_) {
			const CaptureGuard guard { 0u };
			static const SpanSite site { "pass" };
			EXPECT_TRUE(startCapture().has_value());
			{ LabeledSpan span { site, sink_ }; }
			static_cast<void>(stopCapture());
			return CaptureGuard::drain().size();
		};
		FakeSink live {};
		FakeSink idle {};
		const auto withSink = countRecords(&live);
		EXPECT_EQ(countRecords(nullptr), withSink);
		EXPECT_EQ(idle.begins, 0u);
		EXPECT_EQ(idle.ends, 0u);
	}
}
