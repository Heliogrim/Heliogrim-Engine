#include "pch.h"

/**/

#include "BindingFixture.hpp"
#include "RouterFixture.hpp"
#include "TreeFixture.hpp"

import Engine.Common;
import Engine.Graphics;
import Engine.Input;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

#if defined(HG_ALLOC_GATE)
import Engine.Memory.Gate;
#endif

using namespace hg::engine::reflow;
using namespace std::chrono_literals;
using namespace hg;
using ReflowModule::RouterFixture;
using ReflowModule::ProbePaint;
using ReflowModule::TreeFixture;

namespace {
	EventReply click(ref<uikit::InputSwitch> input_);

	String knobOf(ref<uikit::InputSwitch> input_);
}

namespace hg::test {
	class MissingProbe :
		public uikit::Text {
	public:
		u32 missed = 0u;
		u32 returned = 0u;

	public:
		void onBindingMissing(const StringView, const bool missing_) override {
			++(missing_ ? missed : returned);
		}
	};

	class DeferringProbe :
		public uikit::Text {
	public:
		bool deferred = true;

	public:
		[[nodiscard]] bool defersBinding(const StringView) const noexcept override {
			return deferred;
		}
	};

	class SchedulerRoot :
		public uikit::VerticalLayout {
	public:
		using uikit::VerticalLayout::moveBindings;
	};

	TEST_F(Binding, MountReadsAtOnce) {
		u32 reads = 0u;
		const auto text = make_sptr<uikit::Text>();
		bindText(*text, counted(reads));

		EXPECT_EQ(run(), 0u);
		panel->addChild(text);
		EXPECT_EQ(text->getBindingScheduler(), &scheduler);
		EXPECT_EQ(run(), 1u);
		EXPECT_EQ(reads, 1u);
		EXPECT_EQ(text->get<attr::TextData::text>(), String { "value" });
	}

	TEST_F(Binding, PollFollowsItsRate) {
		u32 reads = 0u;
		const auto text = mounted();
		bindText(*text, counted(reads));

		for (auto elapsed = 0ms; elapsed < 10s; elapsed += 16ms) {
			run();
		}

		EXPECT_GE(reads, 40u);
		EXPECT_LE(reads, 42u);
	}

	TEST_F(Binding, SlowPollFollowsItsRate) {
		u32 reads = 0u;
		const auto text = mounted();
		bindText(
			*text,
			poll<String>(
				[&reads] {
					++reads;
					return String {};
				},
				SomeVal<PollRate>(PollRate::eHz1)
			)
		);

		for (auto elapsed = 0ms; elapsed < 2s; elapsed += 16ms) {
			run();
		}

		EXPECT_GE(reads, 2u);
		EXPECT_LE(reads, 3u);
	}

	TEST_F(Binding, InputValueDefaultsTo30Hz) {
		static_assert(slotPollRate<attr::InputData::value> == PollRate::eHz30);
		static_assert(slotPollRate<attr::TextData::text> == PollRate::eHz4);
	}

	TEST_F(Binding, UnchangedValueMarksNothing) {
		u32 reads = 0u;
		const auto text = mounted();
		bindText(*text, counted(reads));
		EXPECT_EQ(run(), 1u);

		std::ignore = text->clearLayoutPending();
		std::ignore = text->clearRenderPending();
		EXPECT_EQ(run(300ms), 1u);
		EXPECT_FALSE(text->state().isLayoutPending());
		EXPECT_FALSE(text->state().isRenderPending());
	}

	TEST_F(Binding, ChangedPaintSlotMarksPaintOnly) {
		const auto paint = make_sptr<ProbePaint>();
		panel->addChild(paint);

		engine::color tint { 1.F, 0.F, 0.F, 1.F };
		bindSlot<attr::PaintStyle::tint>(*paint, poll<engine::color>([&tint] { return tint; }));
		EXPECT_EQ(run(), 1u);

		tint = engine::color { 0.F, 1.F, 0.F, 1.F };
		std::ignore = paint->clearLayoutPending();
		std::ignore = paint->clearRenderPending();
		EXPECT_EQ(run(300ms), 1u);
		EXPECT_FALSE(paint->state().isLayoutPending());
		EXPECT_TRUE(paint->state().isRenderPending());
	}

