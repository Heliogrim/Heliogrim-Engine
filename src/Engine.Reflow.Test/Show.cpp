#include "pch.h"

/**/

#include "BindingFixture.hpp"
#include "RouterFixture.hpp"
#include "TestWindowManager.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;
#if defined(HG_ALLOC_GATE)
import Engine.Memory.Gate;
#endif

namespace hg::test {
	using namespace engine::reflow;
	using namespace std::chrono_literals;

	class Show :
		public Binding {
	public:
		bool open = true;
		u32 made = 0u;
		u32 commits = 0u;
		decltype(uikit::makeInputFloat()) input = uikit::makeInputFloat();
		sptr<uikit::VerticalLayout> node;
		Vector<string> log;

	public:
		void SetUp() override {
			Binding::SetUp();
			TestWindowManager::install(window);
			panel->set<attr::FlexLayout::rowGap>(0.F);
		}

		void TearDown() override {
			TestWindowManager::uninstall(window);
			Binding::TearDown();
		}

		[[nodiscard]] sptr<uikit::VerticalLayout> shown(sptr<Widget> child_) {
			return uikit::makeShow(
				poll<bool>([this] { return open; }, PollRate::eFrame),
				[this, child = std::move(child_)]() -> sptr<Widget> {
					++made;
					return child;
				}
			);
		}

		void mountInput() {
			node = shown(input);
			panel->addChild(node);
			run();
		}

		void onCommit(std::function<void()> then_) {
			::hg::discard = input->onInputChange([this, then = std::move(then_)](ref<const InputChangeEvent>) {
				++commits;
				then();
				return EventResponse::eConsumed;
			});
		}

		void set(const bool open_) {
			open = open_;
			run();
		}
	};

	TEST_F(Show, HiddenHostFirstBetweenAndLastTakesNoGap) {
		panel->set<attr::FlexLayout::rowGap>(8.F);
		const auto add = [this] { panel->addChild(shown(make_sptr<uikit::Text>())); };
		add();
		const auto first = mounted();
		add();
		const auto second = mounted();
		add();
		first->setText("row");
		second->setText("row");

		set(false);
		tick(window);

		const auto& top = first->getLayoutState();
		const auto& bottom = second->getLayoutState();
		EXPECT_EQ(top.layoutOffset.y, panel->getLayoutState().layoutOffset.y);
		EXPECT_EQ(bottom.layoutOffset.y, top.layoutOffset.y + top.layoutSize.y + 8.F);
		EXPECT_EQ(panel->getLayoutState().prefetchSize.y, top.layoutSize.y + bottom.layoutSize.y + 8.F);
	}

	TEST_F(Show, HiddenChildTakesNoSpace) {
		const auto above = mounted();
		const auto child = make_sptr<uikit::Text>();
		node = shown(child);
		panel->addChild(node);
		const auto below = mounted();
		for (const auto& text : { above, child, below }) {
			text->setText("row");
		}

		run();
		tick(window);
		ASSERT_GT(node->getLayoutState().layoutSize.y, 0.F);

		set(false);
		tick(window);
		EXPECT_EQ(node->getLayoutState().layoutSize.y, 0.F);
		EXPECT_EQ(
			below->getLayoutState().layoutOffset.y,
			above->getLayoutState().layoutOffset.y + above->getLayoutState().layoutSize.y
		);

		set(true);
		tick(window);
		EXPECT_GT(node->getLayoutState().layoutSize.y, 0.F);
	}

	TEST_F(Show, ValuesSurviveHiding) {
		auto label = String { "before" };
		auto reads = 0u;
		auto content = make_sptr<uikit::VerticalLayout>();
		auto text = make_sptr<uikit::Text>();
		bindText(*text, poll([&label, &reads]() -> String { ++reads; return label; }, PollRate::eHz1));
		content->addChild(input);
		content->addChild(text);
		node = shown(content);
		panel->addChild(node);
		run();
		run(1ms);
		input->setValue(7.);

		set(false);
		EXPECT_EQ(content->parent(), nullptr);
		label = "after";
		const auto before = reads;
		run(2000ms);
		EXPECT_EQ(reads, before);

		/* A binding mounted by a tick runs in the next one. */
		set(true);
		run();
		EXPECT_EQ(content->parent(), node);
		EXPECT_EQ(input->value(), 7.);
		EXPECT_EQ(text->get<attr::TextData::text>(), "after");
	}

