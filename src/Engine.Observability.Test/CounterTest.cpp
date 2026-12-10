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
		constinit Counter<u64> drawCalls { "Test.DrawCalls" };
		constinit Gauge<s64> residentBytes { "Test.Resident" };
	}

	TEST(Counter, SampledAtFrame) {
		const CaptureGuard guard { 0u };
		ASSERT_TRUE(startCapture().has_value());

		/* Static counters accumulate across repeats. */
		const auto before = drawCalls.value();
		drawCalls.add(1uLL);
		drawCalls.add(2uLL);
		residentBytes.set(-7);
		EXPECT_EQ(drawCalls.value(), before + 3uLL);

		markFrame(41uLL);
		std::ignore = stopCapture();

		u32 frames = 0u, counters = 0u, gauges = 0u;
		for (const auto& [ring, record] : CaptureGuard::drain()) {
			if (record.kind == RecordKind::eFrame) {
				EXPECT_EQ(record.id, 41uLL);
				++frames;
			} else if (record.kind == RecordKind::eCounter && record.id == drawCalls.id()) {
				EXPECT_EQ(record.payload, before + 3uLL);
				++counters;
			} else if (record.kind == RecordKind::eCounter && record.id == residentBytes.id()) {
				EXPECT_EQ(static_cast<s64>(record.payload), -7);
				++gauges;
			}
		}
		EXPECT_EQ(frames, 1u);
		EXPECT_EQ(counters, 1u);
		EXPECT_EQ(gauges, 1u);
	}

	TEST(Counter, NoRecordsWithoutCapture) {
		const CaptureGuard guard { 0u };
		drawCalls.add(1uLL);
		markFrame(1uLL);
		EXPECT_TRUE(CaptureGuard::drain().empty());
	}

	/* The N-th-frame gate is a runtime option, so this runs in every tier (Labeled only changes its default). */
	TEST(Counter, LabeledSamplesOneInN) {
		const CaptureGuard guard { 0u };
		ASSERT_TRUE(startCapture({ .sampleEveryFrames = 4u }).has_value());

		for (u64 frame = 0uLL; frame < 12uLL; ++frame) {
			markFrame(frame);
			CoarseSpan<"Sampled"> span {};
		}
		std::ignore = stopCapture();
		EXPECT_EQ(captureEpoch.load(), 0u);

		u32 begins = 0u, frames = 0u;
		for (const auto& [ring, record] : CaptureGuard::drain()) {
			begins += record.kind == RecordKind::eBegin;
			frames += record.kind == RecordKind::eFrame;
		}
		EXPECT_EQ(begins, 3u);
		EXPECT_EQ(frames, 12u);
	}

	/* The marker thread runs across every stop/start, so some of its calls carry the previous capture's N. */
	TEST(Counter, StaleSampledFrameDoesNotCloseNextGate) {
		const CaptureGuard guard { 0u };
		std::atomic<bool> stop { false };
		std::jthread marker { [&] {
			for (u64 frame = 0uLL; not stop.load(); ++frame) {
				markFrame(frame);
			}
		} };

		constexpr u32 rounds = 200u;
		u32 gateClosed = 0u;
		for (auto i = 0u; i < rounds; ++i) {
			ASSERT_TRUE(startCapture({ .sampleEveryFrames = 4u }).has_value());
			std::ignore = stopCapture();
			ASSERT_TRUE(startCapture({ .sampleEveryFrames = 0u }).has_value());
			gateClosed += captureEpoch.load() == 0u;
			{
				CoarseSpan<"After"> span {};
			}
			std::ignore = stopCapture();
		}
		stop.store(true);
		marker.join();
		EXPECT_EQ(gateClosed, 0u);

		u32 begins = 0u;
		for (const auto& [ring, record] : CaptureGuard::drain()) {
			begins += record.kind == RecordKind::eBegin;
		}
		EXPECT_EQ(begins, rounds);
	}
}
