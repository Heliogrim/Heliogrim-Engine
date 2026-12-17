module;
module Engine.Observability;

import std;
import Engine.Common;
import Engine.Diagnostics;

import :Clock;
import :Codes;
import :Counter;
import :Record;
import :TraceFile;
import :TraceReader;

using namespace hg::engine::obs;
using namespace hg::engine;
using namespace hg;

namespace hg::engine::obs {
	namespace {
		struct Cursor {
			ptr<const char> at;
			std::size_t left;
			bool ok = true;

			template <typename T>
			T get() {
				T value {};
				if (left < sizeof(T)) {
					ok = false;
					return value;
				}
				std::memcpy(&value, at, sizeof(T));
				at += sizeof(T);
				left -= sizeof(T);
				return value;
			}

			std::string_view text() {
				const auto length = get<u16>();
				if (not ok || left < length) {
					ok = false;
					return {};
				}
				const std::string_view view { at, length };
				at += length;
				left -= length;
				return view;
			}
		};

		struct TrackState {
			Vector<u32> open;
			Opt<u64> suspendedSince;
		};

		/* A record with the ring (worker) whose chunk it came from. */
		struct Tagged {
			Record record;
			u32 ring;
		};

		Unexpected<diag::Diagnostic> unreadable(const std::string_view why_);
	}
}

std::span<const SpanEvent> TraceReader::spans() const noexcept {
	return _spans;
}

std::span<const u64> TraceReader::frameTimesNs() const noexcept {
	return _frames;
}

std::span<const u64> TraceReader::frameMarksNs() const noexcept {
	return _frameMarks;
}

std::span<const SuspendEvent> TraceReader::suspends() const noexcept {
	return _suspends;
}

std::span<const RunEvent> TraceReader::runs() const noexcept {
	return _runs;
}

std::span<const CounterSample> TraceReader::counters() const noexcept {
	return _counters;
}

u64 TraceReader::dropped() const noexcept {
	return _dropped;
}

u64 TraceReader::ringlessThreads() const noexcept {
	return _ringless;
}

ClockInfo TraceReader::clock() const noexcept {
	return _clock;
}

std::string_view TraceReader::trackName(const u32 track_) const noexcept {
	const auto it = _trackNames.find(track_);
	return it != _trackNames.end() ? std::string_view { it->second } : std::string_view {};
}

