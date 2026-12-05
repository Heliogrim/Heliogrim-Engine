#include "pch.h"

/**/

import Engine.Common;
import Engine.Graphics;

using namespace hg;
using namespace hg::engine::graphics;

namespace GraphicsModule {
	TEST(BufferObject, GenerationIsZeroUntilStamped) {
		auto buffer = Buffer {};
		EXPECT_EQ(buffer.generation(), 0uLL);

		buffer.stamp();
		const auto first = buffer.generation();
		buffer.stamp();

		EXPECT_GE(first, 1uLL);
		EXPECT_GT(buffer.generation(), first);
	}

	TEST(BufferObject, MoveConstructionCarriesGeneration) {
		auto source = Buffer {};
		source.stamp();
		const auto stamped = source.generation();

		auto target = Buffer { ::hg::move(source) };

		EXPECT_EQ(target.generation(), stamped);
	}

	TEST(BufferObject, MoveAssignmentCarriesGeneration) {
		auto source = Buffer {};
		source.stamp();
		const auto stamped = source.generation();
		auto target = Buffer {};

		target = ::hg::move(source);

		EXPECT_EQ(target.generation(), stamped);
	}
}
