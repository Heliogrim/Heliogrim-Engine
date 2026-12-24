/**
 * Fuzz target for the argument parser of Engine.Cli, run against the `sample` command of Engine.Cli.Test.
 *
 * The input is split at NUL into tokens. The oracle restates the limits and conditions of that command by hand, so that
 * it cannot share a bug with the parser.
 */

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <initializer_list>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <Engine.Cli.Test/Sample.hpp>
#include <Engine.Common/String/Utf8String.hpp>

import Engine.Cli;
import Engine.Common;
import Engine.Diagnostics;

using namespace hg;
using namespace hg::engine;

namespace {

	/*
	 * How often the input reached the success checks, and per option with a value which is neither the seed's nor the
	 * default; a run that never does proves little.
	 */
	struct Tally {
		unsigned long long total = 0;
		unsigned long long parsed = 0;

		unsigned long long threads = 0;
		unsigned long long offset = 0;
		unsigned long long scale = 0;
		unsigned long long limit = 0;
		unsigned long long title = 0;
		unsigned long long config = 0;
		unsigned long long report = 0;
		unsigned long long tags = 0;

		~Tally() {
			std::printf("parsed=%llu of %llu\n", parsed, total);
			std::printf(
				"other values: threads=%llu offset=%llu scale=%llu limit=%llu title=%llu config=%llu report=%llu tag=%llu\n",
				threads,
				offset,
				scale,
				limit,
				title,
				config,
				report,
				tags
			);
		}
	} tally;

	/* the tokens as the grammar reads them, only meant for a command line which parsed */
	struct Line {
		Vector<StringView> positionals;
		/* name without `--`, and the value; a flag has none */
		Vector<std::pair<StringView, StringView>> options;

		[[nodiscard]] Vector<StringView> values(const StringView name_) const {
			auto found = Vector<StringView> {};
			for (const auto& [name, value] : options) {
				if (name == name_) {
					found.push_back(value);
				}
			}
			return found;
		}
	};

	struct Outcome {
		bool ok;
		/* error code, empty on success */
		String code;
		/* rendered error or warnings */
		String text;
		/* all fields on success */
		String values;

		bool operator==(const Outcome&) const = default;
	};

	/* not an assert: the oracle has to hold in every build */
	void require(const bool holds_, const ptr<const char> what_);

	[[nodiscard]] Line walk(const std::span<const StringView> tokens_);

	[[nodiscard]] bool isUtf8(const StringView text_);

	void checkText(ref<const Utf8String> value_, const StringView raw_, const size_t maxLength_);

	void checkPath(ref<const std::filesystem::path> value_, const StringView raw_);

	/* an accepted clamped value may exceed s64, it then saturates by its sign */
	[[nodiscard]] s64 saturated(const StringView raw_);

	/* rendered text, which must neither be empty nor carry a control character besides the line breaks */
	[[nodiscard]] String checkedText(ref<const diag::Diagnostic> diagnostic_);

	[[nodiscard]] bool isListedCode(ref<const diag::Diagnostic> diagnostic_);

	/* compares every field with its token and returns whether `offset` had to be clamped */
	[[nodiscard]] bool checkValues(ref<const test::SampleArgs> args_, const std::span<const StringView> tokens_);

	/* every field, so that two results can be compared */
	[[nodiscard]] String dump(ref<const test::SampleArgs> args_);

	void count(ref<const test::SampleArgs> args_);

	/* parses once and checks everything which holds for that result on its own */
	[[nodiscard]] Outcome parseChecked(const std::span<const StringView> tokens_, const bool counted_);

	[[nodiscard]] Outcome parseTwice(const std::span<const StringView> tokens_, const bool counted_);

	/* command lines which mutation hardly builds; `code_` is empty for one which has to parse */
	void expect(const StringView code_, const std::initializer_list<StringView> tokens_);

	void checkFixed();

	/* InputPath or OutputPath */
	template <typename Pipe_>
	void checkPipe(ref<const Pipe_> value_, const StringView raw_);

