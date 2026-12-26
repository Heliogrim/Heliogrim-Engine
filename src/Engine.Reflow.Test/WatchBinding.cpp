#include "pch.h"

/**/

#include "BindingFixture.hpp"

import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

namespace hg::test {
	using namespace engine::reflow;
	using namespace std::chrono_literals;

	class WatchBinding :
		public Binding {};

	TEST_F(WatchBinding, RunsOnceForTheFirstValueThenOnEveryChange) {
		Signal<int> signal { 1 };
		std::vector<int> calls {};
		const auto text = mounted();
		watch(*text, "a", signal.source(), [&calls](ref<const int> value_) { calls.push_back(value_); });

		run();
		EXPECT_EQ(calls, (std::vector { 1 }));
		run();
		EXPECT_EQ(calls, (std::vector { 1 }));

		signal.set(2);
		run();
		EXPECT_EQ(calls, (std::vector { 1, 2 }));
		signal.set(2);
		run();
		EXPECT_EQ(calls, (std::vector { 1, 2 }));
	}

	TEST_F(WatchBinding, SkipsAReadWithoutAValue) {
		const auto toggle = uikit::makeInputToggle(make_sptr<uikit::Text>(), make_sptr<uikit::Text>());
		panel->addChild(toggle);

		auto present = false;
		std::vector<int> calls {};
		watch(
			*toggle,
			"a",
			poll<int>([&present]() -> Opt<int> { return present ? SomeVal<int>(3) : Opt<int> { None }; }),
			[&calls](ref<const int> value_) { calls.push_back(value_); }
		);

		EXPECT_EQ(run(), 1u);
		EXPECT_TRUE(calls.empty());
		EXPECT_TRUE(toggle->isEnabled());

		present = true;
		EXPECT_EQ(run(300ms), 1u);
		EXPECT_EQ(calls, (std::vector { 3 }));
	}

	TEST_F(WatchBinding, SettingItsOwnSignalRunsAgainNextTick) {
		Signal<int> signal { 1 };
		std::vector<int> calls {};
		const auto text = mounted();
		watch(
			*text,
			"a",
			signal.source(),
			[&signal, &calls](ref<const int> value_) {
				calls.push_back(value_);
				signal.set(2);
			}
		);

		run();
		EXPECT_EQ(calls, (std::vector { 1 }));
		run();
		EXPECT_EQ(calls, (std::vector { 1, 2 }));
	}

	TEST_F(WatchBinding, UnmountedDoesNotRunAndCatchesUpOnce) {
		Signal<int> signal { 1 };
		std::vector<int> calls {};
		const auto text = mounted();
		watch(*text, "a", signal.source(), [&calls](ref<const int> value_) { calls.push_back(value_); });
		run();
		calls.clear();

		panel->removeChild(text);
		signal.set(2);
		signal.set(3);
		run();
		EXPECT_TRUE(calls.empty());

		panel->addChild(text);
		run();
		EXPECT_EQ(calls, (std::vector { 3 }));
	}

	TEST_F(WatchBinding, SameNameReplaces) {
		Signal<int> signal { 1 };
		std::vector<int> first {};
		std::vector<int> second {};
		const auto text = mounted();
		watch(*text, "a", signal.source(), [&first](ref<const int> value_) { first.push_back(value_); });
		watch(*text, "a", signal.source(), [&second](ref<const int> value_) { second.push_back(value_); });

		run();
		EXPECT_TRUE(first.empty());
		EXPECT_EQ(second, (std::vector { 1 }));
	}

	TEST_F(WatchBinding, ReplacingItselfRunsTheNewOneFromTheNextTick) {
		Signal<int> signal { 1 };
		std::vector<int> first {};
		std::vector<int> second {};
		const auto text = mounted();
		watch(
			*text,
			"a",
			signal.source(),
			[&text, &signal, &first, &second](ref<const int> value_) {
				watch(*text, "a", signal.source(), [&second](ref<const int> next_) { second.push_back(next_); });
				/* The captures of the replaced watch are still alive. */
				first.push_back(value_);
			}
		);

		run();
		EXPECT_EQ(first, (std::vector { 1 }));
		EXPECT_TRUE(second.empty());

		run();
		signal.set(2);
		run();
		EXPECT_EQ(first, (std::vector { 1 }));
		EXPECT_EQ(second, (std::vector { 1, 2 }));
	}

	TEST_F(WatchBinding, RemovingItsOwnWidgetIsSafe) {
		Signal<int> signal { 1 };
		std::vector<int> calls {};
		auto text = mounted();
		const std::weak_ptr<uikit::Text> weak = text;
		watch(
			*text,
			"a",
			signal.source(),
			[this, &weak, &calls](ref<const int> value_) {
				panel->removeChild(weak.lock());
				calls.push_back(value_);
			}
		);
		text.reset();

		EXPECT_EQ(run(), 1u);
		EXPECT_EQ(calls, (std::vector { 1 }));
		EXPECT_TRUE(weak.expired());

		signal.set(2);
		EXPECT_EQ(run(), 0u);
		EXPECT_EQ(calls, (std::vector { 1 }));
	}

	TEST_F(WatchBinding, TheSameValueAfterAReadWithoutOneDoesNotRunAgain) {
		auto present = true;
		std::vector<int> calls {};
		const auto text = mounted();
		watch(
			*text,
			"a",
			poll<int>([&present]() -> Opt<int> { return present ? SomeVal<int>(3) : Opt<int> { None }; }),
			[&calls](ref<const int> value_) { calls.push_back(value_); }
		);
		run();
		ASSERT_EQ(calls, (std::vector { 3 }));

		present = false;
		EXPECT_EQ(run(300ms), 1u);
		present = true;
		EXPECT_EQ(run(300ms), 1u);
		EXPECT_EQ(calls, (std::vector { 3 }));
	}

	TEST_F(WatchBinding, AReadWhichUnmountsTheWidgetDoesNotCall) {
		std::vector<int> calls {};
		const auto text = mounted();
		watch(
			*text,
			"a",
			poll<int>(
				[this, &text]() -> Opt<int> {
					panel->removeChild(text);
					return SomeVal<int>(3);
				}
			),
			[&calls](ref<const int> value_) { calls.push_back(value_); }
		);

		EXPECT_EQ(run(), 1u);
		EXPECT_TRUE(calls.empty());
	}
}