	TEST_F(Binding, SignalRunsOnlyAfterSet) {
		Signal<String> signal { String { "a" } };
		const auto text = mounted();
		bindText(*text, signal.source());
		EXPECT_EQ(run(), 1u);

		for (auto i = 0; i < 100; ++i) {
			EXPECT_EQ(run(), 0u);
		}

		signal.set(String { "b" });
		EXPECT_EQ(run(), 1u);
		EXPECT_EQ(text->get<attr::TextData::text>(), String { "b" });
	}

	TEST_F(Binding, SignalSetTwiceRunsOnce) {
		Signal<String> signal {};
		const auto text = mounted();
		bindText(*text, signal.source());
		run();

		signal.set(String { "a" });
		signal.set(String { "b" });
		EXPECT_EQ(run(), 1u);
		EXPECT_EQ(run(), 0u);
	}

	TEST_F(Binding, HiddenAncestorDefersAndResumeReadsOnce) {
		u32 reads = 0u;
		const auto text = mounted();
		bindText(*text, counted(reads));
		run();

		panel->state().unset(WidgetStateFlagBits::eVisible);
		for (auto i = 0; i < 100; ++i) {
			EXPECT_EQ(run(100ms), 0u);
		}
		EXPECT_EQ(reads, 1u);

		panel->state().set(WidgetStateFlagBits::eVisible);
		EXPECT_EQ(run(), 1u);
		EXPECT_EQ(run(), 0u);
	}

	TEST_F(Binding, HiddenWidgetDefers) {
		u32 reads = 0u;
		const auto text = mounted();
		bindText(*text, counted(reads));
		text->state().unset(WidgetStateFlagBits::eVisible);
		EXPECT_EQ(run(), 0u);
		EXPECT_EQ(reads, 0u);

		text->state().set(WidgetStateFlagBits::eVisible);
		EXPECT_EQ(run(), 1u);
		EXPECT_EQ(reads, 1u);
	}

	TEST_F(Binding, HiddenRunsBelowTheFlag) {
		u32 reads = 0u;
		const auto flag = make_sptr<uikit::VerticalLayout>();
		const auto hidden = make_sptr<uikit::VerticalLayout>();
		const auto text = make_sptr<uikit::Text>();
		panel->addChild(flag);
		flag->addChild(hidden);
		hidden->addChild(text);
		flag->setBindsHidden(true);
		hidden->state().unset(WidgetStateFlagBits::eVisible);
		bindText(*text, counted(reads));

		EXPECT_EQ(run(), 1u);
		EXPECT_EQ(reads, 1u);
	}

	TEST_F(Binding, HiddenWidgetItselfRunsBelowTheFlag) {
		u32 reads = 0u;
		const auto text = mounted();
		panel->setBindsHidden(true);
		text->state().unset(WidgetStateFlagBits::eVisible);
		bindText(*text, counted(reads));

		EXPECT_EQ(run(), 1u);
		EXPECT_EQ(reads, 1u);
	}

	TEST_F(Binding, HiddenAboveTheFlagStaysPaused) {
		u32 reads = 0u;
		const auto flag = make_sptr<uikit::VerticalLayout>();
		const auto text = make_sptr<uikit::Text>();
		panel->addChild(flag);
		flag->addChild(text);
		flag->setBindsHidden(true);
		text->state().unset(WidgetStateFlagBits::eVisible);
		bindText(*text, counted(reads));
		EXPECT_EQ(run(), 1u);

		panel->state().unset(WidgetStateFlagBits::eVisible);
		EXPECT_EQ(run(std::chrono::seconds { 1 }), 0u);
		EXPECT_EQ(reads, 1u);
	}

	TEST_F(Binding, HiddenWidgetWithTheFlagStaysPaused) {
		u32 reads = 0u;
		const auto text = mounted();
		panel->setBindsHidden(true);
		text->state().unset(WidgetStateFlagBits::eVisible);
		bindText(*text, counted(reads));
		EXPECT_EQ(run(), 1u);

		panel->state().unset(WidgetStateFlagBits::eVisible);
		EXPECT_EQ(run(std::chrono::seconds { 1 }), 0u);
		EXPECT_EQ(reads, 1u);
	}