	template <typename Value_>
	[[nodiscard]] Value_ number(const StringView raw_);
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* const data_, const size_t size_) {
	static const auto fixed = (checkFixed(), true);
	static_cast<void>(fixed);

	const auto input = std::string_view { reinterpret_cast<ptr<const char>>(data_), size_ };

	/* the input size bounds the number of tokens */
	auto tokens = Vector<StringView> {};
	for (auto begin = size_t { 0 }; not input.empty();) {
		const auto end = input.find('\0', begin);
		tokens.push_back(input.substr(begin, end - begin));
		if (end == std::string_view::npos) {
			break;
		}

		begin = end + 1;
	}

	const auto optionsEnd = std::ranges::find(tokens, StringView { "--" });
	const auto asksHelp = std::ranges::any_of(tokens.begin(), optionsEnd, [](const StringView token_) {
		return token_ == "-h" || token_ == "--help";
	});
	require(cli::wantsHelp(tokens) == asksHelp, "wantsHelp disagrees");

	const auto first = parseTwice(tokens, true);

	++tally.total;
	tally.parsed += first.ok;
	return 0;
}

extern "C" size_t HgFuzzSeed(uint8_t* const out_, const size_t cap_) {
	/*
	 * `--limit` conflicts with `--offset`, so it stands behind `--` as an extra path: a mutation which drops the `--`
	 * turns it into the option.
	 */
	static constexpr char seed[] =
		"in.hgtrace\0out.json\0extra\0--verbose\0--threads=4\0--offset\0-5\0--scale=0.5\0--format=json\0--mode=full\0"
		"--title=run\0--config=c.ini\0--report=r.json\0--tag=a\0--tag=b\0--\0--limit=2.5";

	const auto size = std::min(sizeof(seed) - 1, cap_);
	std::memcpy(out_, seed, size);
	return size;
}

/**/

namespace {
	void require(const bool holds_, const ptr<const char> what_) {
		if (not holds_) {
			std::fprintf(stderr, "cli fuzz: %s\n", what_);
			std::abort();
		}
	}

	Line walk(const std::span<const StringView> tokens_) {
		static constexpr auto valued = std::array<StringView, 10> {
			"threads", "offset", "scale", "limit", "format", "mode", "title", "config", "report", "tag"
		};

		auto line = Line {};
		auto ended = false;
		for (auto i = size_t { 0 }; i < tokens_.size(); ++i) {
			const auto token = tokens_[i];
			if (not ended && token == "--") {
				ended = true;

			} else if (ended || token.size() < 2 || token.front() != '-') {
				line.positionals.push_back(token);

			} else {
				require(token.starts_with("--"), "single dash option was accepted");
				const auto split = token.find('=');
				const auto name = token.substr(2, split == StringView::npos ? split : split - 2);
				if (name == "verbose") {
					require(split == StringView::npos, "flag with a value was accepted");
					line.options.emplace_back(name, StringView {});
					continue;
				}

				require(std::ranges::find(valued, name) != valued.end(), "unknown option was accepted");
				if (split != StringView::npos) {
					line.options.emplace_back(name, token.substr(split + 1));
					continue;
				}

				require(++i < tokens_.size(), "option without a value was accepted");
				const auto value = tokens_[i];
				require(
					value.size() < 2 || value[0] != '-' || value[1] == '.' || (value[1] >= '0' && value[1] <= '9'),
					"option was accepted as a value"
				);
				line.options.emplace_back(name, value);
			}
		}
		return line;
	}

	bool isUtf8(const StringView text_) {
		for (auto i = size_t { 0 }; i < text_.size();) {
			const auto lead = static_cast<unsigned char>(text_[i++]);
			if (lead < 0x80) {
				continue;
			}

			if (lead < 0xC2 || lead > 0xF4) {
				return false;
			}

			/* the second byte is narrower where it would give an overlong form, a surrogate or too high a value */
			auto low = lead == 0xE0 ? 0xA0 : lead == 0xF0 ? 0x90 : 0x80;
			auto high = lead == 0xED ? 0x9F : lead == 0xF4 ? 0x8F : 0xBF;
			for (auto rest = lead < 0xE0 ? 1 : lead < 0xF0 ? 2 : 3; rest > 0; --rest, ++i) {
				if (i == text_.size()) {
					return false;
				}

				const auto byte = static_cast<unsigned char>(text_[i]);
				if (byte < low || byte > high) {
					return false;
				}

				low = 0x80;
				high = 0xBF;
			}
		}
		return true;
	}

