// Built only by the `Engine.Cli.Rejects.*` ctests: every `HG_CASE` must fail to compile.
//  `.cxx` keeps it out of the test executable's source glob.
import Engine.Cli;
import Engine.Common;
import Engine.Diagnostics;

using namespace hg::engine::cli;
using namespace hg;

namespace diag = hg::engine::diag;

namespace {
	enum class Mode : u8 {
		eOne,
		eTwo
	};

	struct Args {
		u32 a = 0;
		u32 b = 0;
		u32 c = 0;
		Optional<u32> maybe;
		Vector<u32> many;
		long double wide = 0;
		Mode mode = Mode::eOne;
		f32 ratio = 0.F;
		bool flag = false;
		Utf8String text;
		Optional<bool> maybeFlag;
	};

	#if HG_CASE == 1
	constexpr auto bad = command<Args>("bad", "Option name.", option<&Args::a>("Not_Kebab", "A."));
	#elif HG_CASE == 2
	constexpr auto bad = command<Args>("bad", "Same name.", option<&Args::a>("same", "A."), option<&Args::b>("same", "B."));
	#elif HG_CASE == 3
	constexpr auto bad = command<Args>("bad", "Same member.", option<&Args::a>("first", "A."), option<&Args::a>("second", "A."));
	#elif HG_CASE == 4
	constexpr auto bad = command<Args>("bad", "Unknown member.", option<&Args::a>("a", "A.", needs<&Args::b>));
	#elif HG_CASE == 5
	constexpr auto bad = command<Args>(
		"bad",
		"Chain against itself.",
		option<&Args::a>("a", "A.", needs<&Args::b>, conflicts<&Args::c>),
		option<&Args::b>("b", "B.", needs<&Args::c>),
		option<&Args::c>("c", "C.")
	);
	#elif HG_CASE == 6
	constexpr auto bad = command<Args>("bad", "Order.", positional<&Args::maybe>("maybe", "M."), positional<&Args::a>("a", "A."));
	#elif HG_CASE == 7
	constexpr auto bad = command<Args>(
		"bad",
		"Order.",
		positional<&Args::many>("many", "M.", count(0, 4)),
		positional<&Args::maybe>("maybe", "M.")
	);
	#elif HG_CASE == 8
	constexpr auto bad = command<Args>("bad", "Limits.", option<&Args::a>("a", "A.", range(10, 1)));
	#elif HG_CASE == 9
	constexpr auto bad = command<Args>("bad", "Text rule on a number.", option<&Args::a>("a", "A.", maxLength(4)));
	#elif HG_CASE == 10
	constexpr auto bad = command<Args>("bad", "Field type.", option<&Args::wide>("wide", "W."));
	#elif HG_CASE == 11
	constexpr auto bad = command<Args>(
		"bad",
		"No choices.",
		option<&Args::mode>("mode", "M.", std::array<Choice<Mode>, 0> {})
	);
	#elif HG_CASE == 12
	constexpr auto bad = command<Args>(
		"bad",
		"Same choice.",
		option<&Args::mode>("mode", "M.", std::array<Choice<Mode>, 2> { { { "one", Mode::eOne }, { "one", Mode::eTwo } } })
	);
	#elif HG_CASE == 13
	constexpr auto bad = command<Args>(
		"bad",
		"Choice name.",
		option<&Args::mode>("mode", "M.", std::array<Choice<Mode>, 1> { { { "A b", Mode::eOne } } })
	);
	#elif HG_CASE == 14
	constexpr auto bad = command<Args>(
		"bad",
		"Bound.",
		option<&Args::ratio>("ratio", "R.", range(0.0, 1e300))
	);
	#elif HG_CASE == 15
	constexpr auto bad = command<Args>(
		"bad",
		"Two limits.",
		option<&Args::a>("a", "A.", range(0, 1), clamped(0, 1))
	);
	#elif HG_CASE == 16
	constexpr auto bad = command<Args>(
		"bad",
		"Never given.",
		option<&Args::many>("many", "M.", count(0, 0))
	);
	#elif HG_CASE == 17
	constexpr auto bad = command<Args>(
		"bad",
		"No count.",
		option<&Args::many>("many", "M.")
	);
	#elif HG_CASE == 18
	constexpr auto bad = command<Args>(
		"bad",
		"No list.",
		option<&Args::mode>("mode", "M.")
	);
	#elif HG_CASE == 19
	constexpr auto bad = command<Args>(
		"bad",
		"Always given.",
		option<&Args::many>("many", "M.", count(1, 4)), option<&Args::a>("a", "A.", conflicts<&Args::many>)
	);
	#elif HG_CASE == 20
	constexpr auto bad = command<Args>(
		"bad",
		"Negative count.",
		option<&Args::many>("many", "M.", count(0, -1))
	);
	#elif HG_CASE == 21
	constexpr auto bad = command<Args>(
		"bad",
		"Enum range.",
		option<&Args::mode>(
			"mode",
			"M.",
			std::array<Choice<Mode>, 1> { { { "one", Mode::eOne } } },
			range(Mode::eOne, Mode::eTwo)
		)
	);
	#elif HG_CASE == 22
	constexpr auto bad = command<Args>("bad", "Bool clamp.", option<&Args::flag>("flag", "F.", clamped(false, true)));
	#elif HG_CASE == 23
	constexpr auto bad = command<Args>("bad", "No text.", option<&Args::text>("text", "T.", maxLength(0)));
	#elif HG_CASE == 24
	constexpr auto bad = command<Args>("bad", "Negative length.", option<&Args::text>("text", "T.", maxLength(-1)));
	#elif HG_CASE == 25
	constexpr auto bad = command<Args>("bad", "Optional flag.", option<&Args::maybeFlag>("flag", "F."));
	#elif HG_CASE == 26
	constexpr std::array<Choice<Mode>, 1> oneOnly { { { "one", Mode::eOne } } };
	constexpr auto bad = command<Args>(
		"bad",
		"Unlisted choice.",
		option<&Args::mode>("mode", "M.", oneOnly),
		option<&Args::a>("a", "A.", requiredIf<&Args::mode>(Mode::eTwo))
	);
	#elif HG_CASE == 27
	constexpr auto bad = command<Args>("bad", "No parameter help.", option<&Args::a>("a", ""));
	#elif HG_CASE == 28
	constexpr auto bad = command<Args>("bad", "", option<&Args::a>("a", "A."));
	#elif HG_CASE == 29
	constexpr auto bad = command<Args>("bad", "Not ASCII.", positional<&Args::a>("caf\xc3\xa9", "A."));
	#elif HG_CASE == 30
	constexpr auto bad = command<Args>("bad", "Twice.", option<&Args::a>("a", "A."));

	Result<Outcome, diag::Diagnostic> handle(ref<const Args>, ref<const Streams>) {
		return Outcome::eOk;
	}

	[[maybe_unused]] int call() {
		return run({}, "bad", Streams {}, on<bad, handle>, on<bad, handle>);
	}
	#elif HG_CASE == 31
	constexpr auto bad = command<Args>("", "No name.", option<&Args::a>("a", "A."));

	Result<Outcome, diag::Diagnostic> handle(ref<const Args>, ref<const Streams>) {
		return Outcome::eOk;
	}

	[[maybe_unused]] int call() {
		return run({}, "bad", Streams {}, on<bad, handle>);
	}
	#elif HG_CASE == 32
	constexpr auto bad = command<Args>("bad", "Returns a code.", option<&Args::a>("a", "A."));

	int handle(ref<const Args>, ref<const Streams>) {
		return 0;
	}

	[[maybe_unused]] int call() {
		return run({}, "bad", Streams {}, on<bad, handle>);
	}
	#endif
}
