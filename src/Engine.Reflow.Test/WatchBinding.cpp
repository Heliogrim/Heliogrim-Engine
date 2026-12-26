#include "pch.h"

/**/

#include "BindingFixture.hpp"

import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::engine::reflow;
using namespace std::chrono_literals;
using namespace hg;

namespace hg::test {
	class WatchBinding :
		public Binding {};

	TEST_F(WatchBinding, RunsOnceForTheFirstValueThenOnEveryChange) {
		auto signal = Signal<int> { 1 };
		auto calls = std::vector<int> {};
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
		auto calls = std::vector<int> {};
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
		auto signal = Signal<int> { 1 };
		auto calls = std::vector<int> {};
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
		auto signal = Signal<int> { 1 };
		auto calls = std::vector<int> {};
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
		auto signal = Signal<int> { 1 };
		auto first = std::vector<int> {};
		auto second = std::vector<int> {};
		const auto text = mounted();
		watch(*text, "a", signal.source(), [&first](ref<const int> value_) { first.push_back(value_); });
		watch(*text, "a", signal.source(), [&second](ref<const int> value_) { second.push_back(value_); });

		run();
		EXPECT_TRUE(first.empty());
		EXPECT_EQ(second, (std::vector { 1 }));
	}

	TEST_F(WatchBinding, ReplacingItselfRunsTheNewOneFromTheNextTick) {
		auto signal = Signal<int> { 1 };
		auto first = std::vector<int> {};
		auto second = std::vector<int> {};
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
		auto signal = Signal<int> { 1 };
		auto calls = std::vector<int> {};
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
		auto calls = std::vector<int> {};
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
		auto calls = std::vector<int> {};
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
