import std;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Observability;
import Engine.Observability.Tool;

using namespace hg::engine::obs::tool;
using namespace hg::engine::obs;
using namespace hg::engine;
using namespace hg;

namespace {
	int fail(ref<const diag::Diagnostic> diagnostic_) {
		std::println(std::cerr, "{}", diag::render(diagnostic_));
		return 1;
	}

	int convert(ref<const std::filesystem::path> in_, ref<const std::filesystem::path> out_) {
		const auto reader = TraceReader::open(in_);
		if (not reader) {
			return fail(reader.error());
		}

		const auto json = toChromeJson(*reader);
		std::ofstream out { out_, std::ios::binary };
		out.write(json.data(), static_cast<std::streamsize>(json.size()));
		out.flush();
		if (not out) {
			return fail(diag::Diagnostic::error(codes::obs("trace-write-failed"), std::format("cannot write the JSON output file {}", out_.string())));
		}

		return 0;
	}

	int stats(ref<const std::filesystem::path> in_) {
		const auto reader = TraceReader::open(in_);
		if (not reader) {
			return fail(reader.error());
		}

		const auto result = frameStats(reader->frameTimesNs());
		const auto ms = [](const u64 ns_) { return static_cast<double>(ns_) / 1'000'000.0; };
		std::println(
			"intervals {}  p50 {:.3f} ms  p95 {:.3f} ms  p99 {:.3f} ms  max {:.3f} ms",
			result.count,
			ms(result.p50Ns),
			ms(result.p95Ns),
			ms(result.p99Ns),
			ms(result.maxNs)
		);
		return 0;
	}
}

int main(const int argc, char** argv) {
	const std::string_view mode = argc > 1 ? argv[1] : "";
	if (mode == "convert" && argc == 4) {
		return convert(argv[2], argv[3]);
	}

	if (mode == "stats" && argc == 3) {
		return stats(argv[2]);
	}

	std::println(std::cerr, "usage: Heliogrim-Tool.Trace convert <in.hgtrace> <out.json>\n       Heliogrim-Tool.Trace stats <in.hgtrace>");
	return 2;
}
