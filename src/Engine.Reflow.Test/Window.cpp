#include "pch.h"

/**/

#include "TreeFixture.hpp"

import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::engine::reflow;
using namespace hg;

namespace ReflowModule {
	class TickProbe final :
		public uikit::Paint {
	public:
		u32 ticks = 0u;
		std::function<void()> tickHook {};

	public:
		[[nodiscard]] bool shouldTick() const noexcept override {
			return true;
		}

		void tick() override {
			++ticks;
			Paint::tick();
			if (const auto hook = std::exchange(tickHook, {})) {
				hook();
			}
		}
	};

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

	TEST_F(TreeFixture, TickerMayDropAWidgetStillToBeWalked) {
		const auto window = make_sptr<Window>();
		const auto content = make_sptr<uikit::VerticalLayout>();
		const auto branch = make_sptr<uikit::VerticalLayout>();
		const auto stays = make_sptr<TickProbe>();
		const auto dropper = make_sptr<TickProbe>();
		auto dropped = wptr<uikit::VerticalLayout> {};
		{
			const auto victim = make_sptr<uikit::VerticalLayout>();
			victim->addChild(make_sptr<TickProbe>());
			content->addChild(victim);
			dropped = victim;
		}
		content->addChild(stays);
		content->addChild(branch);
		branch->addChild(dropper);
		window->setContent(content);
		// The walk has found the victim but not entered it when the dropper in the other branch ticks
		dropper->tickHook = [&content, &dropped] { content->removeChild(dropped.lock()); };

		tick(window);

		EXPECT_TRUE(dropped.expired());
		EXPECT_EQ(dropper->ticks, 1u);
		EXPECT_EQ(stays->ticks, 1u);
	}
}
