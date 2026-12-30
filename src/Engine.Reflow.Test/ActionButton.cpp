#include "pch.h"

/**/

#include <Engine.Reflow.Uikit/Exp/ActionButton.hpp>

#include "RouterFixture.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace ReflowModule;
using namespace hg::engine::reflow;
using namespace hg::engine::reflow::uikit;
using namespace hg;

namespace hg::test {
	class ActionButton :
		public RouterFixture {};

	TEST_F(ActionButton, ReleaseWithoutPressDoesNothing) {
		auto clicks = 0u;
		auto button = make_sptr<uikit::ActionButton>();
		button->onClick = [&clicks]() { ++clicks; };
		size(button, 100.F);
		mount(button);

		EXPECT_TRUE(mouse(5, 5, false, 1u).isConsumed());
		EXPECT_EQ(clicks, 0u);

		mouse(5, 5, true, 1u);
		mouse(5, 5, false, 1u);
		EXPECT_EQ(clicks, 1u);
	}

	TEST_F(ActionButton, ReleaseElsewhereForgetsThePress) {
		auto clicks = 0u;
		auto button = make_sptr<uikit::ActionButton>();
		button->onClick = [&clicks]() { ++clicks; };
		size(button, 100.F);
		mount(button);

		mouse(5, 5, true, 1u);
		mouse(300, 200, false, 1u);
		mouse(5, 5, false, 1u);
		EXPECT_EQ(clicks, 0u);
	}
}
