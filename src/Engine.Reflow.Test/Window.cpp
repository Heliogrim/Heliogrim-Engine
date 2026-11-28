#include "pch.h"

/**/

import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;

using namespace hg::engine::reflow;
using namespace hg;

namespace ReflowModule {
	TEST(Window, SetContentAgainKeepsItAttached) {
		const auto window = make_sptr<Window>();
		const sptr<Widget> content = make_sptr<uikit::VerticalLayout>();

		window->setContent(content);
		window->setContent(content);

		EXPECT_EQ((*window->children())[1], content);
		EXPECT_EQ(content->parent(), window);
		EXPECT_EQ(content->root(), window);
	}

	TEST(Window, SetTitleBarAgainKeepsItAttached) {
		const auto window = make_sptr<Window>();
		const sptr<Widget> titleBar = make_sptr<uikit::VerticalLayout>();

		window->setTitleBar(titleBar);
		window->setTitleBar(titleBar);

		EXPECT_EQ((*window->children())[0], titleBar);
		EXPECT_EQ(titleBar->parent(), window);
		EXPECT_EQ(titleBar->root(), window);
	}

	TEST(Window, SetContentDetachesPrevious) {
		const auto window = make_sptr<Window>();
		const sptr<Widget> first = make_sptr<uikit::VerticalLayout>();
		const sptr<Widget> second = make_sptr<uikit::VerticalLayout>();

		window->setContent(first);
		window->setContent(second);

		EXPECT_EQ(first->parent(), nullptr);
		EXPECT_EQ(second->parent(), window);
	}
}