	TEST_F(Binding, FlagOffPausesAgain) {
		auto value = String { "a" };
		const auto text = mounted();
		text->state().unset(WidgetStateFlagBits::eVisible);
		bindText(*text, engine::reflow::poll<String>([&value] { return value; }));

		panel->setBindsHidden(true);
		run(std::chrono::seconds { 1 });
		EXPECT_EQ(text->get<attr::TextData::text>(), String { "a" });

		panel->setBindsHidden(false);
		value = "b";
		run(std::chrono::seconds { 1 });
		EXPECT_EQ(text->get<attr::TextData::text>(), String { "a" });

		panel->setBindsHidden(true);
		run(std::chrono::seconds { 1 });
		EXPECT_EQ(text->get<attr::TextData::text>(), String { "b" });
	}

	TEST_F(Binding, RebindReplacesTheSource) {
		u32 first = 0u;
		u32 second = 0u;
		const auto text = mounted();
		bindText(*text, counted(first));
		run();
		bindText(*text, counted(second));

		for (auto i = 0; i < 100; ++i) {
			run();
		}

		EXPECT_EQ(first, 1u);
		EXPECT_GT(second, 1u);
	}

	TEST_F(Binding, ReboundBeforeMountRunsTheNewSource) {
		u32 first = 0u;
		u32 second = 0u;
		const auto text = make_sptr<uikit::Text>();
		bindText(*text, counted(first));
		bindText(*text, counted(second));
		panel->addChild(text);

		EXPECT_EQ(run(), 1u);
		EXPECT_EQ(first, 0u);
		EXPECT_EQ(second, 1u);
	}

	TEST_F(Binding, SpreadsSameRate) {
		u32 reads = 0u;
		Vector<sptr<uikit::Text>> texts {};
		for (auto i = 0; i < 8; ++i) {
			texts.emplace_back(mounted());
			bindText(*texts.back(), counted(reads));
		}
		EXPECT_EQ(run(), 8u);

		for (auto i = 0; i < 200; ++i) {
			EXPECT_LE(run(), 2u);
		}
		EXPECT_GT(reads, 8u * 10u);
	}

	TEST_F(Binding, WidgetRemovedDuringTick) {
		const auto first = mounted();
		auto second = mounted();
		u32 reads = 0u;

		bindText(
			*first,
			poll<String>(
				[this, &second] {
					if (second) {
						panel->removeChild(second);
						second.reset();
					}
					return String {};
				}
			)
		);
		bindText(*second, counted(reads));

		EXPECT_EQ(run(), 1u);
		EXPECT_EQ(reads, 0u);
	}

	TEST_F(Binding, WidgetAddedDuringTick) {
		const auto first = mounted();
		sptr<uikit::Text> added {};
		u32 reads = 0u;

		bindText(
			*first,
			poll<String>(
				[this, &added, &reads] {
					if (not added) {
						added = make_sptr<uikit::Text>();
						bindText(*added, counted(reads));
						panel->addChild(added);
					}
					return String {};
				}
			)
		);

		EXPECT_EQ(run(), 1u);
		EXPECT_EQ(reads, 0u);
		EXPECT_EQ(run(), 1u);
		EXPECT_EQ(reads, 1u);
	}

	TEST_F(Binding, ForeignDetachLeavesTheBindingRunning) {
		u32 reads = 0u;
		const auto text = mounted();
		const auto binding = make_sptr<SlotBinding<attr::TextData::text, uikit::Text>>(*text, counted(reads));
		text->setBinding(clone(binding));

		BindingScheduler other {};
		other.detach(*binding);

		EXPECT_EQ(run(), 1u);
		EXPECT_EQ(reads, 1u);
	}

	TEST_F(Binding, SignalOutlivesWidget) {
		Signal<String> signal {};
		auto text = mounted();
		bindText(*text, signal.source());
		run();

		panel->removeChild(text);
		text.reset();
		signal.set(String { "a" });
		EXPECT_EQ(run(), 0u);
	}

	TEST_F(Binding, WidgetOutlivesSchedulerAndSignal) {
		auto local = make_uptr<BindingScheduler>();
		window->setBindingScheduler(local.get());

		auto signal = make_uptr<Signal<String>>(String { "first" });
		auto text = mounted();
		bindText(*text, signal->source());
		local->tick(now);

		local.reset();
		signal->set(String { "a" });
		signal.reset();
		EXPECT_EQ(text->getText(), "first");

		u32 reads = 0u;
		window->setBindingScheduler(&scheduler);
		bindText(*text, counted(reads));
		EXPECT_EQ(run(), 1u);
		EXPECT_EQ(text->getText(), "value");

		panel->removeChild(text);
		text.reset();
	}

