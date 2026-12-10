module;
module Engine.Observability;

import std;
import Engine.Common;
import Engine.Diagnostics;

import :Capture;
import :Clock;
import :Codes;
import :Counter;
import :Record;
import :Site;
import :Tier;
import :TraceFile;
import :TraceRing;

using namespace hg::engine::obs;
using namespace hg::engine;
using namespace hg;

namespace hg::engine::obs {
	namespace {
		constexpr u32 threadTrackBit = 0x8000'0000u;

		template <typename T>
		void put(ref<String> out_, const T value_);
		void putName(ref<String> out_, const std::string_view name_);
	}
}

void TraceWriter::writeBlock(const u32 ring_, const std::span<const Record> records_, const u64 dropped_) {
	String sites {}, tracks {}, counters {};
	u32 siteCount = 0u, trackCount = 0u, counterCount = 0u;

	for (const auto& record : records_) {
		const u64 siteKey = record.kind == RecordKind::eBegin ? record.payload :
			record.kind == RecordKind::eInstant ? record.id : 0uLL;
		if (siteKey != 0uLL && _sites.insert(siteKey).second) {
			const auto* site = std::bit_cast<ptr<const SpanSite>>(siteKey);
			put(sites, siteKey);
			putName(sites, site->name != nullptr ? std::string_view { site->name } : std::string_view {});
			++siteCount;
		}

		if (_tracks.insert(record.track).second) {
			const bool thread = (record.track & threadTrackBit) != 0u;
			put(tracks, record.track);
			put(tracks, static_cast<u8>(thread ? 1u : 0u));
			putName(tracks, std::format("{} {}", thread ? "Thread" : "Fiber", record.track & ~threadTrackBit));
			++trackCount;
		}

		if (record.kind == RecordKind::eCounter && _counters.insert(record.id).second) {
			auto name = std::string_view { "<unknown>" };
			auto kind = Metric::ValueKind::eUnsigned;
			for (const auto* metric = firstMetric(); metric != nullptr; metric = metric->next.load(std::memory_order_acquire)) {
				if (metric->id() == record.id) {
					name = metric->name;
					kind = metric->kind;
					break;
				}
			}
			put(counters, record.id);
			put(counters, static_cast<u8>(kind));
			putName(counters, name);
			++counterCount;
		}
	}

	const auto emit = [this](const ChunkKind kind_, const u32 count_, ref<const String> body_) {
		if (count_ == 0u) {
			return;
		}

		String payload {};
		put(payload, count_);
		payload.append(body_);
		writeChunk(static_cast<u16>(kind_), payload);
	};
	emit(ChunkKind::eSites, siteCount, sites);
	emit(ChunkKind::eTracks, trackCount, tracks);
	emit(ChunkKind::eCounters, counterCount, counters);

	if (not records_.empty()) {
		String payload {};
		put(payload, ring_);
		put(payload, static_cast<u32>(records_.size()));
		payload.append(reinterpret_cast<ptr<const char>>(records_.data()), records_.size_bytes());
		writeChunk(static_cast<u16>(ChunkKind::eRecords), payload);
	}

	if (dropped_ > 0uLL) {
		String payload {};
		put(payload, ring_);
		put(payload, dropped_);
		writeChunk(static_cast<u16>(ChunkKind::eDropped), payload);
	}
}

void TraceWriter::drainOnce() {
	_scratch.resize(4096uz);
	auto index = 0u;
	for (auto& ring : rings()) {
		_block.clear();
		u64 dropped = 0uLL;
		for (auto n = ring.drain(_scratch, dropped);; n = ring.drain(_scratch, dropped)) {
			_block.insert(_block.end(), _scratch.begin(), _scratch.begin() + static_cast<std::ptrdiff_t>(n));
			if (n < _scratch.size()) {
				break;
			}
		}
		writeBlock(index++, _block, dropped);
	}
}

void TraceWriter::writeChunk(const u16 kind_, const std::string_view payload_) {
	String chunk {};
	put(chunk, kind_);
	put(chunk, u16 { 0u });
	put(chunk, static_cast<u32>(payload_.size()));
	chunk.append(payload_);
	_out.write(chunk.data(), static_cast<std::streamsize>(chunk.size()));
	_out.flush();
}

void TraceWriter::finish(const u64 stopTicks_, const u64 ringlessThreads_) {
	String payload {};
	put(payload, stopTicks_);
	put(payload, ringlessThreads_);
	writeChunk(static_cast<u16>(ChunkKind::eEnd), payload);
}

bool TraceWriter::failed() const noexcept {
	return not _out;
}

Result<TraceWriter, diag::Diagnostic> TraceWriter::open(ref<const std::filesystem::path> file_, ref<const ClockInfo> clock_) {
	TraceWriter writer {};
	writer._out.open(file_, std::ios::binary | std::ios::trunc);
	if (not writer._out) {
		const auto& info = codes::obs("trace-write-failed");
		return Unexpected<diag::Diagnostic> { diag::Diagnostic::error(info, String { info.summary }) };
	}

	String header {};
	header.append("HGTR", 4uz);
	put(header, traceFormatVersion);
	put(header, static_cast<u8>(clock_.kind));
	put(header, static_cast<u8>(traceTier));
	put(header, clock_.ticksPerSecond);
	put(header, clock_.startTicks);
	put(header, clock_.startUtcNs);
	putName(header, "Heliogrim");
	writer._out.write(header.data(), static_cast<std::streamsize>(header.size()));
	writer._out.flush();
	if (not writer._out) {
		const auto& info = codes::obs("trace-write-failed");
		return Unexpected<diag::Diagnostic> { diag::Diagnostic::error(info, String { info.summary }) };
	}
	return writer;
}

/**/

namespace hg::engine::obs {
	namespace {
		template <typename T>
		void put(ref<String> out_, const T value_) {
			out_.append(reinterpret_cast<ptr<const char>>(&value_), sizeof(T));
		}

		void putName(ref<String> out_, const std::string_view name_) {
			const auto length = static_cast<u16>(std::min(name_.size(), 0xffffuz));
			put(out_, length);
			out_.append(name_.substr(0uz, length));
		}
	}
}
