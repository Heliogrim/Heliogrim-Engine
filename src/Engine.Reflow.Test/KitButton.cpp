#include "pch.h"

/**/

#include <Engine.Reflow.Uikit/Exp/KitButton.hpp>

#include "RouterFixture.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::engine::reflow;
using namespace hg::engine::reflow::uikit;
using namespace hg;

namespace ReflowModule {
	TEST_F(RouterFixture, DisabledKitButtonIgnoresClickAndKeys) {
		auto clicks = 0u;
		auto button = makeKitButton(KitButtonOptions { .label = "Ok", .onClick = [&clicks]() { ++clicks; } });
		size(button, 100.F);
		mount(button);

		mouse(5, 5, true, 1u);
		mouse(5, 5, false, 1u);
		EXPECT_EQ(clicks, 1u);

		button->setEnabled(false);
		EXPECT_FALSE(button->isEnabled());
		EXPECT_FALSE(button->isFocusable());

		mouse(5, 5, true, 1u);
		mouse(5, 5, false, 1u);
		button->invokeOnKeyDown(KeyboardEvent { ::hg::engine::input::key::space, true, 0u });
		button->invokeOnKeyDown(KeyboardEvent { ::hg::engine::input::key::enter, true, 0u });
		EXPECT_EQ(clicks, 1u);

		move(6.F, 6.F);
		EXPECT_TRUE(button->styleStates() & InteractiveStateFlagBits::eHover);

		button->setEnabled(true);
		EXPECT_TRUE(button->isEnabled());
		mouse(5, 5, true, 1u);
		mouse(5, 5, false, 1u);
		EXPECT_EQ(clicks, 2u);
	}
}