	TEST_F(Binding, MissingValueIsReportedOnce) {
		const auto probe = make_sptr<MissingProbe>();
		panel->addChild(probe);

		u32 reads = 0u;
		bindSlot<attr::TextData::text>(
			*probe,
			poll(
				[&reads]() -> Opt<String> {
					if (++reads < 3u) {
						return None;
					}

					return Some(String { "1" });
				},
				SomeVal<PollRate>(PollRate::eFrame)
			)
		);

		for (auto i = 0; i < 5; ++i) {
			EXPECT_EQ(run(), 1u);
		}
		EXPECT_EQ(probe->missed, 1u);
		EXPECT_EQ(probe->returned, 1u);
		EXPECT_EQ(probe->get<attr::TextData::text>(), String { "1" });
	}

	TEST_F(Binding, ReboundSlotKeepsTheMissingState) {
		const auto probe = make_sptr<MissingProbe>();
		panel->addChild(probe);
		const auto missing = [] {
			return poll([]() -> Opt<String> { return None; });
		};

		bindText(*probe, missing());
		run();
		bindText(*probe, missing());
		run();
		EXPECT_EQ(probe->missed, 1u);
		EXPECT_EQ(probe->returned, 0u);

		bindText(*probe, poll<String>([] { return String { "1" }; }));
		run();
		EXPECT_EQ(probe->missed, 1u);
		EXPECT_EQ(probe->returned, 1u);
	}

	TEST_F(Binding, TextIsEmptyWhileMissing) {
		const auto text = mounted();
		text->setText("a");
		Opt<String> value = None;
		bindText(*text, poll<String>([&value] { return value; }));

		::hg::discard = run();
		EXPECT_EQ(text->getText(), "");

		value = Some(String { "b" });
		::hg::discard = run(1s);
		EXPECT_EQ(text->getText(), "b");
	}

	TEST_F(Binding, SubscribeWakesNoOtherBinding) {
		Signal<String> signal {};
		const auto first = mounted();
		const auto second = mounted();
		bindText(*first, signal.source());
		bindText(*second, signal.source());
		EXPECT_EQ(run(), 2u);

		const auto third = mounted();
		bindText(*third, signal.source());
		EXPECT_EQ(run(), 1u);
	}

	TEST_F(Binding, SignalThroughTwoInputsRunsOnce) {
		Signal<String> signal {};
		const auto text = mounted();
		bindText(
			*text,
			computed([](ref<const String> left_, ref<const String>) { return left_; }, signal.source(), signal.source())
		);
		run();

		signal.set(String { "a" });
		EXPECT_EQ(run(), 1u);
		EXPECT_EQ(run(), 0u);
	}

	TEST_F(Binding, BindingReplacedDuringItsOwnRead) {
		const auto text = mounted();
		bindText(
			*text,
			poll<String>(
				[raw = text.get()] {
					bindText(*raw, poll<String>([] { return String { "new" }; }));
					return String { "old" };
				}
			)
		);

		EXPECT_EQ(run(), 1u);
		EXPECT_EQ(text->get<attr::TextData::text>(), String {});
		EXPECT_EQ(run(), 1u);
		EXPECT_EQ(text->get<attr::TextData::text>(), String { "new" });

		auto doomed = mounted();
		const wptr<uikit::Text> observer = doomed;
		bindText(
			*doomed,
			poll<String>(
				[this, &doomed] {
					panel->removeChild(doomed);
					doomed.reset();
					return String {};
				}
			)
		);
		EXPECT_EQ(run(), 1u);
		EXPECT_TRUE(observer.expired());
	}

	TEST_F(Binding, RemountsUnderAnotherScheduler) {
		auto first = make_uptr<BindingScheduler>();
		window->setBindingScheduler(first.get());

		u32 reads = 0u;
		const auto text = mounted();
		bindText(*text, counted(reads));
		first.reset();

		window->setBindingScheduler(&scheduler);
		EXPECT_EQ(run(), 1u);
		EXPECT_EQ(text->get<attr::TextData::text>(), String { "value" });

		BindingScheduler other {};
		window->setBindingScheduler(&other);
		EXPECT_EQ(run(300ms), 0u);
		EXPECT_EQ(other.tick(now), 1u);
		EXPECT_EQ(reads, 2u);
	}