	void checkText(ref<const Utf8String> value_, const StringView raw_, const size_t maxLength_) {
		require(isUtf8(raw_), "text is not UTF-8");
		require(raw_.size() <= maxLength_, "text is too long");
		require(toByteString(value_) == raw_, "text differs from the token");
	}

	void checkPath(ref<const std::filesystem::path> value_, const StringView raw_) {
		require(not raw_.empty() && raw_ != "-", "empty path or a stream as a path");
		require(isUtf8(raw_), "path is not UTF-8");
		require(toByteString(value_.u8string()) == raw_, "path differs from the token");
	}

	s64 saturated(const StringView raw_) {
		auto value = s64 { 0 };
		const auto* const end = raw_.data() + raw_.size();
		const auto [last, error] = std::from_chars(raw_.data(), end, value);
		if (error == std::errc::result_out_of_range && last == end) {
			return raw_.starts_with('-') ? std::numeric_limits<s64>::min() : std::numeric_limits<s64>::max();
		}

		return number<s64>(raw_);
	}

	String checkedText(ref<const diag::Diagnostic> diagnostic_) {
		require(not diagnostic_.empty(), "empty diagnostic");
		require(not diagnostic_.message().empty(), "empty message");

		const auto text = diag::render(diagnostic_);
		require(not text.empty(), "empty rendered text");

		for (auto i = size_t { 0 }; i < text.size(); ++i) {
			const auto byte = static_cast<unsigned char>(text[i]);
			require(byte == '\n' || (byte >= 0x20 && byte != 0x7F), "control byte in rendered text");

			const auto next = i + 1 < text.size() ? static_cast<unsigned char>(text[i + 1]) : 0;
			require(byte != 0xC2 || next < 0x80 || next > 0x9F, "C1 control in rendered text");
		}
		return text;
	}

	bool isListedCode(ref<const diag::Diagnostic> diagnostic_) {
		const auto code = diagnostic_.code();
		return code != nullptr && std::ranges::any_of(cli::codes::table, [code](ref<const diag::DiagnosticCodeInfo> info_) {
			return info_.key == code->key && info_.code.number == code->code.number && info_.code.domain == code->code.domain;
		});
	}

