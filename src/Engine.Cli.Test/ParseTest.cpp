#include "pch.h"

/**/

#include <limits>
#include <tuple>
#include <type_traits>

#include "Sample.hpp"

import Engine.Cli;
import Engine.Common;
import Engine.Diagnostics;

using namespace hg::engine::cli;
using namespace hg;

namespace hg::test {
	namespace {
		struct ValueArgs {
			u8 byte = 1;
			s32 small = 0;
			u64 big = 1;
			f32 single = 0.F;
			f64 wide = 1.0;
			bool flag = false;
			Format format = Format::eText;
			Utf8String text;
			std::filesystem::path path;
		};

		constexpr auto values = command<ValueArgs>(
			"",
			"One option per type.",
			option<&ValueArgs::byte>("byte", "B.", range(1, 200)),
			option<&ValueArgs::small>("small", "S.", range(-5, 5)),
			option<&ValueArgs::big>("big", "B.", range(1, 10'000'000'000)),
			option<&ValueArgs::single>("single", "S.", range(-1.5, 1.5)),
			option<&ValueArgs::wide>("wide", "W.", range(-2.0, 2.0)),
			option<&ValueArgs::flag>("flag", "F."),
			option<&ValueArgs::format>("format", "F.", formats),
			option<&ValueArgs::text>("text", "T.", maxLength(3)),
			option<&ValueArgs::path>("path", "P.")
		);

		struct WidthArgs {
			u8 byte = 1;
			s32 small = 0;
			u64 big = 1;
			u32 word = 1;
		};

		constexpr auto widths = command<WidthArgs>(
			"",
			"Field types without a narrower range.",
			option<&WidthArgs::byte>("byte", "B."),
			option<&WidthArgs::small>("small", "S."),
			option<&WidthArgs::big>("big", "B."),
			option<&WidthArgs::word>("word", "W.")
		);

		// only `parse` can vouch for the values
		static_assert(not std::is_constructible_v<Parsed<WidthArgs>, WidthArgs, Vector<engine::diag::Diagnostic>>);

		struct ClampArgs {
			u32 n = 1;
			Utf8String name;
			s32 offset = 0;
			f64 wide = 1.0;
			f64 above = 3.0;
		};

		constexpr auto clamp = command<ClampArgs>(
			"",
			"Clamped.",
			option<&ClampArgs::n>("n", "N.", clamped(1, 10)),
			option<&ClampArgs::name>("name", "Name."),
			option<&ClampArgs::offset>("offset", "Offset.", clamped(-5, 5)),
			option<&ClampArgs::wide>("wide", "W.", clamped(-5.0, 5.0)),
			option<&ClampArgs::above>("above", "A.", clamped(1.0, 5.0))
		);

		struct NumberArgs {
			f64 n = 0.0;
			Optional<Utf8String> first;
		};

		constexpr auto numbers = command<NumberArgs>(
			"",
			"Negative numbers.",
			option<&NumberArgs::n>("n", "N."),
			positional<&NumberArgs::first>("first", "First.")
		);

		struct PipeArgs {
			InputPath in;
			Optional<InputPath> second;
			Optional<OutputPath> out;
			Optional<OutputPath> report;
			std::filesystem::path plain;
		};

		constexpr auto pipes = command<PipeArgs>(
			"",
			"Pipes.",
			option<&PipeArgs::in>("in", "I."),
			option<&PipeArgs::second>("second", "S."),
			option<&PipeArgs::out>("out", "O."),
			option<&PipeArgs::report>("report", "R."),
			option<&PipeArgs::plain>("plain", "P.")
		);

		struct StreamArgs {
			OutputPath out { {}, true };
			Optional<OutputPath> report;
		};

		constexpr auto streams = command<StreamArgs>(
			"",
			"A stream by default.",
			option<&StreamArgs::out>("out", "O."),
			option<&StreamArgs::report>("report", "R.")
		);

		struct ConditionArgs {
			bool a = false;
			bool b = false;
			bool c = false;
			bool left = false;
			bool right = false;
			Format format = Format::eText;
			Format other = Format::eJson;
			bool report = false;
			bool log = false;
			bool quiet = false;
		};

		constexpr auto conditions = command<ConditionArgs>(
			"",
			"Conditions.",
			option<&ConditionArgs::a>("a", "A.", needs<&ConditionArgs::b>),
			option<&ConditionArgs::b>("b", "B.", needs<&ConditionArgs::c>),
			option<&ConditionArgs::c>("c", "C."),
			option<&ConditionArgs::left>("left", "L.", conflicts<&ConditionArgs::right>),
			option<&ConditionArgs::right>("right", "R."),
			option<&ConditionArgs::format>("format", "F.", formats),
			option<&ConditionArgs::other>("other", "O.", formats),
			option<&ConditionArgs::report>("report", "R.", requiredIf<&ConditionArgs::format>(Format::eJson)),
			option<&ConditionArgs::log>("log", "L.", requiredIf<&ConditionArgs::other>(Format::eJson)),
			option<&ConditionArgs::quiet>("quiet", "Q.", needs<&ConditionArgs::other>)
		);

		struct CountArgs {
			Vector<u32> tags { 7 };
			Vector<u32> files;
		};

		constexpr auto counts = command<CountArgs>(
			"",
			"Counts.",
			option<&CountArgs::tags>("tag", "T.", count(0, 2)),
			positional<&CountArgs::files>("files", "F.", count(2, 3))
		);

		template <bool Bad_>
		struct BadDefaultArgs {
			u32 n = Bad_ ? 0 : 1;
		};

		template <bool Bad_>
		constexpr auto badDefault = command<BadDefaultArgs<Bad_>>("", "Bad.", option<&BadDefaultArgs<Bad_>::n>("n", "N.", range(1, 2)));

		template <bool Bad_>
		struct UnlistedDefaultArgs {
			SampleMode mode = Bad_ ? SampleMode::eFull : SampleMode::eFast;
		};

		constexpr std::array<Choice<SampleMode>, 1> fastOnly { { { "fast", SampleMode::eFast } } };

		template <bool Bad_>
		constexpr auto unlistedDefault = command<UnlistedDefaultArgs<Bad_>>(
			"",
			"Bad.",
			option<&UnlistedDefaultArgs<Bad_>::mode>("mode", "M.", fastOnly)
		);

		template <bool Bad_>
		struct SetFlagArgs {
			bool on = Bad_ ? true : false;
		};

		template <bool Bad_>
		constexpr auto setFlag = command<SetFlagArgs<Bad_>>("", "Bad.", option<&SetFlagArgs<Bad_>::on>("on", "On."));

		template <bool Bad_>
		struct NanRangeArgs {
			f64 n = Bad_ ? std::numeric_limits<f64>::quiet_NaN() : 1;
		};

		template <bool Bad_>
		constexpr auto nanRange = command<NanRangeArgs<Bad_>>("", "Bad.", option<&NanRangeArgs<Bad_>::n>("n", "N.", range(1, 2)));

		template <bool Bad_>
		struct NanClampArgs {
			f32 n = Bad_ ? std::numeric_limits<f32>::quiet_NaN() : 1;
		};

		template <bool Bad_>
		constexpr auto nanClamp = command<NanClampArgs<Bad_>>("", "Bad.", option<&NanClampArgs<Bad_>::n>("n", "N.", clamped(1, 2)));

		struct Case {
			std::vector<StringView> tokens;
			StringView expected;
		};

		/* "ok" or the key of the reported code */
		template <typename Command_>
		StringView outcome(ref<const Command_> command_, ref<const std::vector<StringView>> tokens_);

		template <typename Command_>
		void expectOutcomes(ref<const Command_> command_, ref<const std::vector<Case>> cases_);

		/* message and notes of the error */
		template <typename Command_>
		String explain(ref<const Command_> command_, ref<const std::vector<StringView>> tokens_);
	}

	TEST(CliParseValues, Numbers) {
		expectOutcomes(
			values,
			{
				{ { "--byte=12" }, "ok" },
				{ { "--byte=" }, "invalid-value" },
				{ { "--byte=12x" }, "invalid-value" },
				{ { "--byte= 1" }, "invalid-value" },
				{ { "--byte=256" }, "out-of-range" },
				{ { "--byte=-1" }, "invalid-value" },
				{ { "--byte=1" }, "ok" },
				{ { "--byte=200" }, "ok" },
				{ { "--byte=0" }, "out-of-range" },
				{ { "--byte=201" }, "out-of-range" },

				{ { "--small=3" }, "ok" },
				{ { "--small=" }, "invalid-value" },
				{ { "--small=12x" }, "invalid-value" },
				{ { "--small= 1" }, "invalid-value" },
				{ { "--small=2147483648" }, "out-of-range" },
				{ { "--small=-5" }, "ok" },
				{ { "--small=5" }, "ok" },
				{ { "--small=-6" }, "out-of-range" },
				{ { "--small=6" }, "out-of-range" },

				{ { "--big=12" }, "ok" },
				{ { "--big=" }, "invalid-value" },
				{ { "--big=12x" }, "invalid-value" },
				{ { "--big= 1" }, "invalid-value" },
				{ { "--big=18446744073709551616" }, "out-of-range" },
				{ { "--big=-1" }, "invalid-value" },
				{ { "--big=1" }, "ok" },
				{ { "--big=10000000000" }, "ok" },
				{ { "--big=0" }, "out-of-range" },
				{ { "--big=10000000001" }, "out-of-range" },

				{ { "--single=0.5" }, "ok" },
				{ { "--single=" }, "invalid-value" },
				{ { "--single=12x" }, "invalid-value" },
				{ { "--single= 1" }, "invalid-value" },
				{ { "--single=1e39" }, "out-of-range" },
				{ { "--single=nan" }, "invalid-value" },
				{ { "--single=inf" }, "invalid-value" },
				{ { "--single=-1.5" }, "ok" },
				{ { "--single=1.5" }, "ok" },
				{ { "--single=-1.5001" }, "out-of-range" },
				{ { "--single=1.5001" }, "out-of-range" },

				{ { "--wide=0.5" }, "ok" },
				{ { "--wide=" }, "invalid-value" },
				{ { "--wide=12x" }, "invalid-value" },
				{ { "--wide= 1" }, "invalid-value" },
				{ { "--wide=1e999" }, "out-of-range" },
				{ { "--wide=-1e999" }, "out-of-range" },
				{ { "--wide=1e-999" }, "ok" },
				{ { "--wide=nan" }, "invalid-value" },
				{ { "--wide=-inf" }, "invalid-value" },
				{ { "--wide=-2" }, "ok" },
				{ { "--wide=2" }, "ok" },
				{ { "--wide=-2.0001" }, "out-of-range" },
				{ { "--wide=2.0001" }, "out-of-range" },
			}
		);

		const auto result = parse(values, std::vector<StringView> { "--byte=200", "--small=-5", "--big=10000000000", "--single=.5" });
		ASSERT_TRUE(result.has_value());
		EXPECT_EQ(result->args().byte, 200);
		EXPECT_EQ(result->args().small, -5);
		EXPECT_EQ(result->args().big, 10'000'000'000ULL);
		EXPECT_EQ(result->args().single, 0.5F);
		EXPECT_EQ(result->args().wide, 1.0);
		EXPECT_TRUE(result->warnings().empty());

		const auto tiny = parse(values, std::vector<StringView> { "--wide=1e-999" });
		ASSERT_TRUE(tiny.has_value());
		EXPECT_EQ(tiny->args().wide, 0.0);
	}

	TEST(CliParseValues, ExtremesOfTheFieldTypes) {
		const auto low = parse(widths, std::vector<StringView> { "--byte=0", "--small=-2147483648", "--big=0" });
		ASSERT_TRUE(low.has_value());
		EXPECT_EQ(low->args().byte, std::numeric_limits<u8>::min());
		EXPECT_EQ(low->args().small, std::numeric_limits<s32>::min());
		EXPECT_EQ(low->args().big, std::numeric_limits<u64>::min());

		const auto high = parse(widths, std::vector<StringView> { "--byte=255", "--small=2147483647", "--big=18446744073709551615" });
		ASSERT_TRUE(high.has_value());
		EXPECT_EQ(high->args().byte, std::numeric_limits<u8>::max());
		EXPECT_EQ(high->args().small, std::numeric_limits<s32>::max());
		EXPECT_EQ(high->args().big, std::numeric_limits<u64>::max());

		expectOutcomes(
			widths,
			{
				{ { "--byte=256" }, "out-of-range" },
				{ { "--small=-2147483649" }, "out-of-range" },
				{ { "--small=2147483648" }, "out-of-range" },
				{ { "--big=18446744073709551616" }, "out-of-range" },
				{ { "--word=4294967296" }, "out-of-range" },
			}
		);

		// a range names its limits, a field without one those of its type
		EXPECT_NE(explain(values, { "--byte=256" }).find("allowed is 1 to 200"), String::npos);
		EXPECT_NE(explain(widths, { "--byte=256" }).find("allowed is 0 to 255"), String::npos);
	}

	TEST(CliParseValues, ErrorsNameTheLimits) {
		EXPECT_NE(explain(values, { "--byte=201" }).find("1 to 200"), String::npos);
		EXPECT_NE(explain(values, { "--text=abcd" }).find("at most 3 bytes"), String::npos);
		EXPECT_NE(explain(values, { "--format=xml" }).find("`text`, `json`"), String::npos);
		EXPECT_NE(explain(counts, { "1" }).find("2 to 3"), String::npos);
		EXPECT_NE(explain(counts, { "1", "2", "3", "4" }).find("2 to 3"), String::npos);
		EXPECT_NE(explain(counts, { "1", "2", "--tag=1", "--tag=2", "--tag=3" }).find("0 to 2"), String::npos);

		const auto clamped = parse(clamp, std::vector<StringView> { "--n=99" });
		ASSERT_TRUE(clamped.has_value());
		ASSERT_EQ(clamped->warnings().size(), 1);
		EXPECT_NE(clamped->warnings().front().message().find("1 to 10"), String::npos);
	}

	TEST(CliParseValues, FlagsEnumsTextAndPaths) {
		expectOutcomes(
			values,
			{
				{ { "--flag" }, "ok" },
				{ { "--flag=x" }, "unexpected-value" },
				{ { "--flag=" }, "unexpected-value" },
				{ { "--format=json" }, "ok" },
				{ { "--format=JSON" }, "invalid-value" },
				{ { "--format=" }, "invalid-value" },
				{ { "--format=1" }, "invalid-value" },
				{ { "--text=\xff" }, "invalid-value" },
				{ { "--text=\xed\xa0\x80" }, "invalid-value" },
				{ { "--text=" }, "ok" },
				{ { "--text=-" }, "ok" },
				{ { "--text=\xc3\xa9" }, "ok" },
				// the limit counts bytes
				{ { "--text=\xe6\x97\xa5\xc3\xa9" }, "out-of-range" },
				{ { "--text=abcd" }, "out-of-range" },
				{ { "--path=" }, "invalid-value" },
				{ { "--path=\xff" }, "invalid-value" },
			}
		);

		const auto result = parse(
			values,
			std::vector<StringView> { "--flag", "--format", "json", "--path", "trace_\xe6\x97\xa5\xe6\x9c\xac.hgtrace" }
		);
		ASSERT_TRUE(result.has_value());
		EXPECT_TRUE(result->args().flag);
		EXPECT_EQ(result->args().format, Format::eJson);
		EXPECT_EQ(result->args().path, std::filesystem::path { u8"trace_日本.hgtrace" });
	}

	TEST(CliParseClamp, SetsTheBoundAndWarns) {
		const auto result = parse(clamp, std::vector<StringView> { "--n=99" });
		ASSERT_TRUE(result.has_value());
		EXPECT_EQ(result->args().n, 10);
		ASSERT_EQ(result->warnings().size(), 1);

		const auto& warning = result->warnings().front();
		EXPECT_EQ(warning.code()->key, "value-clamped");
		EXPECT_EQ(warning.severity(), hg::engine::diag::Severity::eWarning);
		EXPECT_NE(warning.message().find("99"), String::npos);
		EXPECT_NE(warning.message().find("10"), String::npos);

		const auto low = parse(clamp, std::vector<StringView> { "--n=0" });
		ASSERT_TRUE(low.has_value());
		EXPECT_EQ(low->args().n, 1);
		ASSERT_EQ(low->warnings().size(), 1);
		EXPECT_EQ(low->warnings().front().code()->key, "value-clamped");

		// too small for the type is 0, the limits then decide
		const auto inside = parse(clamp, std::vector<StringView> { "--wide=1e-999" });
		ASSERT_TRUE(inside.has_value());
		EXPECT_EQ(inside->args().wide, 0.0);
		EXPECT_TRUE(inside->warnings().empty());

		const auto outside = parse(clamp, std::vector<StringView> { "--above=1e-999" });
		ASSERT_TRUE(outside.has_value());
		EXPECT_EQ(outside->args().above, 1.0);
		ASSERT_EQ(outside->warnings().size(), 1);
		EXPECT_EQ(outside->warnings().front().message(), "`--above`: 1e-999 is outside the limits of 1 to 5, using 1");

		// values the field type cannot hold saturate by sign and warn alike
		const auto above = parse(clamp, std::vector<StringView> { "--n=4294967296", "--offset=-2147483649" });
		ASSERT_TRUE(above.has_value());
		EXPECT_EQ(above->args().n, 10);
		EXPECT_EQ(above->args().offset, -5);
		ASSERT_EQ(above->warnings().size(), 2);
		EXPECT_EQ(above->warnings().front().code()->key, "value-clamped");
		EXPECT_EQ(above->warnings().front().message(), "`--n`: 4294967296 is outside the limits of 1 to 10, using 10");

		expectOutcomes(
			clamp,
			{
				{ { "--n=9x" }, "invalid-value" },
				{ { "--n=4294967296" }, "ok" },
				{ { "--offset=-2147483649" }, "ok" },
				{ { "--n=-1" }, "invalid-value" },
			}
		);
	}

	TEST(CliParseGrammar, TokensAndNames) {
		expectOutcomes(
			numbers,
			{
				{ { "--n=5" }, "ok" },
				{ { "--n", "5" }, "ok" },
				{ { "--n", "-5" }, "ok" },
				{ { "--n", "-.5" }, "ok" },
				{ { "--n" }, "missing-value" },
				{ { "--n", "-h" }, "missing-value" },
				{ { "--n", "--" }, "missing-value" },
				{ { "-x" }, "unknown-option" },
				{ { "-5" }, "unknown-option" },
				{ { "--x" }, "unknown-option" },
				{ { "a", "b" }, "unexpected-argument" },
				{ { "--n=1", "--n=1" }, "duplicate-option" },
			}
		);
		expectOutcomes(
			clamp,
			{
				{ { "--name", "--x" }, "missing-value" },
				{ { "--name=--x" }, "ok" },
			}
		);
		expectOutcomes(values, { { { "--flag", "--flag" }, "duplicate-option" } });

		const auto integral = parse(numbers, std::vector<StringView> { "--n", "-5" });
		ASSERT_TRUE(integral.has_value());
		EXPECT_EQ(integral->args().n, -5.0);

		const auto fraction = parse(numbers, std::vector<StringView> { "--n", "-.5" });
		ASSERT_TRUE(fraction.has_value());
		EXPECT_EQ(fraction->args().n, -0.5);

		for (const auto& tokens : { std::vector<StringView> { "x", "--n", "2" }, std::vector<StringView> { "--n", "2", "x" } }) {
			const auto mixed = parse(numbers, tokens);
			ASSERT_TRUE(mixed.has_value());
			EXPECT_EQ(mixed->args().n, 2.0);
			EXPECT_EQ(mixed->args().first, Utf8String { u8"x" });
		}

		const auto ended = parse(numbers, std::vector<StringView> { "--", "--n" });
		ASSERT_TRUE(ended.has_value());
		EXPECT_EQ(ended->args().first, Utf8String { u8"--n" });

		EXPECT_NE(explain(values, { "--formt=json" }).find("`--format`"), String::npos);
		EXPECT_EQ(explain(values, { "--zzzzzzzz" }).find("did you mean"), String::npos);
		EXPECT_EQ(explain(pipes, { "--zz" }).find("did you mean"), String::npos);
		EXPECT_EQ(explain(conditions, { "--zz" }).find("did you mean"), String::npos);
		EXPECT_NE(explain(pipes, { "--inn" }).find("`--in`"), String::npos);
	}

	TEST(CliParseCounts, LimitsTheNumberOfValues) {
		expectOutcomes(
			counts,
			{
				{ {}, "missing-argument" },
				{ { "1" }, "out-of-range" },
				{ { "1", "2" }, "ok" },
				{ { "1", "2", "3" }, "ok" },
				{ { "1", "2", "3", "4" }, "out-of-range" },
				{ { "1", "2", "--tag=1", "--tag=2" }, "ok" },
				{ { "1", "2", "--tag=1", "--tag=2", "--tag=3" }, "out-of-range" },
			}
		);

		const auto kept = parse(counts, std::vector<StringView> { "1", "2" });
		ASSERT_TRUE(kept.has_value());
		EXPECT_EQ(kept->args().tags, (Vector<u32> { 7 }));

		const auto replaced = parse(counts, std::vector<StringView> { "1", "2", "--tag=4", "--tag=5" });
		ASSERT_TRUE(replaced.has_value());
		EXPECT_EQ(replaced->args().tags, (Vector<u32> { 4, 5 }));
		EXPECT_EQ(replaced->args().files, (Vector<u32> { 1, 2 }));
	}

	TEST(CliParsePipes, StandardStreams) {
		const auto result = parse(pipes, std::vector<StringView> { "--in", "-", "--out=-" });
		ASSERT_TRUE(result.has_value());
		EXPECT_TRUE(result->args().in.standard);
		ASSERT_TRUE(result->args().out.has_value());
		EXPECT_TRUE(result->args().out->standard);

		const auto file = parse(pipes, std::vector<StringView> { "--in=./-" });
		ASSERT_TRUE(file.has_value());
		EXPECT_FALSE(file->args().in.standard);
		EXPECT_EQ(file->args().in.path, std::filesystem::path { "./-" });

		expectOutcomes(
			pipes,
			{
				{ { "--plain", "-" }, "not-a-pipe-parameter" },
				{ { "--in=-", "--second=-" }, "duplicate-stream" },
				{ { "--in=-", "--out=-" }, "ok" },
				{ { "--out=-", "--report=-" }, "duplicate-stream" },
			}
		);
		EXPECT_NE(explain(pipes, { "--plain=-" }).find("./-"), String::npos);
	}

	TEST(CliParsePipes, DefaultStreamsCount) {
		expectOutcomes(
			streams,
			{
				{ {}, "ok" },
				{ { "--report=-" }, "duplicate-stream" },
				{ { "--out=file", "--report=-" }, "ok" },
				{ { "--report=-", "--out=file" }, "ok" },
				// a token error still wins
				{ { "--report=-", "--nope" }, "unknown-option" },
			}
		);

		const auto taken = explain(streams, { "--report=-" });
		EXPECT_NE(taken.find("--out"), String::npos) << taken;
		EXPECT_NE(taken.find("--report"), String::npos) << taken;
	}

	TEST(CliParseConditions, NeedsConflictsAndRequiredIf) {
		expectOutcomes(
			conditions,
			{
				{ { "--log", "--a" }, "missing-requirement" },
				{ { "--log", "--a", "--b" }, "missing-requirement" },
				{ { "--log", "--a", "--b", "--c" }, "ok" },
				{ { "--log", "--left", "--right" }, "conflicting-options" },
				{ { "--log", "--right", "--left" }, "conflicting-options" },
				{ { "--log", "--format=json" }, "missing-argument" },
				{ { "--log", "--format=json", "--report" }, "ok" },
				{ {}, "missing-argument" },
				{ { "--other=text" }, "ok" },
				{ { "--log", "--quiet" }, "missing-requirement" },
				{ { "--log", "--quiet", "--other=json" }, "ok" },
			}
		);
		EXPECT_NE(explain(conditions, { "--log", "--a" }).find("`--b`"), String::npos);
		EXPECT_NE(explain(conditions, { "--log", "--a", "--b" }).find("`--c`"), String::npos);
		EXPECT_NE(explain(conditions, {}).find("`--log`"), String::npos);
	}

	TEST(CliParseOrder, FirstTokenErrorThenConditions) {
		expectOutcomes(
			values,
			{
				{ { "--byte=x", "--nope" }, "invalid-value" },
				{ { "--nope", "--byte=x" }, "unknown-option" },
			}
		);
		expectOutcomes(conditions, { { { "--a", "--nope" }, "unknown-option" } });
	}

	TEST(CliParseOddInput, NeverEchoesControlBytes) {
		EXPECT_EQ(outcome(values, {}), "ok");
		EXPECT_EQ(outcome(values, { StringView {} }), "unexpected-argument");
		EXPECT_EQ(outcome(values, { "" }), "unexpected-argument");
		EXPECT_EQ(outcome(values, { "--=" }), "unknown-option");
		EXPECT_EQ(outcome(values, { "=" }), "unexpected-argument");
		EXPECT_EQ(outcome(values, { "--" }), "ok");
		EXPECT_EQ(outcome(numbers, { "=" }), "ok");
		EXPECT_EQ(outcome(numbers, { "--" }), "ok");
		EXPECT_EQ(outcome(numbers, { StringView {} }), "ok");
		EXPECT_EQ(outcome(numbers, { "" }), "ok");
		EXPECT_EQ(outcome(numbers, { "--=" }), "unknown-option");

		const auto escape = explain(values, { "--\x1b[31m" });
		EXPECT_NE(escape.find("\\x1B"), String::npos);
		EXPECT_EQ(escape.find('\x1b'), String::npos);

		EXPECT_NE(explain(values, { "--a\x7f\n" }).find("--a\\x7F\\x0A"), String::npos);
		EXPECT_NE(explain(values, { "--\xc2\x9b" }).find("--\\xC2\\x9B"), String::npos);
		EXPECT_NE(explain(values, { "--\xff\xc3" }).find("--\\xFF\\xC3"), String::npos);
		EXPECT_NE(explain(values, { "--\xc3\xa9" }).find("--\xc3\xa9"), String::npos);
		EXPECT_NE(explain(values, { "--\xf0\x9f\x98\x80" }).find("--\xf0\x9f\x98\x80"), String::npos);
		EXPECT_NE(explain(values, { "--\xf0\x9f" }).find("--\\xF0\\x9F"), String::npos);
		// a U+FFFD of the input is text, not a decoding error
		EXPECT_NE(explain(values, { "--\xef\xbf\xbd" }).find("--\xef\xbf\xbd"), String::npos);
		EXPECT_NE(explain(values, { "--byte=\x1b" }).find("\\x1B"), String::npos);
		EXPECT_NE(explain(values, { "\x1b" }).find("\\x1B"), String::npos);

		const auto huge = String(1 << 20, 'a');
		const auto option = "--" + huge;
		EXPECT_EQ(outcome(values, { option }), "unknown-option");
		EXPECT_EQ(outcome(numbers, { "--n", huge }), "invalid-value");
	}

	TEST(CliParseLifetime, TextDoesNotPointIntoTheTokens) {
		auto buffer = String { "--title=keep--config=c.ini--tag=ab" };
		const auto view = StringView { buffer };
		const auto result = parse(sample, std::vector<StringView> { "in", view.substr(0, 12), view.substr(12, 14), view.substr(26) });
		ASSERT_TRUE(result.has_value());

		std::ranges::fill(buffer, '#');
		EXPECT_EQ(result->args().title, u8"keep");
		EXPECT_EQ(result->args().config, std::filesystem::path { "c.ini" });
		EXPECT_EQ(result->args().tags, (Vector<Utf8String> { u8"ab" }));
		EXPECT_EQ(result->args().in.path, std::filesystem::path { "in" });
	}

	TEST(CliParseHelp, WantsHelp) {
		EXPECT_TRUE(wantsHelp(std::vector<StringView> { "--name", "-h" }));
		EXPECT_TRUE(wantsHelp(std::vector<StringView> { "--bad", "--help" }));
		EXPECT_FALSE(wantsHelp(std::vector<StringView> { "--", "-h" }));
		EXPECT_FALSE(wantsHelp(std::vector<StringView> { "--name=-h" }));
		EXPECT_FALSE(wantsHelp({}));
	}

	TEST(CliParseDeathTest, DefaultOutsideItsLimits) {
		EXPECT_EQ(outcome(badDefault<false>, {}), "ok");
		EXPECT_DEATH(std::ignore = parse(badDefault<true>, {}), "");
	}

	TEST(CliParseDeathTest, EnumDefaultOutsideItsChoices) {
		EXPECT_EQ(outcome(unlistedDefault<false>, {}), "ok");
		EXPECT_DEATH(std::ignore = parse(unlistedDefault<true>, {}), "");
	}

	TEST(CliParseDeathTest, FlagSetByDefault) {
		EXPECT_EQ(outcome(setFlag<false>, {}), "ok");
		EXPECT_DEATH(std::ignore = parse(setFlag<true>, {}), "");
	}

	TEST(CliParseDeathTest, NanDefaultWithRange) {
		EXPECT_EQ(outcome(nanRange<false>, {}), "ok");
		EXPECT_DEATH(std::ignore = parse(nanRange<true>, {}), "");
	}

	TEST(CliParseDeathTest, NanDefaultWithClamp) {
		EXPECT_EQ(outcome(nanClamp<false>, {}), "ok");
		EXPECT_DEATH(std::ignore = parse(nanClamp<true>, {}), "");
	}

	/**/

	namespace {
		template <typename Command_>
		StringView outcome(ref<const Command_> command_, ref<const std::vector<StringView>> tokens_) {
			const auto result = parse(command_, tokens_);
			return result.has_value() ? StringView { "ok" } : result.error().code()->key;
		}

		template <typename Command_>
		void expectOutcomes(ref<const Command_> command_, ref<const std::vector<Case>> cases_) {
			for (const auto& entry : cases_) {
				auto joined = String {};
				for (const auto token : entry.tokens) {
					joined.append(token).push_back(' ');
				}
				EXPECT_EQ(outcome(command_, entry.tokens), entry.expected) << joined;
			}
		}

		template <typename Command_>
		String explain(ref<const Command_> command_, ref<const std::vector<StringView>> tokens_) {
			const auto result = parse(command_, tokens_);
			if (result.has_value()) {
				return {};
			}

			auto text = result.error().message();
			for (const auto& note : result.error().notes()) {
				text.append("\n").append(note);
			}
			return text;
		}
	}
}