	TEST_F(Binding, SchedulerReachesGrandchildren) {
		BindingScheduler first {};
		BindingScheduler second {};
		const auto root = make_sptr<SchedulerRoot>();
		const auto top = make_sptr<uikit::VerticalLayout>();
		const auto middle = make_sptr<uikit::VerticalLayout>();
		const auto text = make_sptr<uikit::Text>();
		middle->addChild(text);
		top->addChild(middle);
		root->addChild(top);
		bindSlot<attr::TextData::text>(*text, poll<String>([] { return String {}; }, SomeVal<PollRate>(PollRate::eFrame)));

		root->moveBindings(&first);
		top->updateBindingScheduler(false);
		EXPECT_EQ(first.tick(now), 1u);

		root->moveBindings(nullptr);
		top->updateBindingScheduler(false);
		EXPECT_EQ(first.tick(now), 0u);

		root->moveBindings(&second);
		top->updateBindingScheduler(false);
		EXPECT_EQ(second.tick(now), 1u);
	}

	TEST_F(Binding, SignalSetDuringTickIsNotLost) {
		Signal<String> signal { String { "a" } };
		const auto first = mounted();
		bindText(*first, signal.source());
		const auto second = mounted();
		bindText(
			*second,
			poll<String>(
				[&signal] {
					signal.set(String { "b" });
					return String {};
				}
			)
		);

		EXPECT_EQ(run(), 2u);
		EXPECT_EQ(first->get<attr::TextData::text>(), String { "a" });
		EXPECT_EQ(run(), 1u);
		EXPECT_EQ(first->get<attr::TextData::text>(), String { "b" });

		Signal<String> own { String { "a" } };
		bindText(
			*first,
			computed(
				[&own](ref<const String> value_) {
					auto result = value_;
					own.set(String { "b" });
					return result;
				},
				own.source()
			)
		);

		EXPECT_EQ(run(), 1u);
		EXPECT_EQ(first->get<attr::TextData::text>(), String { "a" });
		EXPECT_EQ(run(), 1u);
		EXPECT_EQ(first->get<attr::TextData::text>(), String { "b" });
	}

	TEST_F(Binding, DeferredBindingStaysDue) {
		const auto probe = make_sptr<DeferringProbe>();
		panel->addChild(probe);
		u32 reads = 0u;
		bindText(*probe, counted(reads));

		for (auto i = 0; i < 10; ++i) {
			EXPECT_EQ(run(300ms), 0u);
		}
		EXPECT_EQ(reads, 0u);

		probe->deferred = false;
		EXPECT_EQ(run(), 1u);
		EXPECT_EQ(reads, 1u);
	}

	TEST_F(Binding, SwitchShowsTheBoundValue) {
		const auto input = uikit::makeInputSwitch();
		panel->addChild(input);
		Signal<bool> signal { false };
		bindSlot<attr::InputData::value>(*input, signal.source());
		::hg::discard = run();
		tick(window);
		ASSERT_FALSE(input->getContent()->isOn());

		signal.set(true);
		::hg::discard = run(1s);
		tick(window);

		EXPECT_TRUE(input->getContent()->isOn());
	}

	TEST_F(RouterFixture, FocusedSwitchShowsTheBoundValue) {
		const auto input = uikit::makeInputSwitch();
		Signal<bool> signal { false };
		bindSlot<attr::InputData::value>(*input, signal.source());
		mount(input);
		runBindings();
		router.focus(window, input->getContent());
		ASSERT_TRUE(input->getContent()->state().isFocus());

		signal.set(true);
		runBindings();

		EXPECT_TRUE(input->getContent()->isOn());
	}

	TEST_F(Binding, DisabledSwitchIgnoresClicks) {
		const auto input = uikit::makeInputSwitch();
		panel->addChild(input);
		tick(window);
		s32 changes = 0;
		::hg::discard = input->onInputChange([&changes](ref<const InputChangeEvent>) {
			++changes;
			return EventResponse::eConsumed;
		});

		input->disable();

		EXPECT_FALSE(click(*input).isConsumed());
		EXPECT_FALSE(input->value());
		EXPECT_EQ(changes, 0);
	}

