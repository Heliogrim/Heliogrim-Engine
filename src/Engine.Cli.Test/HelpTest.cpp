#include "pch.h"

/**/

#include <array>
#include <filesystem>

#include "Sample.hpp"

import Engine.Cli;
import Engine.Common;

using namespace hg::engine::cli;
using namespace hg;

namespace hg::test {
	namespace {
		struct StatsArgs {
			std::filesystem::path in;
			Format format = Format::eText;
		};

		constexpr auto stats = command<StatsArgs>(
			"stats",
			"Frame time percentiles of a capture.",
			positional<&StatsArgs::in>("in.hgtrace", "Capture to read."),
			option<&StatsArgs::format>("format", "Output format.", formats)
		);

		struct DefaultArgs {
			InputPath in { {}, true };
			Optional<OutputPath> out = OutputPath { {}, true };
			SampleMode mode = SampleMode::eFull;
			Utf8String title = u8"trace_日本";
			std::filesystem::path config = "tool.cfg";
			Vector<Utf8String> tags { u8"a", u8"b" };
			Vector<u32> some;
			f64 ratio = 0.5;
			bool force = false;
			u32 level = 2;
		};

		constexpr auto defaults = command<DefaultArgs>(
			"",
			"Every default worth reading.",
			positional<&DefaultArgs::in>("in", "Input."),
			positional<&DefaultArgs::out>("out", "Output."),
			option<&DefaultArgs::mode>("mode", "Mode.", sampleModes),
			option<&DefaultArgs::title>("title", "Title.", requiredIf<&DefaultArgs::force>(true)),
			option<&DefaultArgs::config>("config", "Config.", requiredIf<&DefaultArgs::title>(u8"x")),
			option<&DefaultArgs::tags>("tag", "Tags.", count(0, 4)),
			option<&DefaultArgs::some>("some", "Some.", count(1, 4)),
			option<&DefaultArgs::ratio>("ratio", "Ratio.", requiredIf<&DefaultArgs::level>(3)),
			option<&DefaultArgs::force>("force", "Force.", conflicts<&DefaultArgs::out>),
			option<&DefaultArgs::level>("level", "Level.", requiredIf<&DefaultArgs::mode>(SampleMode::eFast))
		);

		struct WordingArgs {
			Vector<Utf8String> keys;
			Format format = Format::eText;
			Vector<u32> pair;
			Utf8String name;
			Optional<Utf8String> label;
			std::filesystem::path out;
			bool quiet = false;
		};

		constexpr auto wording = command<WordingArgs>(
			"wording",
			"Wording that needs care.",
			option<&WordingArgs::keys>("key", "Keys.", count(0, 1), maxLength(16)),
			positional<&WordingArgs::format>("format", "Output format.", formats),
			option<&WordingArgs::pair>("pair", "Pair.", count(2, 2), needs<&WordingArgs::format>),
			option<&WordingArgs::name>(
				"name",
				"Name.",
				maxLength(1),
				requiredIf<&WordingArgs::quiet>(false),
				conflicts<&WordingArgs::label>
			),
			option<&WordingArgs::label>(
				"label",
				"Label.",
				requiredIf<&WordingArgs::name>(u8""),
				conflicts<&WordingArgs::name>
			),
			option<&WordingArgs::out>(
				"out",
				"Out.",
				requiredIf<&WordingArgs::label>(u8""),
				conflicts<&WordingArgs::quiet>
			),
			option<&WordingArgs::quiet>("quiet", "Quiet.")
		);

		struct NoArgs {};

		constexpr auto nothing = command<NoArgs>("nothing", "Takes nothing.");
	}

