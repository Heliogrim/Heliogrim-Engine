#include "../pch.h"

/**/

#include <Engine.Graphics.Render.Predefined/Effects/IrIntermediate.hpp>

import Engine.Common;
import std;

using namespace hg;
using namespace hg::engine;

namespace hg::test {
	namespace {
		/** A name holding a lone surrogate, which has no UTF-8 form. */
		std::filesystem::path badName() {
			return std::filesystem::path { std::wstring { L"bad\xD800.asl" } };
		}
	}

	TEST(ShaderNameUtf8, LabelUsesPlaceholderForInvalidName) {
		EXPECT_EQ(render::shaderNameLabel(badName()), "<non-UTF-8 shader name>");
	}

	TEST(ShaderNameUtf8, ReadFailsWithoutBreakingForInvalidName) {
		// Resolution of the file fails; the call must neither panic nor trap.
		Logger::setup();
		const auto read = render::read_shader_file(badName());
		Logger::destroy();
		EXPECT_FALSE(read.has_value());
	}
}