	TEST_F(Binding, ReadOnlySwitchDoesNotToggle) {
		const auto input = uikit::makeInputSwitch();
		panel->addChild(input);
		tick(window);
		s32 changes = 0;
		::hg::discard = input->onInputChange([&changes](ref<const InputChangeEvent>) {
			++changes;
			return EventResponse::eConsumed;
		});

		input->setReadOnly(true);

		EXPECT_TRUE(input->isEnabled());
		EXPECT_FALSE(input->getContent()->isFocusable());
		EXPECT_FALSE(click(*input).isConsumed());
		EXPECT_FALSE(input->value());

		input->setValue(true);
		tick(window);
		ASSERT_TRUE(input->getContent()->isOn());

		EXPECT_FALSE(click(*input).isConsumed());
		EXPECT_TRUE(input->value());
		EXPECT_EQ(changes, 0);
	}

	TEST_F(Binding, MissingSwitchIgnoresClicks) {
		const auto input = uikit::makeInputSwitch();
		panel->addChild(input);
		bindSlot<attr::InputData::value>(*input, poll<bool>([]() -> Opt<bool> { return None; }));
		::hg::discard = run();
		tick(window);
		ASSERT_FALSE(input->isEnabled());
		s32 changes = 0;
		::hg::discard = input->onInputChange([&changes](ref<const InputChangeEvent>) {
			++changes;
			return EventResponse::eConsumed;
		});
		const auto before = input->value();

		EXPECT_FALSE(click(*input).isConsumed());
		EXPECT_EQ(input->value(), before);
		EXPECT_EQ(changes, 0);
	}

	TEST_F(Binding, SwitchWithoutAValueShowsNeitherState) {
		const auto input = uikit::makeInputSwitch();
		panel->addChild(input);
		auto present = false;
		auto value = true;
		bindSlot<attr::InputData::value>(*input, poll<bool>([&present, &value]() -> Opt<bool> {
			if (present) {
				return Some(static_cast<bool>(value));
			}

			return None;
		}));
		::hg::discard = run();
		tick(window);
		EXPECT_EQ(knobOf(*input), String { uikit::UikitComponentNames::checkboxGlyphOff });

		present = true;
		::hg::discard = run(1s);
		tick(window);

		EXPECT_EQ(knobOf(*input), String { uikit::UikitComponentNames::toggleKnob });
		EXPECT_TRUE(input->getContent()->isOn());

		present = false;
		::hg::discard = run(1s);
		tick(window);

		EXPECT_EQ(knobOf(*input), String { uikit::UikitComponentNames::checkboxGlyphOff });

		present = true;
		value = false;
		::hg::discard = run(1s);
		tick(window);

		EXPECT_EQ(knobOf(*input), String { uikit::UikitComponentNames::toggleKnob });
		EXPECT_FALSE(input->getContent()->isOn());
	}

	TEST_F(Binding, BoundValueFollowsAfterCommit) {
		const auto input = uikit::makeInputSwitch();
		panel->addChild(input);

		Signal<bool> signal { true };
		bindSlot<attr::InputData::value>(*input, signal.source());
		::hg::discard = run();
		tick(window);

		// The click path never dirties a switch itself; only a dirty one shows that the click commits
		input->markAsDirty();
		::hg::discard = click(*input);
		tick(window);
		ASSERT_FALSE(input->getContent()->isOn());

		signal.set(false);
		::hg::discard = run(1s);
		tick(window);
		signal.set(true);
		::hg::discard = run(1s);
		tick(window);

		EXPECT_TRUE(input->getContent()->isOn());
	}

	TEST_F(Binding, EnableSettlesADirtyInput) {
		const auto input = uikit::makeInputSwitch();
		input->markAsDirty();
		input->disable();
		ASSERT_TRUE(input->isDirty());

		input->enable();

		EXPECT_TRUE(input->isEnabled());
		EXPECT_TRUE(input->isPristine());
	}

