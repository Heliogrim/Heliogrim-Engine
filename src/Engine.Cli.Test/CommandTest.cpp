#include "pch.h"

/**/

#include "Sample.hpp"

import Engine.Cli;
import Engine.Common;

using namespace hg::engine::cli;
using namespace hg;

namespace hg::test {
	namespace {
		struct ChainArgs {
			bool a = false;
			bool b = false;
			bool c = false;
		};

		constexpr auto chain = command<ChainArgs>(
			"",
			"A needs B, B needs C.",
			option<&ChainArgs::a>("a", "A.", needs<&ChainArgs::b>),
			option<&ChainArgs::b>("b", "B.", needs<&ChainArgs::c>),
			option<&ChainArgs::c>("c", "C.")
		);

		struct BoundArgs {
			u64 big = 0;
			f64 ratio = 0.0;
			f32 scale = 0.F;
			Vector<u32> some;
			Vector<u32> any;
			Utf8String text;
		};

		constexpr auto bounds = command<BoundArgs>(
			"",
			"Bounds take the field's type.",
			option<&BoundArgs::big>("big", "B.", range(0, 10'000'000'000), requiredIf<&BoundArgs::scale>(0.1)),
			option<&BoundArgs::ratio>("ratio", "R.", range(0, 0.5), conflicts<&BoundArgs::any>),
			option<&BoundArgs::scale>("scale", "S.", range(0.0, 0.1)),
			option<&BoundArgs::some>("some", "S.", count(1, 4)),
			option<&BoundArgs::any>("any", "A.", count(0, 4)),
			option<&BoundArgs::text>("text", "T.", requiredIf<&BoundArgs::text>(u8"x"))
		);

		constexpr auto big = std::get<0>(std::get<0>(bounds.parameters).rules);
		constexpr auto ratio = std::get<0>(std::get<1>(bounds.parameters).rules);
		constexpr auto scale = std::get<0>(std::get<2>(bounds.parameters).rules);
		static_assert(std::same_as<decltype(big), const Range<u64>>);
		static_assert(std::same_as<decltype(ratio), const Range<f64>>);
		static_assert(std::same_as<decltype(scale), const Range<f32>>);
		static_assert(big.max == 10'000'000'000ULL);
		static_assert(ratio.min == 0.0 && ratio.max == 0.5);
		static_assert(scale.max == 0.1F);

		constexpr auto ifScale = std::get<1>(std::get<0>(bounds.parameters).rules);
		constexpr auto ifText = std::get<0>(std::get<5>(bounds.parameters).rules);
		static_assert(std::same_as<decltype(ifScale), const RequiredIf<&BoundArgs::scale, f32>>);
		static_assert(std::same_as<decltype(ifText), const RequiredIf<&BoundArgs::text, Utf8StringView>>);
		static_assert(ifScale.value == 0.1F);

		static_assert(chain.name.empty());
		static_assert(sample.name == "sample");
		static_assert(std::tuple_size_v<decltype(sample.parameters)> == 14);
		static_assert(codes::cli("output-closed").code.number == 19);
	}

	TEST(Command, KeepsTheDeclaration) {
		EXPECT_EQ(sample.name, "sample");
		EXPECT_EQ(std::get<0>(sample.parameters).name, "in.hgtrace");
		EXPECT_EQ(std::get<0>(sample.parameters).kind, ParameterKind::ePositional);
		EXPECT_EQ(std::get<4>(sample.parameters).name, "threads");
		EXPECT_EQ(std::get<0>(std::get<4>(sample.parameters).rules).max, 64);
	}
}