	bool checkValues(ref<const test::SampleArgs> args_, const std::span<const StringView> tokens_) {
		const auto line = walk(tokens_);

		/* a single option is given at most once */
		const auto single = [&line](const StringView name_) -> Opt<StringView> {
			const auto found = line.values(name_);
			require(found.size() <= 1, "single option given twice");
			return found.empty() ? Opt<StringView> {} : Opt<StringView> { found.front() };
		};

		/**/

		const auto& positionals = line.positionals;
		require(not positionals.empty() && positionals.size() <= 6, "positional count");
		checkPipe(args_.in, positionals[0]);
		require(args_.out.has_value() == (positionals.size() > 1), "out presence differs from the tokens");
		if (args_.out) {
			checkPipe(*args_.out, positionals[1]);
		}
		require(args_.extra.size() + 2 == std::max<size_t>(positionals.size(), 2), "extra count differs from the tokens");
		for (auto i = size_t { 0 }; i < args_.extra.size(); ++i) {
			checkPath(args_.extra[i], positionals[i + 2]);
		}

		/**/

		require(args_.verbose == single("verbose").has_value(), "verbose differs from the tokens");

		const auto threads = single("threads");
		const auto threadCount = threads ? number<u32>(*threads) : 1;
		require(threadCount >= 1 && threadCount <= 64, "threads outside 1..64");
		require(args_.threads == threadCount, "threads differs from the token");

		const auto offset = single("offset");
		const auto wanted = offset ? saturated(*offset) : 0;
		require(args_.offset == std::clamp<s64>(wanted, -100, 100), "offset differs from the clamped token");

		const auto scale = single("scale");
		const auto factor = scale ? number<f32>(*scale) : 1.F;
		require(factor >= 0.F && factor <= 10.F, "scale outside 0..10");
		require(args_.scale == factor, "scale differs from the token");

		const auto limit = single("limit");
		require(args_.limit.has_value() == limit.has_value(), "limit presence differs from the tokens");
		require(not limit || *args_.limit == number<f64>(*limit), "limit differs from the token");

		const auto format = single("format");
		require(not format || *format == "text" || *format == "json", "unknown format was accepted");
		const auto json = format == StringView { "json" };
		require(args_.format == (json ? cli::Format::eJson : cli::Format::eText), "format differs from the token");

		const auto mode = single("mode");
		require(not mode || *mode == "fast" || *mode == "full", "unknown mode was accepted");
		require(
			args_.mode == (mode == StringView { "full" } ? test::SampleMode::eFull : test::SampleMode::eFast),
			"mode differs from the token"
		);

		const auto title = single("title");
		require(title.has_value(), "title is missing");
		checkText(args_.title, *title, 64);

		const auto tags = line.values("tag");
		require(tags.size() <= 8, "more than 8 tags");
		require(args_.tags.size() == tags.size(), "tag count differs from the tokens");
		for (auto i = size_t { 0 }; i < tags.size(); ++i) {
			checkText(args_.tags[i], tags[i], 16);
		}

		/* `config` needs `title` is covered by `title` being required */
		const auto config = single("config");
		if (config) {
			checkPath(args_.config, *config);

		} else {
			require(args_.config.empty(), "config without a token");
		}

		const auto report = single("report");
		require(args_.report.has_value() == report.has_value(), "report presence differs from the tokens");
		if (report) {
			checkPipe(*args_.report, *report);
		}

		/**/

		require(not limit || not offset, "limit with offset");
		require(not json || report, "json without report");
		require(
			(args_.out && args_.out->standard) + (args_.report && args_.report->standard) <= 1,
			"stdout is used twice"
		);

		return wanted < -100 || wanted > 100;
	}

	String dump(ref<const test::SampleArgs> args_) {
		auto text = String {};
		const auto add = [&text](ref<const String> field_) {
			text += field_;
			text += '\0';
		};
		const auto addPipe = [&add](const auto& pipe_) {
			add(pipe_.standard ? "stream" : "path");
			add(toByteString(pipe_.path.u8string()));
		};

		addPipe(args_.in);
		add(args_.out ? "out" : "no out");
		if (args_.out) {
			addPipe(*args_.out);
		}
		add(std::format("{}", args_.extra.size()));
		for (const auto& path : args_.extra) {
			add(toByteString(path.u8string()));
		}
		add(std::format(
			"{} {} {} {} {} {}",
			args_.verbose,
			args_.threads,
			args_.offset,
			args_.scale,
			static_cast<int>(args_.format),
			static_cast<int>(args_.mode)
		));
		add(args_.limit ? std::format("{}", *args_.limit) : String { "no limit" });
		add(toByteString(args_.title));
		add(toByteString(args_.config.u8string()));
		add(args_.report ? "report" : "no report");
		if (args_.report) {
			addPipe(*args_.report);
		}
		for (const auto& tag : args_.tags) {
			add(toByteString(tag));
		}
		return text;
	}

	void count(ref<const test::SampleArgs> args_) {
		tally.threads += args_.threads != 1 && args_.threads != 4;
		tally.offset += args_.offset != 0 && args_.offset != -5;
		tally.scale += args_.scale != 1.F && args_.scale != 0.5F;
		tally.limit += args_.limit.has_value();
		tally.title += toByteString(args_.title) != "run";
		tally.config += not args_.config.empty() && toByteString(args_.config.u8string()) != "c.ini";
		tally.report += args_.report && toByteString(args_.report->path.u8string()) != "r.json";
		tally.tags += not args_.tags.empty() &&
			not(args_.tags.size() == 2 && toByteString(args_.tags[0]) == "a" && toByteString(args_.tags[1]) == "b");
	}