	TEST_F(Binding, SteadyStateAllocatesNothing) {
		using number_type = uikit::InputFloat::value_type;

		const auto allocations = []() -> u64 {
			#if defined(HG_ALLOC_GATE)
			return ::hg::engine::memory::gate::thisThread().totalAllocs;
			#else
			return 0u;
			#endif
		};

		auto number = number_type { 1000 };
		u32 units = 7u;
		Signal<number_type> signal { number };

		Vector<sptr<uikit::InputFloat>> polled {};
		Vector<sptr<uikit::Text>> texts {};
		Vector<sptr<uikit::InputFloat>> signalled {};

		u32 numberReads = 0u;
		u32 textReads = 0u;

		for (auto i = 0; i < 40; ++i) {
			polled.emplace_back(uikit::makeInputFloat());
			panel->addChild(polled.back());
			bindSlot<attr::InputData::value>(*polled.back(), poll<number_type>(
				[&number, &numberReads] {
					++numberReads;
					return number;
				}
			));

			texts.emplace_back(mounted());
			auto source = poll<u32>(
				[&units, &textReads] {
					++textReads;
					return units;
				}
			);
			bindText(*texts.back(), std::move(source) | format("{} units of a long label"));
		}
		for (auto i = 0; i < 20; ++i) {
			signalled.emplace_back(uikit::makeInputFloat());
			panel->addChild(signalled.back());
			bindSlot<attr::InputData::value>(*signalled.back(), signal.source());
		}

		/* Stays within four digits. */
		u32 step = 0u;
		const auto change = [&] {
			number = static_cast<number_type>(1000u + ++step % 1000u);
			signal.set(number);
		};

		/* The scheduler swaps two buffers, so the warm-up has to grow both with the changing pattern. */
		for (auto elapsed = 0ms; elapsed < 2s; elapsed += 16ms) {
			change();
			run();
		}

		/* A poll may gain or lose one period per binding at the ends of the 9.6 s phase, a signal may not. */
		const auto expectReads = [&](const ptr<const char> phase_, const u32 ran_, const u32 signals_) {
			const auto signals = ran_ - numberReads - textReads;
			std::println("{}: numbers {}, texts {}, signals {}", phase_, numberReads, textReads, signals);
			EXPECT_GE(numberReads, 11520u - 40u);
			EXPECT_LE(numberReads, 11520u + 40u);
			EXPECT_GE(textReads, 1536u - 40u);
			EXPECT_LE(textReads, 1536u + 40u);
			EXPECT_EQ(signals, signals_);
		};

		auto ran = 0u;
		numberReads = textReads = 0u;
		auto before = allocations();
		for (auto i = 0; i < 600; ++i) {
			ran += run();
		}
		const auto unchanged = allocations() - before;
		expectReads("unchanged", ran, 0u);
		EXPECT_EQ(unchanged, 0u);

		ran = 0u;
		numberReads = textReads = 0u;
		before = allocations();
		for (auto i = 0; i < 600; ++i) {
			change();
			ran += run();
		}
		const auto changing = allocations() - before;
		expectReads("changing", ran, 20u * 600u);
		EXPECT_EQ(changing, 0u);

		for (const auto& input : signalled) {
			EXPECT_EQ(input->value(), number);
		}
		/* One 30 Hz period spans at most two changes. */
		for (const auto& input : polled) {
			EXPECT_GE(input->value(), number - 2);
			EXPECT_LE(input->value(), number);
		}
		for (const auto& text : texts) {
			EXPECT_EQ(text->getText(), "7 units of a long label");
		}

		#if defined(HG_ALLOC_GATE)
		/* Called directly, a new expression could be elided. */
		before = allocations();
		::operator delete(::operator new(64u));
		EXPECT_GT(allocations(), before);
		#else
		GTEST_SKIP() << "allocation count needs HELIOGRIM_ALLOC_GATE; the bound values were checked";
		#endif
	}
}

/**/

namespace {
	EventReply click(ref<uikit::InputSwitch> input_) {
		const engine::input::event::MouseButtonEvent event {
			math::ivec2 { 0 },
			::hg::engine::input::mouse::left,
			true,
			0u
		};
		return input_.getContent()->invokeOnMouseButtonDown(event);
	}

	String knobOf(ref<uikit::InputSwitch> input_) {
		const auto row = Cast<uikit::HorizontalLayout>((*input_.getContent()->children())[1]);
		const auto knob = row != nullptr ? Cast<uikit::Surface>((*row->children())[1]) : nullptr;
		return knob != nullptr ? String { knob->component } : String {};
	}
}