	TEST(CliHelp, Command) {
		EXPECT_EQ(
			helpText("Heliogrim-Tool.Trace", stats),
			R"(usage: Heliogrim-Tool.Trace stats <in.hgtrace> [--format <text|json>]

Frame time percentiles of a capture.

  <in.hgtrace>          Capture to read.
  --format <text|json>  Output format. Default: text.
  -h, --help            Show this help.
)"
		);
	}

	TEST(CliHelp, EveryRule) {
		EXPECT_EQ(
			helpText("tool", sample),
			R"(usage: tool sample <in.hgtrace> [<out>] [<extra>...] [--verbose] [--threads <number>] [--offset <number>] [--scale <number>] [--limit <number>] [--format <text|json>] [--mode <fast|full>] --title <text> [--config <path>] [--report <path>] [--tag <text>]...

Uses every field type and every rule.

  <in.hgtrace>          Input. - for stdin.
  <out>                 Output. - for stdout.
  <extra>...            More inputs. Up to 4 values.
  --verbose             Flag.
  --threads <number>    Workers. Range: 1 to 64. Default: 1.
  --offset <number>     Shift. Clamped to -100 to 100. Not with --limit. Default: 0.
  --scale <number>      Factor. Range: 0 to 10. Default: 1.
  --limit <number>      Cap. Not with --offset.
  --format <text|json>  Output format. Default: text.
  --mode <fast|full>    Mode. Default: fast.
  --title <text>        Title. Up to 64 bytes.
  --config <path>       Config file. Needs --title.
  --report <path>       Report file. - for stdout. Required if --format is json.
  --tag <text>          Tags. Can be repeated. Up to 8 values. Each up to 16 bytes.
  -h, --help            Show this help.
)"
		);
	}

	TEST(CliHelp, DefaultsWithoutSubcommand) {
		EXPECT_EQ(
			helpText("tool", defaults),
			R"(usage: tool <in> [<out>] [--mode <fast|full>] [--title <text>] [--config <path>] [--tag <text>]... (--some <number>)... [--ratio <number>] [--force] [--level <number>]

Every default worth reading.

  <in>                Input. - for stdin.
  <out>               Output. - for stdout. Not with --force. Default: -.
  --mode <fast|full>  Mode. Default: full.
  --title <text>      Title. Required if --force is set. Default: trace_日本.
  --config <path>     Config. Required if --title is x. Default: tool.cfg.
  --tag <text>        Tags. Can be repeated. Up to 4 values. Default: a, b.
  --some <number>     Some. Can be repeated. 1 to 4 values.
  --ratio <number>    Ratio. Required if --level is 3. Default: 0.5.
  --force             Force. Not with <out>.
  --level <number>    Level. Required if --mode is fast. Default: 2.
  -h, --help          Show this help.
)"
		);
	}

	TEST(CliHelp, Wording) {
		EXPECT_EQ(
			helpText("tool", wording),
			R"(usage: tool wording [--key <text>] <format> (--pair <number>)... [--name <text>] [--label <text>] [--out <path>] [--quiet]

Wording that needs care.

  --key <text>     Keys. Up to 1 value. Each up to 16 bytes.
  <format>         Output format. One of text, json.
  --pair <number>  Pair. Can be repeated. Exactly 2 values. Needs <format>.
  --name <text>    Name. Up to 1 byte. Required if --quiet is not set. Not with --label.
  --label <text>   Label. Required if --name is empty. Not with --name.
  --out <path>     Out. Required if --label is given empty. Not with --quiet.
  --quiet          Quiet. Not with --out.
  -h, --help       Show this help.
)"
		);
	}

	TEST(CliHelp, WithoutParameters) {
		EXPECT_EQ(
			helpText("tool", nothing),
			R"(usage: tool nothing

Takes nothing.

  -h, --help  Show this help.
)"
		);
	}

	TEST(CliHelp, CommandList) {
		constexpr auto commands = std::array {
			CommandInfo { "stats", "Frame time percentiles of a capture." },
			CommandInfo { "convert", "Converts a capture." }
		};

		EXPECT_EQ(
			helpText("Heliogrim-Tool.Trace", commands),
			R"(usage: Heliogrim-Tool.Trace <command> [<args>]

  stats       Frame time percentiles of a capture.
  convert     Converts a capture.
  -h, --help  Show this help.
)"
		);
	}
}
