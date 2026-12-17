#include "pch.h"

/**/

#include "CaptureGuard.hpp"
#include "TempFile.hpp"

import std;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Observability;

using namespace hg::engine::obs;
using namespace hg;

namespace hg::test {
	namespace {
		constinit Gauge<s64> signedGauge { "TraceFile.Signed" };
		constinit Gauge<double> floatGauge { "TraceFile.Float" };

		constexpr ClockInfo testClock { ClockKind::eTsc, 1'000'000'000uLL, 0uLL, 1234uLL };

		Record rec(const u64 time_, const RecordKind kind_, const u64 id_, const u64 payload_, const u32 track_) {
			return Record { time_, id_, payload_, track_, kind_ };
		}

		u64 key(ref<const SpanSite> site_) {
			return std::bit_cast<u64>(&site_);
		}

		TraceWriter openWriter(ref<const TempFile> file_) {
			auto writer = TraceWriter::open(file_.path, testClock);
			EXPECT_TRUE(writer.has_value());
			return std::move(writer).value();
		}
	}

	TEST(TraceFile, RoundTrip) {
		const TempFile file { "roundtrip" };
		const auto& a = registerSite("Test.Outer");
		const auto& b = registerSite("Test.Inner");

		signedGauge.set(-7);
		floatGauge.set(2.5);

		{
			auto writer = openWriter(file);
			/* Two rings, one track nested; ring 1 holds the later half. */
			const Vector<Record> ring0 {
				rec(0uLL, RecordKind::eFrame, 1uLL, 0uLL, 0u),
				rec(100uLL, RecordKind::eBegin, 1uLL, key(a), 5u),
				rec(200uLL, RecordKind::eBegin, 2uLL, key(b), 5u),
				rec(1000uLL, RecordKind::eFrame, 2uLL, 0uLL, 0u),
			};
			const Vector<Record> ring1 {
				rec(300uLL, RecordKind::eEnd, 2uLL, 0uLL, 5u),
				rec(500uLL, RecordKind::eEnd, 1uLL, 0uLL, 5u),
				rec(600uLL, RecordKind::eCounter, signedGauge.id(), static_cast<u64>(-7LL), 0u),
				rec(700uLL, RecordKind::eCounter, floatGauge.id(), std::bit_cast<u64>(2.5), 0u),
				rec(1700uLL, RecordKind::eFrame, 3uLL, 0uLL, 0u),
			};
			writer.writeBlock(0u, ring0, 7uLL);
			writer.writeBlock(1u, ring1);
			writer.finish(2000uLL, 3uLL);
			ASSERT_FALSE(writer.failed());
		}

		const auto read = TraceReader::open(file.path);
		ASSERT_TRUE(read.has_value());
		const auto spans = read->spans();
		ASSERT_EQ(spans.size(), 2uz);
		EXPECT_EQ(spans[0].name, "Test.Outer");
		EXPECT_EQ(spans[0].beginNs, 100uLL);
		EXPECT_EQ(spans[0].endNs, 500uLL);
		EXPECT_EQ(spans[0].activeNs, 400uLL);
		EXPECT_EQ(spans[0].parentIndex, noParent);
		EXPECT_FALSE(spans[0].openAtStop);
		EXPECT_EQ(spans[1].name, "Test.Inner");
		EXPECT_EQ(spans[1].endNs - spans[1].beginNs, 100uLL);
		EXPECT_EQ(spans[1].parentIndex, 0u);

		ASSERT_EQ(read->frameTimesNs().size(), 2uz);
		EXPECT_EQ(read->frameTimesNs()[0], 1000uLL);
		EXPECT_EQ(read->frameTimesNs()[1], 700uLL);
		ASSERT_EQ(read->frameMarksNs().size(), 3uz);
		EXPECT_EQ(read->frameMarksNs()[1] - read->frameMarksNs()[0], 1000uLL);
		EXPECT_EQ(read->frameMarksNs()[2] - read->frameMarksNs()[1], 700uLL);
		EXPECT_EQ(read->dropped(), 7uLL);
		EXPECT_EQ(read->ringlessThreads(), 3uLL);
		EXPECT_EQ(read->clock().startUtcNs, 1234uLL);
		EXPECT_EQ(read->clock().ticksPerSecond, 1'000'000'000uLL);
		EXPECT_EQ(read->trackName(5u), "Fiber 5");

		/* Value types come from the metric list in the file, Record::reserved stays zero. */
		const auto counters = read->counters();
		ASSERT_EQ(counters.size(), 2uz);
		EXPECT_EQ(counters[0].name, "TraceFile.Signed");
		EXPECT_EQ(counters[0].kind, Metric::ValueKind::eSigned);
		EXPECT_EQ(static_cast<s64>(counters[0].bits), -7LL);
		EXPECT_EQ(counters[1].kind, Metric::ValueKind::eFloat);
		EXPECT_EQ(std::bit_cast<double>(counters[1].bits), 2.5);
	}

	TEST(TraceFile, ActiveExcludesSuspended) {
		const TempFile file { "active" };
		const auto& site = registerSite("Test.Parked");
		{
			auto writer = openWriter(file);
			const Vector<Record> records {
				rec(0uLL, RecordKind::eBegin, 1uLL, key(site), 1u),
				rec(10uLL, RecordKind::eSuspend, 0uLL, 0uLL, 1u),
				rec(30uLL, RecordKind::eResume, 0uLL, 1uLL, 1u),
				rec(50uLL, RecordKind::eEnd, 1uLL, 0uLL, 1u),
			};
			writer.writeBlock(0u, records);
			writer.finish(60uLL, 0uLL);
		}
		const auto read = TraceReader::open(file.path);
		ASSERT_TRUE(read.has_value());
		ASSERT_EQ(read->spans().size(), 1uz);
		EXPECT_EQ(read->spans()[0].endNs - read->spans()[0].beginNs, 50uLL);
		EXPECT_EQ(read->spans()[0].activeNs, 30uLL);
	}

	TEST(TraceFile, DoneSuspendEndsTrackWithoutParking) {
		const TempFile file { "suspenddone" };
		{
			auto writer = openWriter(file);
			const Vector<Record> records {
				rec(0uLL, RecordKind::eResume, 0uLL, 0uLL, 1u),
				rec(10uLL, RecordKind::eSuspend, 0uLL, suspendDonePayload, 1u),
				rec(20uLL, RecordKind::eResume, 0uLL, 0uLL, 2u),
				rec(30uLL, RecordKind::eSuspend, 0uLL, 0uLL, 2u),
				rec(40uLL, RecordKind::eResume, 0uLL, 0uLL, 2u),
				rec(50uLL, RecordKind::eInstant, 0uLL, 0uLL, 3u),
			};
			writer.writeBlock(0u, records);
			writer.finish(60uLL, 0uLL);
		}
		const auto read = TraceReader::open(file.path);
		ASSERT_TRUE(read.has_value());
		ASSERT_EQ(read->suspends().size(), 1uz);
		EXPECT_EQ(read->suspends()[0].beginNs, 30uLL);
		EXPECT_EQ(read->suspends()[0].endNs, 40uLL);
	}

	TEST(TraceFile, DoneSuspendDropsSkewedPark) {
		const TempFile file { "suspenddoneskew" };
		const auto& site = registerSite("Test.Pooled");
		{
			auto writer = openWriter(file);
			/* The second Resume sorts before its Suspend; the done Suspend must not leave that park pending. */
			const Vector<Record> records {
				rec(0uLL, RecordKind::eResume, 0uLL, 0uLL, 1u),
				rec(10uLL, RecordKind::eSuspend, 0uLL, 0uLL, 1u),
				rec(20uLL, RecordKind::eResume, 0uLL, 0uLL, 1u),
				rec(30uLL, RecordKind::eSuspend, 0uLL, 0uLL, 1u),
				rec(40uLL, RecordKind::eSuspend, 0uLL, suspendDonePayload, 1u),
				rec(1000uLL, RecordKind::eBegin, 1uLL, key(site), 1u),
				rec(1010uLL, RecordKind::eEnd, 1uLL, 0uLL, 1u),
			};
			writer.writeBlock(0u, records);
			writer.finish(2000uLL, 0uLL);
		}
		const auto read = TraceReader::open(file.path);
		ASSERT_TRUE(read.has_value());
		ASSERT_EQ(read->suspends().size(), 1uz);
		EXPECT_EQ(read->suspends()[0].beginNs, 10uLL);
		EXPECT_EQ(read->suspends()[0].endNs, 20uLL);
		ASSERT_EQ(read->spans().size(), 1uz);
		EXPECT_EQ(read->spans()[0].activeNs, 10uLL);
	}

	TEST(TraceFile, RunsFollowFiberAcrossWorkers) {
		const TempFile file { "runsacross" };
		{
			auto writer = openWriter(file);
			const Vector<Record> ring0 {
				rec(5uLL, RecordKind::eSuspend, 0uLL, 0uLL, 9u),
				rec(10uLL, RecordKind::eResume, 0uLL, 0uLL, 1u),
				rec(20uLL, RecordKind::eSuspend, 0uLL, 0uLL, 1u),
			};
			const Vector<Record> ring1 {
				rec(40uLL, RecordKind::eResume, 0uLL, 1uLL, 1u),
				rec(50uLL, RecordKind::eSuspend, 0uLL, suspendDonePayload, 1u),
				rec(60uLL, RecordKind::eResume, 0uLL, 1uLL, 2u),
			};
			writer.writeBlock(0u, ring0);
			writer.writeBlock(1u, ring1);
			writer.finish(100uLL, 0uLL);
		}
		const auto read = TraceReader::open(file.path);
		ASSERT_TRUE(read.has_value());
		Vector<RunEvent> runs { read->runs().begin(), read->runs().end() };
		std::ranges::sort(runs, {}, &RunEvent::beginNs);
		ASSERT_EQ(runs.size(), 3uz);
		EXPECT_EQ(runs[0].track, 1u);
		EXPECT_EQ(runs[0].worker, 0u);
		EXPECT_EQ(runs[0].beginNs, 10uLL);
		EXPECT_EQ(runs[0].endNs, 20uLL);
		EXPECT_EQ(runs[1].track, 1u);
		EXPECT_EQ(runs[1].worker, 1u);
		EXPECT_EQ(runs[1].beginNs, 40uLL);
		EXPECT_EQ(runs[1].endNs, 50uLL);
		EXPECT_EQ(runs[2].track, 2u);
		EXPECT_EQ(runs[2].worker, 1u);
		EXPECT_EQ(runs[2].beginNs, 60uLL);
		EXPECT_EQ(runs[2].endNs, 100uLL);
	}

	TEST(TraceFile, RunsSurviveResumeBeforeSuspendSkew) {
		const TempFile file { "runsskew" };
		{
			auto writer = openWriter(file);
			/* The next worker's Resume lands before the previous worker's Suspend. */
			const Vector<Record> ring0 {
				rec(10uLL, RecordKind::eResume, 0uLL, 0uLL, 1u),
				rec(30uLL, RecordKind::eSuspend, 0uLL, 0uLL, 1u),
			};
			const Vector<Record> ring1 {
				rec(25uLL, RecordKind::eResume, 0uLL, 1uLL, 1u),
				rec(40uLL, RecordKind::eSuspend, 0uLL, suspendDonePayload, 1u),
			};
			writer.writeBlock(0u, ring0);
			writer.writeBlock(1u, ring1);
			writer.finish(100uLL, 0uLL);
		}
		const auto read = TraceReader::open(file.path);
		ASSERT_TRUE(read.has_value());
		Vector<RunEvent> runs { read->runs().begin(), read->runs().end() };
		std::ranges::sort(runs, {}, &RunEvent::beginNs);
		ASSERT_EQ(runs.size(), 2uz);
		EXPECT_EQ(runs[0].worker, 0u);
		EXPECT_EQ(runs[0].beginNs, 10uLL);
		EXPECT_EQ(runs[0].endNs, 30uLL);
		EXPECT_EQ(runs[1].worker, 1u);
		EXPECT_EQ(runs[1].beginNs, 25uLL);
		EXPECT_EQ(runs[1].endNs, 40uLL);
	}

	TEST(TraceFile, RunsIgnoreForeignSuspendAndCloseOnLostSuspend) {
		const TempFile file { "runsforeign" };
		{
			auto writer = openWriter(file);
			const Vector<Record> ring0 {
				rec(10uLL, RecordKind::eResume, 0uLL, 0uLL, 1u),
				rec(15uLL, RecordKind::eSuspend, 0uLL, 0uLL, 2u),
				rec(30uLL, RecordKind::eResume, 0uLL, 0uLL, 3u),
				rec(40uLL, RecordKind::eSuspend, 0uLL, 0uLL, 3u),
			};
			writer.writeBlock(0u, ring0);
			writer.finish(100uLL, 0uLL);
		}
		const auto read = TraceReader::open(file.path);
		ASSERT_TRUE(read.has_value());
		ASSERT_EQ(read->runs().size(), 2uz);
		EXPECT_EQ(read->runs()[0].track, 1u);
		EXPECT_EQ(read->runs()[0].worker, 0u);
		EXPECT_EQ(read->runs()[0].beginNs, 10uLL);
		EXPECT_EQ(read->runs()[0].endNs, 30uLL);
		EXPECT_EQ(read->runs()[1].track, 3u);
		EXPECT_EQ(read->runs()[1].worker, 0u);
		EXPECT_EQ(read->runs()[1].beginNs, 30uLL);
		EXPECT_EQ(read->runs()[1].endNs, 40uLL);
	}

	TEST(TraceFile, BeginAndEndCloseLostResume) {
		const TempFile file { "lostresume" };
		const auto& site = registerSite("Test.Skew");
		{
			auto writer = openWriter(file);
			const Vector<Record> records {
				rec(0uLL, RecordKind::eBegin, 1uLL, key(site), 1u),
				rec(10uLL, RecordKind::eSuspend, 0uLL, 0uLL, 1u),
				rec(20uLL, RecordKind::eBegin, 2uLL, key(site), 1u),
				rec(30uLL, RecordKind::eEnd, 2uLL, 0uLL, 1u),
				rec(40uLL, RecordKind::eEnd, 1uLL, 0uLL, 1u),
			};
			writer.writeBlock(0u, records);
			writer.finish(50uLL, 0uLL);
		}
		const auto read = TraceReader::open(file.path);
		ASSERT_TRUE(read.has_value());
		ASSERT_EQ(read->suspends().size(), 1uz);
		EXPECT_EQ(read->suspends()[0].beginNs, 10uLL);
		EXPECT_EQ(read->suspends()[0].endNs, 20uLL);
		ASSERT_EQ(read->spans().size(), 2uz);
		EXPECT_EQ(read->spans()[0].activeNs, 30uLL);
		EXPECT_EQ(read->spans()[1].activeNs, 10uLL);
	}

	TEST(TraceFile, CaptureEdgesAccepted) {
		const TempFile file { "edges" };
		const auto& site = registerSite("Test.Open");
		{
			auto writer = openWriter(file);
			const Vector<Record> records {
				rec(5uLL, RecordKind::eResume, 0uLL, 0uLL, 1u),
				rec(8uLL, RecordKind::eEnd, 9uLL, 0uLL, 1u),
				rec(10uLL, RecordKind::eBegin, 1uLL, key(site), 1u),
				rec(20uLL, RecordKind::eSuspend, 0uLL, 0uLL, 1u),
			};
			writer.writeBlock(0u, records);
			writer.finish(100uLL, 0uLL);
		}
		const auto read = TraceReader::open(file.path);
		ASSERT_TRUE(read.has_value());
		ASSERT_EQ(read->spans().size(), 1uz);
		EXPECT_TRUE(read->spans()[0].openAtStop);
		EXPECT_EQ(read->spans()[0].endNs, 100uLL);
		EXPECT_EQ(read->spans()[0].activeNs, 10uLL);
	}

	TEST(TraceFile, TruncatedFileReadsWholeChunks) {
		const TempFile file { "truncated" };
		const auto& site = registerSite("Test.Cut");
		std::uintmax_t afterFirst = 0uz;
		{
			auto writer = openWriter(file);
			const Vector<Record> first {
				rec(0uLL, RecordKind::eBegin, 1uLL, key(site), 1u),
				rec(10uLL, RecordKind::eEnd, 1uLL, 0uLL, 1u),
			};
			const Vector<Record> second {
				rec(20uLL, RecordKind::eBegin, 2uLL, key(site), 1u),
				rec(30uLL, RecordKind::eEnd, 2uLL, 0uLL, 1u),
			};
			writer.writeBlock(0u, first);
			afterFirst = std::filesystem::file_size(file.path);
			writer.writeBlock(0u, second);
			writer.finish(40uLL, 0uLL);
		}
		/* Cut in the middle of the second Records chunk. */
		std::filesystem::resize_file(file.path, afterFirst + 20uz);

		const auto read = TraceReader::open(file.path);
		ASSERT_TRUE(read.has_value());
		ASSERT_EQ(read->spans().size(), 1uz);
		EXPECT_EQ(read->spans()[0].id, 1uLL);
		EXPECT_FALSE(read->spans()[0].openAtStop);
	}

	TEST(TraceFile, UnknownChunkSkipped) {
		const TempFile file { "unknown" };
		const auto& site = registerSite("Test.Known");
		{
			auto writer = openWriter(file);
			writer.writeChunk(0x7777u, "payload of a future chunk");
			const Vector<Record> records {
				rec(0uLL, RecordKind::eBegin, 1uLL, key(site), 1u),
				rec(10uLL, RecordKind::eEnd, 1uLL, 0uLL, 1u),
			};
			writer.writeBlock(0u, records);
			writer.writeChunk(0x7778u, "");
			writer.finish(20uLL, 0uLL);
		}
		const auto read = TraceReader::open(file.path);
		ASSERT_TRUE(read.has_value());
		ASSERT_EQ(read->spans().size(), 1uz);
		EXPECT_EQ(read->spans()[0].name, "Test.Known");
	}

	namespace {
		/* Writes a one-counter trace, lets the caller patch the raw bytes, and reads it back. */
		template <typename Fn>
		auto readPatched(const std::string_view name_, Fn&& patch_) {
			const TempFile file { name_ };
			{
				auto writer = openWriter(file);
				const Vector<Record> records {
					rec(0uLL, RecordKind::eCounter, signedGauge.id(), 1uLL, 0u),
				};
				writer.writeBlock(0u, records);
				writer.finish(10uLL, 0uLL);
			}
			auto bytes = file.bytes();
			patch_(bytes);
			{
				std::ofstream out { file.path, std::ios::binary | std::ios::trunc };
				out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
			}
			return TraceReader::open(file.path);
		}
	}

	TEST(TraceFile, ZeroVersionRejected) {
		const auto read = readPatched("zero_version", [](String& b_) { b_[4] = '\0'; b_[5] = '\0'; });
		ASSERT_FALSE(read.has_value());
		EXPECT_EQ(engine::diag::formatCode(read.error().code()->code), "OBS0005");
	}

	TEST(TraceFile, NewerVersionRejectedAsTraceNewer) {
		const auto read = readPatched("newer_version", [](String& b_) { b_[4] = '\x02'; b_[5] = '\x00'; });
		ASSERT_FALSE(read.has_value());
		EXPECT_EQ(engine::diag::formatCode(read.error().code()->code), "OBS0006");
	}

	TEST(TraceFile, ImplausibleTickRateRejected) {
		const auto read = readPatched("huge_tick_rate", [](String& b_) { b_[15] = ''; });
		ASSERT_FALSE(read.has_value());
		EXPECT_EQ(engine::diag::formatCode(read.error().code()->code), "OBS0005");
	}

	TEST(TraceFile, UnknownClockKindRejected) {
		const auto read = readPatched("bad_clock", [](String& b_) { b_[6] = '\x7f'; });
		ASSERT_FALSE(read.has_value());
		EXPECT_EQ(engine::diag::formatCode(read.error().code()->code), "OBS0005");
	}

	TEST(TraceFile, UnknownCounterValueKindRejected) {
		const auto read = readPatched("bad_counter", [](String& b_) {
			/* kind byte sits before the u16 length of the counter name */
			const auto at = b_.find("TraceFile.Signed");
			ASSERT_NE(at, String::npos);
			b_[at - 3uz] = '\x7f';
		});
		ASSERT_FALSE(read.has_value());
		EXPECT_EQ(engine::diag::formatCode(read.error().code()->code), "OBS0005");
	}

	TEST(TraceFile, NotATraceIsDiagnostic) {
		const TempFile file { "garbage" };
		{
			std::ofstream out { file.path, std::ios::binary };
			out << "this is not a trace";
		}
		const auto read = TraceReader::open(file.path);
		ASSERT_FALSE(read.has_value());
		EXPECT_EQ(engine::diag::formatCode(read.error().code()->code), "OBS0005");
	}

	TEST(TraceFile, NoAbsolutePathsInFile) {
		const TempFile file { "paths" };
		const auto& site = registerSite("Test.Paths");
		{
			auto writer = openWriter(file);
			const Vector<Record> records {
				rec(0uLL, RecordKind::eBegin, 1uLL, key(site), 1u),
				rec(10uLL, RecordKind::eEnd, 1uLL, 0uLL, 1u),
			};
			writer.writeBlock(0u, records);
			writer.finish(20uLL, 0uLL);
		}
		const auto bytes = file.bytes();
		ASSERT_FALSE(bytes.empty());
		EXPECT_EQ(bytes.find(file.path.string()), String::npos);
		EXPECT_EQ(bytes.find(file.path.parent_path().string()), String::npos);
		EXPECT_EQ(bytes.find(":\\"), String::npos);
		EXPECT_EQ(bytes.find(":/"), String::npos);
		/* The site's address is an opaque key; its bytes must not appear as a file-visible name. */
		EXPECT_EQ(bytes.find("hg_obs_"), String::npos);
	}

	TEST(TraceFile, DrainOnceWritesRings) {
		const TempFile file { "drain" };
		const CaptureGuard guard { 0u };
		ASSERT_TRUE(startCapture().has_value());
		const auto clock = captureClock();
		{
			CoarseSpan<"Test.Drained"> span {};
		}
		std::ignore = stopCapture();

		{
			auto writer = openWriter(file);
			writer.drainOnce();
			writer.finish(clock.startTicks + clock.ticksPerSecond, ringlessThreads());
		}
		const auto read = TraceReader::open(file.path);
		ASSERT_TRUE(read.has_value());
		ASSERT_EQ(read->spans().size(), 1uz);
		EXPECT_EQ(read->spans()[0].name, "Test.Drained");
		EXPECT_FALSE(read->spans()[0].openAtStop);
	}

	TEST(TraceFile, StopCaptureDrainsToFileAndNeverOverlapsFrameDrains) {
		const TempFile file { "stop" };
		const CaptureGuard guard { 0u };
		ASSERT_TRUE(startCapture(CaptureOptions { .sampleEveryFrames = 0u, .file = file.path }).has_value());
		std::atomic<bool> spin { true };
		std::thread drainer { [&] {
			while (spin.load()) {
				drainFrame();
			}
		} };
		{
			CoarseSpan<"Test.StopDrained"> span {};
		}
		drainFrame();
		const auto stopped = stopCapture();
		spin.store(false);
		drainer.join();
		ASSERT_TRUE(stopped.has_value());

		const auto read = TraceReader::open(file.path);
		ASSERT_TRUE(read.has_value());
		ASSERT_EQ(read->spans().size(), 1uz);
		EXPECT_EQ(read->spans()[0].name, "Test.StopDrained");
		/* After stop a frame drain is a no-op and a second stop succeeds. */
		drainFrame();
		EXPECT_TRUE(stopCapture().has_value());
	}

	TEST(TraceFile, UnwritableFileFailsStartWithOBS0007) {
		const CaptureGuard guard { 0u };
		const auto bad = std::filesystem::temp_directory_path() / "hg_obs_no_such_dir" / "x.hgtrace";
		const auto started = startCapture(CaptureOptions { .sampleEveryFrames = 0u, .file = bad });
		ASSERT_FALSE(started.has_value());
		EXPECT_EQ(started.error().code()->code.number, 7);
	}
}
