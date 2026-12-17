module;
module Engine.Observability.Tool;

import std;
import Engine.Common;
import Engine.Observability;

using namespace hg::engine::obs;
using namespace hg;

namespace hg::engine::obs::tool {
	namespace {
		struct Slice {
			u32 pid;
			/* Fiber track on pid 1, worker ring + 1 on pid 2: Perfetto reserves tid 0 for its idle thread. */
			u32 track;
			u64 beginNs;
			u64 endNs;
			std::string_view name;
			/* At equal bounds a run is written before its span pieces, those before a park, so each nests inside the former. */
			u8 rank;
			ptr<const SpanEvent> span;
			ptr<const RunEvent> run;
		};

		void appendEscaped(ref<String> out_, const std::string_view text_);
		String micros(const u64 ns_);
		String counterValue(ref<const CounterSample> sample_);
	}
}

String hg::engine::obs::tool::toChromeJson(ref<const TraceReader> reader_) {
	constexpr auto pid = 1;

	String out { "{\"displayTimeUnit\":\"ns\",\"traceEvents\":[" };
	bool first = true;
	const auto next = [&]() -> ref<String> {
		out += first ? "\n" : ",\n";
		first = false;
		return out;
	};

	std::format_to(
		std::back_inserter(next()),
		"{{\"name\":\"process_name\",\"ph\":\"M\",\"pid\":{},\"args\":{{\"name\":\"Heliogrim\"}}}}",
		pid
	);

	Vector<Slice> slices {};
	std::set<u32> tracks {};
	std::set<u32> workers {};
	/* Per fiber track, its runs by begin; zero-length runs carry nothing to draw. */
	std::map<u32, Vector<ptr<const RunEvent>>> runsByTrack {};
	/* Per fiber track, the running maximum of run ends, so a lookup can bisect even when ends are not rising. */
	std::map<u32, Vector<u64>> maxEndByTrack {};
	for (const auto& run : reader_.runs()) {
		if (run.beginNs == run.endNs) {
			continue;
		}

		runsByTrack[run.track].push_back(&run);
		workers.insert(run.worker);
		slices.push_back(Slice { 2u, run.worker + 1u, run.beginNs, run.endNs, "Run", 0u, nullptr, &run });
	}
	for (auto& [track, list] : runsByTrack) {
		std::ranges::stable_sort(list, [](const auto l_, const auto r_) { return l_->beginNs < r_->beginNs; });

		auto& maxEnd = maxEndByTrack[track];
		for (const auto run_ : list) {
			maxEnd.push_back(maxEnd.empty() ? run_->endNs : std::max(maxEnd.back(), run_->endNs));
		}
	}
	for (const auto& span : reader_.spans()) {
		slices.push_back(Slice { pid, span.track, span.beginNs, span.endNs, span.name, 1u, &span, nullptr });
		tracks.insert(span.track);
		const auto found = runsByTrack.find(span.track);
		if (found == runsByTrack.end()) {
			continue;
		}

		/* Cut the span at run edges, so a park never leaves a worker slice crossing its neighbours. */
		const auto& list = found->second;
		/* A lost Suspend closes a run late, so ends are not sorted: bisect the prefix maximum, not the ends. */
		const auto& maxEnd = maxEndByTrack.at(span.track);
		const auto first = LowerBound(maxEnd.begin(), maxEnd.end(), span.beginNs, [](const u64 end_, const u64 begin_) { return end_ <= begin_; });
		auto at = list.begin() + (first - maxEnd.begin());
		for (; at != list.end() && (*at)->beginNs <= span.endNs; ++at) {
			const auto& run = **at;
			const auto lo = std::max(span.beginNs, run.beginNs);
			const auto hi = std::min(span.endNs, run.endNs);
			/* Half-open, so a zero-length span on a run edge belongs to the run that starts there only. */
			const auto inside = span.beginNs == span.endNs && run.beginNs <= span.beginNs && span.beginNs < run.endNs;
			if (lo < hi || inside) {
				slices.push_back(Slice { 2u, run.worker + 1u, lo, hi, span.name, 1u, &span, nullptr });
			}
		}
	}
	for (const auto& park : reader_.suspends()) {
		slices.push_back(Slice { pid, park.track, park.beginNs, park.endNs, "Suspended", 2u, nullptr, nullptr });
		tracks.insert(park.track);
	}

	for (const auto track : tracks) {
		auto& line = next();
		const auto name = reader_.trackName(track);
		std::format_to(std::back_inserter(line), "{{\"name\":\"thread_name\",\"ph\":\"M\",\"pid\":{},\"tid\":{},\"args\":{{\"name\":\"", pid, track);
		if (name.empty()) {
			std::format_to(std::back_inserter(line), "Track {}", track);
		} else {
			appendEscaped(line, name);
		}
		line += "\"}}";
	}

	if (not workers.empty()) {
		std::format_to(
			std::back_inserter(next()),
			"{{\"name\":\"process_name\",\"ph\":\"M\",\"pid\":2,\"args\":{{\"name\":\"Workers\"}}}}"
		);
		for (const auto worker : workers) {
			std::format_to(
				std::back_inserter(next()),
				"{{\"name\":\"thread_name\",\"ph\":\"M\",\"pid\":2,\"tid\":{},\"args\":{{\"name\":\"Worker {}\"}}}}",
				worker + 1u,
				worker
			);
		}
	}

	/* Per track by begin time, longer slice first, so the outer slice is written before what it contains. */
	std::ranges::stable_sort(
		slices,
		[](ref<const Slice> l_, ref<const Slice> r_) {
			return std::tuple { l_.pid, l_.track, l_.beginNs, ~(l_.endNs - l_.beginNs), l_.rank } <
				std::tuple { r_.pid, r_.track, r_.beginNs, ~(r_.endNs - r_.beginNs), r_.rank };
		}
	);
	for (const auto& slice : slices) {
		auto& line = next();
		line += "{\"name\":\"";
		appendEscaped(line, slice.name);
		std::format_to(
			std::back_inserter(line),
			"\",\"ph\":\"X\",\"pid\":{},\"tid\":{},\"ts\":{},\"dur\":{}",
			slice.pid,
			slice.track,
			micros(slice.beginNs),
			micros(slice.endNs - slice.beginNs)
		);
		if (slice.run != nullptr) {
			std::format_to(std::back_inserter(line), ",\"args\":{{\"fiber\":{}}}", slice.run->track);
		}
		if (slice.span != nullptr) {
			std::format_to(std::back_inserter(line), ",\"args\":{{\"activeUs\":{},\"openAtStop\":{}}}", micros(slice.span->activeNs), slice.span->openAtStop);
		}
		line += "}";
	}

	for (const auto& sample : reader_.counters()) {
		auto& line = next();
		line += "{\"name\":\"";
		appendEscaped(line, sample.name);
		std::format_to(
			std::back_inserter(line),
			"\",\"ph\":\"C\",\"pid\":{},\"ts\":{},\"args\":{{\"value\":{}}}}}",
			pid,
			micros(sample.timeNs),
			counterValue(sample)
		);
	}

	for (const auto mark : reader_.frameMarksNs()) {
		std::format_to(std::back_inserter(next()), "{{\"name\":\"Frame\",\"ph\":\"I\",\"s\":\"g\",\"pid\":{},\"ts\":{}}}", pid, micros(mark));
	}

	if (reader_.dropped() > 0uLL) {
		std::format_to(
			std::back_inserter(next()),
			"{{\"name\":\"Dropped\",\"ph\":\"I\",\"s\":\"g\",\"pid\":{},\"ts\":0.000,\"args\":{{\"records\":{}}}}}",
			pid,
			reader_.dropped()
		);
	}

	out += "\n]}\n";
	return out;
}