	TEST_F(Show, MakesTheChildOnce) {
		open = false;
		mountInput();
		EXPECT_EQ(made, 0u);

		set(true);
		set(false);
		set(true);
		EXPECT_EQ(made, 1u);
		EXPECT_EQ(node->children()->size(), 1uz);
	}

	TEST_F(Show, HidingSettlesTypedText) {
		mountInput();
		onCommit([] {});
		input->setEditText("2");

		set(false);
		EXPECT_EQ(commits, 1u);
		EXPECT_EQ(input->value(), 2.);
		EXPECT_TRUE(node->children()->empty());
	}

	TEST_F(Show, TrueAgainWhileSettlingKeepsTheChild) {
		mountInput();
		input->focus();
		onCommit([this] { open = true; });
		input->setEditText("2");

		set(false);
		EXPECT_EQ(commits, 1u);
		EXPECT_EQ(input->parent(), node);
		EXPECT_EQ(window->getFocusTarget(), input);
	}

	TEST_F(Show, HostDroppedWhileSettling) {
		mountInput();
		onCommit([this] { panel->removeChild(node); });
		input->setEditText("2");

		set(false);
		EXPECT_EQ(commits, 1u);
		EXPECT_EQ(input->parent(), node);
	}

	TEST_F(Show, FocusOutsideStays) {
		const auto other = uikit::makeInputFloat();
		panel->addChild(other);
		mountInput();
		other->focus();

		set(false);
		EXPECT_EQ(window->getFocusTarget(), other);
	}

	TEST_F(Show, FocusInsideGoesToTheParent) {
		const auto box = make_sptr<ReflowModule::ProbeWidget<uikit::VerticalLayout>>("box", &log);
		box->focusable = true;
		panel->addChild(box);
		node = shown(input);
		box->addChild(node);
		run();
		input->focus();
		ASSERT_EQ(window->getFocusTarget(), input);

		set(false);
		EXPECT_EQ(window->getFocusTarget(), box);

		/* Without a focusable parent the focus is cleared. */
		set(true);
		panel->removeChild(box);
		box->removeChild(node);
		panel->addChild(node);
		run();
		input->focus();
		set(false);
		EXPECT_EQ(window->getFocusTarget(), window);
		EXPECT_FALSE(input->state().isFocus());
	}

	TEST_F(Show, FactoryMayUnmountTheHost) {
		node = uikit::makeShow(
			poll<bool>([this] { return open; }, PollRate::eFrame),
			[this]() -> sptr<Widget> {
				++made;
				panel->removeChild(node);
				return input;
			}
		);
		panel->addChild(node);

		run();

		ASSERT_EQ(made, 1u);
		EXPECT_EQ(input->parent(), nullptr);

		panel->addChild(node);
		run();

		EXPECT_EQ(made, 1u);
		EXPECT_EQ(input->parent(), node);
	}

	TEST_F(Show, BlurMayUnmountTheHost) {
		const auto probe = make_sptr<ReflowModule::ProbeWidget<>>("probe", &log);
		probe->focusable = true;
		node = shown(probe);
		panel->addChild(node);
		run();
		WindowManager::get()->focus(window, probe);
		probe->blurHook = [this] { panel->removeChild(node); };

		set(false);

		EXPECT_EQ(probe->parent(), node);
	}

	TEST_F(Show, MissingValueHides) {
		auto value = Opt<bool> { true };
		node = uikit::makeShow(
			poll<bool>([&value] { return value; }, PollRate::eFrame),
			[this]() -> sptr<Widget> { return input; }
		);
		panel->addChild(node);
		run();
		ASSERT_EQ(node->children()->size(), 1uz);

		value = None;
		run();
		EXPECT_TRUE(node->children()->empty());
	}

	TEST_F(Show, SteadyNodeAllocatesNothing) {
		#if defined(HG_ALLOC_GATE)
		mountInput();
		for (auto idx = 0u; idx < 4u; ++idx) {
			run();
		}

		for (const auto value : { true, false }) {
			set(value);
			run();
			const auto before = ::hg::engine::memory::gate::thisThread().totalAllocs;
			run();
			run();
			EXPECT_EQ(::hg::engine::memory::gate::thisThread().totalAllocs, before);
		}
		#else
		GTEST_SKIP() << "no allocation gate";
		#endif
	}
}