	Outcome parseChecked(const std::span<const StringView> tokens_, const bool counted_) {
		const auto result = cli::parse(test::sample, tokens_);
		if (not result.has_value()) {
			require(isListedCode(result.error()), "error code is not in the table");
			return { false, String { result.error().code()->key }, checkedText(result.error()), {} };
		}

		const auto clamped = checkValues(result->args(), tokens_);
		if (counted_) {
			count(result->args());
		}

		auto text = String {};
		require(result->warnings().size() == (clamped ? 1u : 0u), "clamp without exactly one warning, or the reverse");
		for (const auto& warning : result->warnings()) {
			require(isListedCode(warning) && warning.code()->key == "value-clamped", "unexpected warning code");
			text += checkedText(warning);
		}
		return { true, {}, text, dump(result->args()) };
	}

	Outcome parseTwice(const std::span<const StringView> tokens_, const bool counted_) {
		auto first = parseChecked(tokens_, counted_);
		require(parseChecked(tokens_, false) == first, "the same tokens gave another outcome");
		return first;
	}

	void expect(const StringView code_, const std::initializer_list<StringView> tokens_) {
		const auto outcome = parseTwice(std::span { tokens_.begin(), tokens_.size() }, false);
		require(outcome.code == code_, "fixed command line gave another outcome");
	}

	void checkFixed() {
		const auto a16 = String(16, 'a');
		const auto a17 = "--tag=" + String(17, 'a');
		const auto tag16 = "--tag=" + a16;
		const auto title64 = "--title=" + String(64, 'a');
		const auto title65 = "--title=" + String(65, 'a');

		expect("", { "in", "--title=t", "--limit=2.5" });
		expect("", { "in", "--title=t", "--offset=200" });
		expect("", { "in", "--title=t", "--offset=-200" });
		expect("", { "in", "--title=t", "--offset=99999999999999999999" });
		expect("", { "in", "--title=t", "--offset", "-100" });
		expect("", { "in", "--title=t", "--offset=100" });
		expect("", { "-", "--title=t" });
		expect("", { "in", "--title=t", "--format=json", "--report=-" });
		expect("", { "in", "--title=t", "--format=text" });
		expect("", { "in", "--title=t", "--threads=1" });
		expect("", { "in", "--title=t", "--threads", "64" });
		expect("", { "in", "--title=t", "--scale=0" });
		expect("", { "in", "--title=t", "--scale=10" });
		expect("", { "in", title64 });
		expect("", { "in", "--title=t", tag16 });
		expect("", {
			"in", "--title=t", "--tag=1", "--tag=2", "--tag=3", "--tag=4", "--tag=5", "--tag=6", "--tag=7", "--tag=8"
		});
		expect("", { "in", "out", "e1", "e2", "e3", "e4", "--title=t" });

		expect("out-of-range", { "in", "--title=t", "--threads=0" });
		expect("out-of-range", { "in", "--title=t", "--threads=65" });
		expect("out-of-range", { "in", "--title=t", "--threads=4294967296" });
		expect("out-of-range", {
			"in", "--title=t", "--tag=1", "--tag=2", "--tag=3", "--tag=4", "--tag=5", "--tag=6", "--tag=7", "--tag=8",
			"--tag=9"
		});
		expect("out-of-range", { "in", title65 });
		expect("out-of-range", { "in", "--title=t", a17 });
		expect("out-of-range", { "in", "out", "e1", "e2", "e3", "e4", "e5", "--title=t" });
		expect("missing-argument", { "in", "--title=t", "--format=json" });
		expect("conflicting-options", { "in", "--title=t", "--limit=2.5", "--offset=1" });
	}

	template <typename Pipe_>
	void checkPipe(ref<const Pipe_> value_, const StringView raw_) {
		require(value_.standard == (raw_ == "-"), "stream flag differs from the token");
		if (value_.standard) {
			require(value_.path.empty(), "path beside a stream");

		} else {
			checkPath(value_.path, raw_);
		}
	}

	template <typename Value_>
	[[nodiscard]] Value_ number(const StringView raw_) {
		auto value = Value_ {};
		const auto* const end = raw_.data() + raw_.size();
		const auto [last, error] = std::from_chars(raw_.data(), end, value);
		require(error == std::errc {} && last == end, "accepted value is no number");
		if constexpr (std::floating_point<Value_>) {
			require(std::isfinite(value), "accepted value is not finite");
		}
		return value;
	}
}
