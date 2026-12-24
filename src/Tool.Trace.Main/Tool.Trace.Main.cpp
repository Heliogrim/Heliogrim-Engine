import Engine.Cli;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Observability;
import Engine.Observability.Tool;
import std;

using namespace hg::engine::obs::tool;
using namespace hg::engine::obs;
using namespace hg::engine::cli;
using namespace hg::engine;
using namespace hg;

namespace {
	struct ConvertArgs {
		std::filesystem::path in;
		OutputPath out;
	};

	struct StatsArgs {
		std::filesystem::path in;
		Format format = Format::eText;
	};

	constexpr auto convert = command<ConvertArgs>(
		"convert",
		"Writes a capture as Chrome trace JSON.",
		positional<&ConvertArgs::in>("in.hgtrace", "Capture to read."),
		positional<&ConvertArgs::out>("out.json", "File to write.")
	);

	constexpr auto stats = command<StatsArgs>(
		"stats",
		"Prints the frame time percentiles of a capture.",
		positional<&StatsArgs::in>("in.hgtrace", "Capture to read."),
		option<&StatsArgs::format>("format", "Output format.", formats)
	);

	Result<Outcome, diag::Diagnostic> runConvert(ref<const ConvertArgs> args_, ref<const Streams> streams_);

	Result<Outcome, diag::Diagnostic> runStats(ref<const StatsArgs> args_, ref<const Streams> streams_);

	Result<Outcome, diag::Diagnostic> emit(ref<const OutputPath> path_, ref<const Streams> streams_, const StringView text_);
}

int main(int argc_, ptr<ptr<char>> argv_) {
	return run(argc_, argv_, "Heliogrim-Tool.Trace", on<convert, runConvert>, on<stats, runStats>);
}

/**/

namespace {
	Result<Outcome, diag::Diagnostic> runConvert(ref<const ConvertArgs> args_, ref<const Streams> streams_) {
		// opening the output truncates it, under whatever spelling it was given
		std::error_code ec {};
		if (not args_.out.standard && std::filesystem::equivalent(args_.in, args_.out.path, ec)) {
			return Unexpected<diag::Diagnostic> {
				diag::Diagnostic::error(
					cli::codes::cli("conflicting-options"),
					std::format("input and output are the same file: {}", cli::quoted(args_.in.filename()))
				)
			};
		}

		const auto reader = TraceReader::open(args_.in);
		if (not reader.has_value()) {
			return Unexpected<diag::Diagnostic> { reader.error() };
		}

		/* A failed read or conversion keeps the old file. */
		const auto json = toChromeJson(*reader);
		return emit(args_.out, streams_, json);
	}

	Result<Outcome, diag::Diagnostic> runStats(ref<const StatsArgs> args_, ref<const Streams> streams_) {
		const auto reader = TraceReader::open(args_.in);
		if (not reader.has_value()) {
			return Unexpected<diag::Diagnostic> { reader.error() };
		}

		const auto result = frameStats(reader->frameTimesNs());
		const auto ms = [](const u64 ns_) { return static_cast<double>(ns_) / 1'000'000.0; };
		const auto text = args_.format == Format::eJson ?
			std::format(
				"{{\"intervals\":{},\"p50Ns\":{},\"p95Ns\":{},\"p99Ns\":{},\"maxNs\":{}}}\n",
				result.count,
				result.p50Ns,
				result.p95Ns,
				result.p99Ns,
				result.maxNs
			) :
			std::format(
				"intervals {}  p50 {:.3f} ms  p95 {:.3f} ms  p99 {:.3f} ms  max {:.3f} ms\n",
				result.count,
				ms(result.p50Ns),
				ms(result.p95Ns),
				ms(result.p99Ns),
				ms(result.maxNs)
			);
		return emit(OutputPath { {}, true }, streams_, text);
	}

	Result<Outcome, diag::Diagnostic> emit(ref<const OutputPath> path_, ref<const Streams> streams_, const StringView text_) {
		auto output = Output::open(path_, streams_);
		if (not output.has_value()) {
			return Unexpected<diag::Diagnostic> { output.error() };
		}

		return output->write(text_)
			.and_then([&] { return output->finish(); })
			.transform([] { return Outcome::eOk; });
	}
}
