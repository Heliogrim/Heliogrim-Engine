#include "../pch.h"

/**/

#include "../Harness/GpuTest.hpp"

import Engine.Common;
import Engine.Graphics.Core;
import Engine.Graphics.Render;
import std;

using namespace hg::test::gpu;
using namespace hg;

namespace {
	class Drivers :
		public GpuTest {};

	class NullDriver final :
		public engine::render::FrameDriver {
	public:
		bool frame(ref<engine::render::FrameRequest>) override {
			return true;
		}

		void release(engine::render::RenderTargetKey) override {}
	};
}

TEST_F(Drivers, RegisteredDriverIsFound) {

	auto graphics = engine::Graphics::get();
	auto driver = make_smr<NullDriver>();

	ASSERT_FALSE(graphics->hasDriver("test.registered"));
	ASSERT_TRUE(graphics->addDriver("test.registered", clone(driver).into<engine::render::FrameDriver>()));

	EXPECT_TRUE(graphics->hasDriver("test.registered"));
	EXPECT_EQ(graphics->getDriver("test.registered", std::nothrow).get(), static_cast<engine::render::FrameDriver*>(driver.get()));
}

TEST_F(Drivers, MissingDriverIsNull) {

	auto graphics = engine::Graphics::get();

	EXPECT_FALSE(graphics->hasDriver("test.missing"));
	EXPECT_EQ(graphics->getDriver("test.missing", std::nothrow), nullptr);
}

TEST_F(Drivers, DuplicateKeyIsRejectedAndKeepsFirst) {

	auto graphics = engine::Graphics::get();
	auto first = make_smr<NullDriver>();
	auto second = make_smr<NullDriver>();

	ASSERT_TRUE(graphics->addDriver("test.duplicate", clone(first).into<engine::render::FrameDriver>()));
	EXPECT_FALSE(graphics->addDriver("test.duplicate", clone(second).into<engine::render::FrameDriver>()));

	EXPECT_EQ(graphics->getDriver("test.duplicate", std::nothrow).get(), static_cast<engine::render::FrameDriver*>(first.get()));
}
