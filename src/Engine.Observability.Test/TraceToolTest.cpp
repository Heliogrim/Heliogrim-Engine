#include "pch.h"

/**/

#include "TempFile.hpp"

import std;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Observability;
import Engine.Observability.Tool;

using namespace hg::engine::obs::tool;
using namespace hg::engine::obs;
using namespace hg;

namespace hg::test {
	namespace {
		constexpr ClockInfo testClock { ClockKind::eTsc, 1'000'000'000uLL, 0uLL, 0uLL };

		Record rec(const u64 time_, const RecordKind kind_, const u64 id_, const u64 payload_, const u32 track_) {
			return Record { time_, id_, payload_, track_, kind_ };
		}

		u64 key(ref<const SpanSite> site_) {
			return std::bit_cast<u64>(&site_);
		}

		std::size_t count(const std::string_view haystack_, const std::string_view needle_) {
			auto n = 0uz;
			for (auto at = haystack_.find(needle_); at != std::string_view::npos; at = haystack_.find(needle_, at + 1uz)) {
				++n;
			}
			return n;
		}

		String convert(ref<const TempFile> file_, const Vector<Record>& records_) {
			{
				auto writer = TraceWriter::open(file_.path, testClock);
				EXPECT_TRUE(writer.has_value());
				writer->writeBlock(0u, records_);
				writer->finish(100'000uLL, 0uLL);
			}
			const auto read = TraceReader::open(file_.path);
			EXPECT_TRUE(read.has_value());
			return toChromeJson(*read);
		}
	}

	TEST(TraceTool, PercentilesNearestRank) {
		Vector<u64> times {};
		for (auto ms = 100uLL; ms >= 1uLL; --ms) {
			times.push_back(ms * 1'000'000uLL);
		}
		const auto stats = frameStats(times);
		EXPECT_EQ(stats.count, 100uLL);
		EXPECT_EQ(stats.p50Ns, 50'000'000uLL);
		EXPECT_EQ(stats.p95Ns, 95'000'000uLL);
		EXPECT_EQ(stats.p99Ns, 99'000'000uLL);
		EXPECT_EQ(stats.maxNs, 100'000'000uLL);
		EXPECT_EQ(frameStats({}).count, 0uLL);
		const Vector<u64> one { 7uLL };
		const auto single = frameStats(one);
		EXPECT_EQ(single.p50Ns, 7uLL);
		EXPECT_EQ(single.p99Ns, 7uLL);
		EXPECT_EQ(single.maxNs, 7uLL);
	}

	TEST(TraceTool, JsonHasOneTrackPerFiber) {
		const TempFile file { "tool_tracks" };
		const auto& site = registerSite("Tool.\"Quoted\"\\Name");
		const auto json = convert(
			file,
			{
				rec(1000uLL, RecordKind::eBegin, 1uLL, key(site), 5u),
				rec(2000uLL, RecordKind::eBegin, 2uLL, key(site), 6u),
				rec(3000uLL, RecordKind::eEnd, 2uLL, 0uLL, 6u),
				rec(4000uLL, RecordKind::eEnd, 1uLL, 0uLL, 5u),
				rec(4000uLL, RecordKind::eBegin, 3uLL, key(site), 5u),
				rec(5000uLL, RecordKind::eEnd, 3uLL, 0uLL, 5u),
			}
		);
		EXPECT_EQ(count(json, "\"name\":\"thread_name\""), 2uz);
		EXPECT_EQ(count(json, "\"ph\":\"X\""), 3uz);
		EXPECT_EQ(count(json, "\"tid\":5,"), 3uz);
		EXPECT_EQ(count(json, "\"tid\":6,"), 2uz);
		EXPECT_NE(json.find("Tool.\\\"Quoted\\\"\\\\Name"), String::npos);
	}

	TEST(TraceTool, JsonNestsSuspendedSlice) {
		const TempFile file { "tool_suspended" };
		const auto& site = registerSite("Tool.Parked");
		const auto json = convert(
			file,
			{
				rec(1000uLL, RecordKind::eBegin, 1uLL, key(site), 1u),
				rec(10'000uLL, RecordKind::eSuspend, 0uLL, 0uLL, 1u),
				rec(30'000uLL, RecordKind::eResume, 0uLL, 1uLL, 1u),
				rec(50'000uLL, RecordKind::eEnd, 1uLL, 0uLL, 1u),
			}
		);
		EXPECT_NE(json.find("\"name\":\"Suspended\",\"ph\":\"X\",\"pid\":1,\"tid\":1,\"ts\":10.000,\"dur\":20.000"), String::npos);
		EXPECT_NE(json.find("\"name\":\"Tool.Parked\",\"ph\":\"X\",\"pid\":1,\"tid\":1,\"ts\":1.000,\"dur\":49.000"), String::npos);
		/* Outer slice is written before the slice it contains. */
		EXPECT_LT(json.find("Tool.Parked\",\"ph\":\"X\""), json.find("\"Suspended\",\"ph\":\"X\""));
	}
}
