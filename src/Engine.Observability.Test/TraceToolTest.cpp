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

		String convert(ref<const TempFile> file_, const Vector<Vector<Record>>& rings_) {
			{
				auto writer = TraceWriter::open(file_.path, testClock);
				EXPECT_TRUE(writer.has_value());
				for (auto i = 0uz; i < rings_.size(); ++i) {
					writer->writeBlock(static_cast<u32>(i), rings_[i]);
				}
				writer->finish(100'000uLL, 0uLL);
			}
			const auto read = TraceReader::open(file_.path);
			EXPECT_TRUE(read.has_value());
			return toChromeJson(*read);
		}

		String convert(ref<const TempFile> file_, const Vector<Record>& records_) {
			return convert(file_, Vector<Vector<Record>> { records_ });
		}

		/* Every slice on a tid must either start after the open one ends or end inside it. */
		bool nestsProperly(const std::string_view json_) {
			const std::regex pattern { R"("pid":2,"tid":(\d+),"ts":(\d+)\.(\d+),"dur":(\d+)\.(\d+))" };
			std::map<u64, Vector<u64>> open {};
			const std::string text { json_ };
			for (auto it = std::sregex_iterator { text.begin(), text.end(), pattern }; it != std::sregex_iterator {}; ++it) {
				const auto& m = *it;
				const auto begin = std::stoull(m[2].str()) * 1000uLL + std::stoull(m[3].str());
				const auto end = begin + std::stoull(m[4].str()) * 1000uLL + std::stoull(m[5].str());
				auto& stack = open[std::stoull(m[1].str())];
				while (not stack.empty() && begin >= stack.back()) {
					stack.pop_back();
				}
				if (not stack.empty() && end > stack.back()) {
					return false;
				}

				stack.push_back(end);
			}
			return true;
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

	TEST(TraceTool, JsonCutsSpanAtParkAcrossWorkers) {
		const TempFile file { "tool_workers" };
		const auto& hop = registerSite("Tool.Hop");
		const auto& inner = registerSite("Tool.Inner");
		const auto json = convert(
			file,
			Vector<Vector<Record>> {
				{
					rec(1000uLL, RecordKind::eResume, 0uLL, 0uLL, 1u),
					rec(2000uLL, RecordKind::eBegin, 1uLL, key(hop), 1u),
					rec(3000uLL, RecordKind::eBegin, 2uLL, key(inner), 1u),
					rec(10'000uLL, RecordKind::eSuspend, 0uLL, 0uLL, 1u),
					rec(70'000uLL, RecordKind::eBegin, 3uLL, key(hop), 7u),
					rec(71'000uLL, RecordKind::eEnd, 3uLL, 0uLL, 7u),
				},
				{
					rec(30'000uLL, RecordKind::eResume, 0uLL, 1uLL, 1u),
					rec(40'000uLL, RecordKind::eEnd, 2uLL, 0uLL, 1u),
					rec(50'000uLL, RecordKind::eEnd, 1uLL, 0uLL, 1u),
					rec(60'000uLL, RecordKind::eSuspend, 0uLL, 2uLL, 1u),
				},
			}
		);
		EXPECT_NE(json.find("\"name\":\"process_name\",\"ph\":\"M\",\"pid\":2,\"args\":{\"name\":\"Workers\"}"), String::npos);
		EXPECT_NE(json.find("\"pid\":2,\"tid\":1,\"args\":{\"name\":\"Worker 0\"}"), String::npos);
		EXPECT_NE(json.find("\"pid\":2,\"tid\":2,\"args\":{\"name\":\"Worker 1\"}"), String::npos);
		EXPECT_NE(json.find("\"name\":\"Run\",\"ph\":\"X\",\"pid\":2,\"tid\":1,\"ts\":1.000,\"dur\":9.000"), String::npos);
		EXPECT_NE(json.find("\"name\":\"Run\",\"ph\":\"X\",\"pid\":2,\"tid\":2,\"ts\":30.000,\"dur\":30.000"), String::npos);
		EXPECT_NE(json.find("\"name\":\"Tool.Hop\",\"ph\":\"X\",\"pid\":2,\"tid\":1,\"ts\":2.000,\"dur\":8.000"), String::npos);
		EXPECT_NE(json.find("\"name\":\"Tool.Hop\",\"ph\":\"X\",\"pid\":2,\"tid\":2,\"ts\":30.000,\"dur\":20.000"), String::npos);
		EXPECT_NE(json.find("\"name\":\"Tool.Inner\",\"ph\":\"X\",\"pid\":2,\"tid\":1,\"ts\":3.000,\"dur\":7.000"), String::npos);
		EXPECT_NE(json.find("\"name\":\"Tool.Inner\",\"ph\":\"X\",\"pid\":2,\"tid\":2,\"ts\":30.000,\"dur\":10.000"), String::npos);
		EXPECT_EQ(count(json, "\"pid\":2,\"tid\":7,"), 0uz);
		EXPECT_NE(json.find("\"name\":\"Tool.Hop\",\"ph\":\"X\",\"pid\":1,\"tid\":1,\"ts\":2.000,\"dur\":48.000"), String::npos);
		EXPECT_TRUE(nestsProperly(json));
	}

	TEST(TraceTool, JsonWorkerEdgeCases) {
		const TempFile file { "tool_edges" };
		const auto& edge = registerSite("Tool.Edge");
		const auto json = convert(
			file,
			Vector<Vector<Record>> {
				{
					rec(1000uLL, RecordKind::eResume, 0uLL, 0uLL, 1u),
					rec(1000uLL, RecordKind::eSuspend, 0uLL, 0uLL, 1u),
					rec(2000uLL, RecordKind::eResume, 0uLL, 0uLL, 1u),
					rec(3000uLL, RecordKind::eSuspend, 0uLL, 0uLL, 1u),
					/* A run ends and the next starts at 3000: the zero-length span belongs to the one that starts. */
					rec(3000uLL, RecordKind::eResume, 0uLL, 0uLL, 1u),
					rec(3000uLL, RecordKind::eBegin, 1uLL, key(edge), 1u),
					rec(3000uLL, RecordKind::eEnd, 1uLL, 0uLL, 1u),
					rec(4000uLL, RecordKind::eSuspend, 0uLL, 2uLL, 1u),
				},
			}
		);
		EXPECT_EQ(count(json, "\"name\":\"Run\""), 2uz);
		EXPECT_EQ(count(json, "\"name\":\"Run\",\"ph\":\"X\",\"pid\":2,\"tid\":1,\"ts\":1.000"), 0uz);
		EXPECT_EQ(count(json, "\"pid\":2,\"tid\":1,\"ts\":3.000,\"dur\":0.000"), 1uz);
		EXPECT_TRUE(nestsProperly(json));
	}

	TEST(TraceTool, JsonCutsSpanAgainstNonMonotonicRunEnds) {
		const TempFile file { "tool_nonmonotonic" };
		const auto& site = registerSite("Tool.Late");
		const auto json = convert(
			file,
			Vector<Vector<Record>> {
				{},
				{
					rec(10'000uLL, RecordKind::eResume, 0uLL, 1uLL, 5u),
					rec(18'000uLL, RecordKind::eBegin, 1uLL, key(site), 5u),
					rec(20'000uLL, RecordKind::eSuspend, 0uLL, 0uLL, 5u),
					rec(25'000uLL, RecordKind::eEnd, 1uLL, 0uLL, 5u),
				},
				{
					/* Lost Suspend: the run on ring 2 ends at 14'000, before the earlier-starting run on ring 1. */
					rec(12'000uLL, RecordKind::eResume, 0uLL, 2uLL, 5u),
					rec(14'000uLL, RecordKind::eResume, 0uLL, 2uLL, 6u),
					rec(15'000uLL, RecordKind::eSuspend, 0uLL, 2uLL, 6u),
				},
			}
		);
		EXPECT_EQ(count(json, "\"pid\":2,\"tid\":2,\"ts\":18.000,\"dur\":2.000"), 1uz);
		EXPECT_TRUE(nestsProperly(json));
	}
}