Result<TraceReader, diag::Diagnostic> TraceReader::open(ref<const std::filesystem::path> file_) {
	std::ifstream in { file_, std::ios::binary };
	if (not in) {
		return unreadable("trace file cannot be opened");
	}

	const String data { std::istreambuf_iterator<char> { in }, std::istreambuf_iterator<char> {} };

	TraceReader reader {};
	Cursor head { data.data(), data.size() };
	if (head.left < 4uz || std::string_view { data }.substr(0uz, 4uz) != "HGTR") {
		return unreadable("not a trace file");
	}

	head.at += 4;
	head.left -= 4uz;
	const auto version = head.get<u16>();
	const auto clockKind = head.get<u8>();
	reader._clock.kind = static_cast<ClockKind>(clockKind);
	(void)head.get<u8>();
	reader._clock.ticksPerSecond = head.get<u64>();
	reader._clock.startTicks = head.get<u64>();
	reader._clock.startUtcNs = head.get<u64>();
	(void)head.text();
	if (not head.ok || version == 0u || clockKind > static_cast<u8>(ClockKind::eQpc) || reader._clock.ticksPerSecond == 0uLL
		|| reader._clock.ticksPerSecond > 10'000'000'000uLL) {
		return unreadable("trace header is incomplete");
	}

	if (version > traceFormatVersion) {
		const auto& info = codes::obs("trace-newer");
		return Unexpected<diag::Diagnostic> { diag::Diagnostic::error(info, String { info.summary }) };
	}

	Vector<Tagged> records {};
	Opt<u64> stopTicks {};

	/* Whole chunks only: a chunk that does not fit ends the read. */
	while (head.left >= 8uz) {
		Cursor chunk = head;
		const auto kind = chunk.get<u16>();
		(void)chunk.get<u16>();
		const auto size = chunk.get<u32>();
		if (chunk.left < size) {
			break;
		}

		Cursor body { chunk.at, size };
		head.at = chunk.at + size;
		head.left = chunk.left - size;

		switch (static_cast<ChunkKind>(kind)) {
			case ChunkKind::eSites: {
				for (auto n = body.get<u32>(); n > 0u && body.ok; --n) {
					const auto key = body.get<u64>();
					reader._siteNames[key] = String { body.text() };
				}
				break;
			}
			case ChunkKind::eTracks: {
				for (auto n = body.get<u32>(); n > 0u && body.ok; --n) {
					const auto id = body.get<u32>();
					(void)body.get<u8>();
					reader._trackNames[id] = String { body.text() };
				}
				break;
			}
			case ChunkKind::eCounters: {
				for (auto n = body.get<u32>(); n > 0u && body.ok; --n) {
					const auto id = body.get<u64>();
					const auto rawKind = body.get<u8>();
					if (rawKind > static_cast<u8>(Metric::ValueKind::eFloat)) {
						body.ok = false;
						break;
					}
					const auto valueKind = static_cast<Metric::ValueKind>(rawKind);
					reader._counterInfos[id] = CounterInfo { String { body.text() }, valueKind };
				}
				break;
			}
			case ChunkKind::eRecords: {
				const auto ring = body.get<u32>();
				const auto count = body.get<u32>();
				if (body.ok && body.left == static_cast<std::size_t>(count) * sizeof(Record)) {
					const auto from = records.size();
					records.resize(from + count);
					for (auto n = 0uz; n < count; ++n) {
						std::memcpy(&records[from + n].record, body.at + n * sizeof(Record), sizeof(Record));
						records[from + n].ring = ring;
					}
				} else {
					body.ok = false;
				}
				break;
			}
			case ChunkKind::eDropped: {
				(void)body.get<u32>();
				reader._dropped += body.get<u64>();
				break;
			}
			case ChunkKind::eEnd: {
				stopTicks = body.get<u64>();
				reader._ringless = body.get<u64>();
				break;
			}
			default:
				break;
		}

		if (not body.ok) {
			return unreadable("a trace chunk is malformed");
		}
	}

	/* Merge the rings by time; stable keeps file order for equal timestamps. */
	std::ranges::stable_sort(records, {}, [](const Tagged& tagged_) { return tagged_.record.time; });

	const auto toNs = [&clock = reader._clock](const u64 ticks_) {
		const auto delta = ticks_ > clock.startTicks ? ticks_ - clock.startTicks : 0uLL;
		return (delta / clock.ticksPerSecond) * 1'000'000'000uLL +
			(delta % clock.ticksPerSecond) * 1'000'000'000uLL / clock.ticksPerSecond;
	};
	const auto siteName = [&](const u64 key_) -> std::string_view {
		const auto it = reader._siteNames.find(key_);
		return it != reader._siteNames.end() ? std::string_view { it->second } : std::string_view { "<unknown>" };
	};

	Vector<u64> suspended {};
	std::unordered_map<u32, TrackState> tracks {};
	Opt<u64> lastFrame {};
	u64 lastNs = 0uLL;

	/* A pending suspend ends here; Begin and End on a parked track imply the Resume (core skew). */
	const auto closeParking = [&](const u32 trackId_, ref<TrackState> track_, const u64 ns_) {
		if (track_.suspendedSince) {
			reader._suspends.push_back(SuspendEvent { trackId_, *track_.suspendedSince, ns_ });
			for (const auto index : track_.open) {
				suspended[index] += ns_ - *track_.suspendedSince;
			}
			track_.suspendedSince.reset();
		}
	};

	/* ring -> index into _runs of the run still open on that worker. */
	std::unordered_map<u32, std::size_t> openRun {};
	const auto closeRun = [&](const u32 ring_, const u64 ns_) {
		const auto it = openRun.find(ring_);
		if (it != openRun.end()) {
			reader._runs[it->second].endNs = ns_;
			openRun.erase(it);
		}
	};

	for (const auto& [record, ring] : records) {
		const auto ns = toNs(record.time);
		lastNs = std::max(lastNs, ns);
		auto& track = tracks[record.track];

		switch (record.kind) {
			case RecordKind::eBegin: {
				closeParking(record.track, track, ns);
				const auto index = static_cast<u32>(reader._spans.size());
				reader._spans.push_back(
					SpanEvent {
						record.id, record.track, siteName(record.payload), ns, ns, 0uLL,
						track.open.empty() ? noParent : track.open.back(), true
					}
				);
				suspended.push_back(0uLL);
				track.open.push_back(index);
				break;
			}
			case RecordKind::eEnd: {
				closeParking(record.track, track, ns);
				const auto it = FindIf(
					track.open.rbegin(),
					track.open.rend(),
					[&](const u32 index_) { return reader._spans[index_].id == record.id; }
				);
				if (it == track.open.rend()) {
					/* Began before the capture. */
					break;
				}
				const auto index = *it;
				auto& span = reader._spans[index];
				span.endNs = ns;
				span.openAtStop = false;
				span.activeNs = (ns - span.beginNs) - std::min(suspended[index], ns - span.beginNs);
				/* Children that never ended end with their parent, not at stop. */
				for (auto child = it.base(); child != track.open.end(); ++child) {
					auto& orphan = reader._spans[*child];
					orphan.endNs = ns;
					orphan.openAtStop = false;
					orphan.activeNs = (ns - orphan.beginNs) - std::min(suspended[*child], ns - orphan.beginNs);
				}
				track.open.erase(it.base() - 1, track.open.end());
				break;
			}
			case RecordKind::eSuspend: {
				/* A finished fiber never resumes; drop a skew-pending park too, or the pooled fiber's next Begin closes it as a bogus suspend. */
				if (record.payload == suspendDonePayload) {
					track.suspendedSince.reset();
				} else if (not track.suspendedSince) {
					track.suspendedSince = ns;
				}
				/* Only the run this ring has open for the track ends; a skewed Suspend for another track is ignored. */
				const auto run = openRun.find(ring);
				if (run != openRun.end() && reader._runs[run->second].track == record.track) {
					closeRun(ring, ns);
				}
				break;
			}
			case RecordKind::eResume: {
				/* A Resume while the ring still has a run open means the Suspend was lost; end it here. */
				closeRun(ring, ns);
				openRun[ring] = reader._runs.size();
				reader._runs.push_back(RunEvent { record.track, ring, ns, ns });
				/* Core skew can order a Resume before its Suspend; without a pending suspend it is a no-op. */
				closeParking(record.track, track, ns);
				break;
			}
			case RecordKind::eFrame: {
				if (lastFrame) {
					reader._frames.push_back(ns - *lastFrame);
				}
				lastFrame = ns;
				reader._frameMarks.push_back(ns);
				break;
			}
			case RecordKind::eCounter: {
				const auto it = reader._counterInfos.find(record.id);
				const auto known = it != reader._counterInfos.end();
				reader._counters.push_back(
					CounterSample {
						ns,
						known ? std::string_view { it->second.name } : std::string_view { "<unknown>" },
						known ? it->second.kind : Metric::ValueKind::eUnsigned,
						record.payload
					}
				);
				break;
			}
			case RecordKind::eInstant:
			default:
				break;
		}
	}

	/* Spans open at stop end at the stop time (the last record without an End chunk). */
	const auto stopNs = std::max(stopTicks ? toNs(*stopTicks) : 0uLL, lastNs);
	for (auto index = 0uz; index < reader._spans.size(); ++index) {
		auto& span = reader._spans[index];
		if (span.openAtStop) {
			span.endNs = stopNs;
			span.activeNs = (stopNs - span.beginNs) - std::min(suspended[index], stopNs - span.beginNs);
		}
	}
	for (const auto& [ring, index] : openRun) {
		reader._runs[index].endNs = stopNs;
	}
	/* A park that never resumed inside the capture still counts as suspended. */
	for (const auto& [id, track] : tracks) {
		if (not track.suspendedSince) {
			continue;
		}

		reader._suspends.push_back(SuspendEvent { id, *track.suspendedSince, std::max(stopNs, *track.suspendedSince) });
		for (const auto index : track.open) {
			auto& span = reader._spans[index];
			span.activeNs -= std::min(span.activeNs, stopNs - std::max(*track.suspendedSince, span.beginNs));
		}
	}

	return reader;
}

/**/

namespace hg::engine::obs {
	namespace {
		Unexpected<diag::Diagnostic> unreadable(const std::string_view why_) {
			return Unexpected<diag::Diagnostic> {
				diag::Diagnostic::error(codes::obs("trace-unreadable"), String { why_ })
			};
		}
	}
}