/**/

namespace hg::engine::obs::tool {
	namespace {
		void appendEscaped(ref<String> out_, const std::string_view text_) {
			for (auto i = 0uz; i < text_.size(); ++i) {
				const auto c = text_[i];
				const auto b = static_cast<unsigned char>(c);
				switch (c) {
					case '"': out_ += "\\\""; break;
					case '\\': out_ += "\\\\"; break;
					case '\n': out_ += "\\n"; break;
					case '\r': out_ += "\\r"; break;
					case '\t': out_ += "\\t"; break;
					default: {
						if (b < 0x20u) {
							std::format_to(std::back_inserter(out_), "\\" "u{:04x}", static_cast<unsigned>(b));
							break;
						}
						if (b < 0x80u) {
							out_ += c;
							break;
						}
						/* Lead byte decides the length; any malformed or overlong sequence becomes U+FFFD. */
						const auto len = b >= 0xF0u ? 4uz : b >= 0xE0u ? 3uz : b >= 0xC2u ? 2uz : 0uz;
						auto valid = len != 0uz && b <= 0xF4u && i + len <= text_.size();
						for (auto k = 1uz; valid && k < len; ++k) {
							valid = (static_cast<unsigned char>(text_[i + k]) & 0xC0u) == 0x80u;
						}
						if (valid && len == 3uz) {
							const auto b1 = static_cast<unsigned char>(text_[i + 1]);
							valid = not (b == 0xE0u && b1 < 0xA0u) && not (b == 0xEDu && b1 >= 0xA0u);
						}
						if (valid && len == 4uz) {
							const auto b1 = static_cast<unsigned char>(text_[i + 1]);
							valid = not (b == 0xF0u && b1 < 0x90u) && not (b == 0xF4u && b1 >= 0x90u);
						}
						if (valid) {
							out_.append(text_.substr(i, len));
							i += len - 1uz;
						} else {
							out_ += "\xEF\xBF\xBD";
						}
					}
				}
			}
		}

		/* Chrome trace timestamps are microseconds; nanosecond precision stays as three decimals. */
		String micros(const u64 ns_) {
			return std::format("{}.{:03}", ns_ / 1000uLL, ns_ % 1000uLL);
		}

		String counterValue(ref<const CounterSample> sample_) {
			switch (sample_.kind) {
				case Metric::ValueKind::eSigned:
					return std::format("{}", static_cast<s64>(sample_.bits));
				case Metric::ValueKind::eFloat: {
					const auto value = std::bit_cast<double>(sample_.bits);
					/* JSON has no NaN or infinity. */
					return std::isfinite(value) ? std::format("{}", value) : String { "0" };
				}
				default:
					/* Values above 2^53 lose precision in JSON consumers that parse numbers as doubles. */
					return std::format("{}", sample_.bits);
			}
		}
	}
}
