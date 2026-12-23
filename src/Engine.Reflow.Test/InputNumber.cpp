#include "pch.h"

/**/

#include "RouterFixture.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Module;
import Engine.Platform;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg;
using namespace hg::engine::reflow;
using namespace ReflowModule;

namespace hg::test {
	namespace {
		namespace keys = ::hg::engine::input::key;
		namespace mod = ::hg::engine::input::mod;

		class CommaClipboardPlatform final :
			public engine::Platform {
		public:
			String content = "1,5";

		public:
			void tidy() override {}

			void setup() override {}

			[[nodiscard]] ref<engine::async::AffineThread> platformThread() const noexcept override { std::abort(); }

			[[nodiscard]] Future<uptr<engine::platform::NativeWindow>> makeNativeWindow(
				const string_view,
				cref<math::Extent2i32>
			) override { std::abort(); }

			[[nodiscard]] Future<bool> destroyNativeWindow(mref<uptr<engine::platform::NativeWindow>>) override { std::abort(); }

			[[nodiscard]] Vector<engine::platform::DisplayInfo> displays() const override { return {}; }

			[[nodiscard]] String clipboardText() const override { return content; }

			void setClipboardText(const StringView) override {}

			void clearTextComposition() override {}
		};
	}

	template <class Input_>
	class InputNumberFixture :
		public RouterFixture {
	public:
		sptr<Input_> input;
		Vector<InputChangePhase> phases;
		Vector<typename Input_::value_type> deltas;

	public:
		void SetUp() override {
			RouterFixture::SetUp();
			if constexpr (std::is_same_v<Input_, uikit::InputFloat>) {
				input = uikit::makeInputFloat();
			} else {
				input = uikit::makeInputIntegral();
			}
			mount(input);
		}

		void listen() {
			::hg::discard = input->onInputChange([this](ref<const InputChangeEvent> event_) {
				phases.push_back(event_.phase);
				deltas.push_back(input->gestureDelta());
				return EventResponse::eConsumed;
			});
		}

		void type(const StringView text_) {
			router.focus(window, input);
			text(text_);
		}

		void commit(const StringView text_) {
			type(text_);
			key(keys::enter);
		}

		void paste(const StringView content_) {
			engine::core::Modules modules {};
			CommaClipboardPlatform platform {};
			platform.content = content_;
			modules.addRootModule(static_cast<ref<engine::Platform>>(platform));

			router.focus(window, input);
			key('v', mod::ctrl);
			modules.removeRootModule(static_cast<ref<engine::Platform>>(platform));
		}

		void blurAndTick() {
			router.blur(window);
			tick(window);
		}

		[[nodiscard]] bool has(const InteractiveStateFlagBits state_) const {
			return (input->styleStates().unwrap & static_cast<u8>(state_)) != 0u;
		}

		[[nodiscard]] bool invalid() const {
			return has(InteractiveStateFlagBits::eInvalid);
		}

		[[nodiscard]] bool warning() const {
			return has(InteractiveStateFlagBits::eWarning);
		}

		[[nodiscard]] sptr<uikit::Text> valueText() const {
			return input->valueText();
		}
	};

	using InputFloat = InputNumberFixture<uikit::InputFloat>;
	using InputIntegral = InputNumberFixture<uikit::InputIntegral>;

	TEST_F(InputFloat, UnparsableCommitIsRejected) {

		input->setValue(3.);
		for (const auto* const entry : { "-", "." }) {
			EXPECT_NO_THROW(commit(entry));
			EXPECT_EQ(input->value(), 3.);
			EXPECT_TRUE(invalid());
			router.blur(window);
		}
	}

	TEST_F(InputFloat, SetEditTextValidatesLive) {

		input->setValue(3.);
		input->setEditText("1.2.3");
		EXPECT_EQ(input->edit().text(), "1.2.3");
		EXPECT_TRUE(invalid());
		EXPECT_TRUE(input->isDirty());
		EXPECT_EQ(input->value(), 3.);

		input->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { 0., 1. });
		input->setEditText("5");
		input->updateValueAndValidity(true, false);
		EXPECT_EQ(input->value(), 3.);
		EXPECT_TRUE(invalid());
	}

	TEST_F(InputIntegral, SetEditTextValidatesLive) {

		input->setValue(7);
		input->setEditText("1e");
		EXPECT_EQ(input->edit().text(), "1e");
		EXPECT_TRUE(invalid());
		EXPECT_TRUE(input->isDirty());
		EXPECT_EQ(input->value(), 7);
	}

	TEST_F(InputFloat, EnterCommitsAndSelectsAll) {

		input->setValue(1.5);
		router.focus(window, input);
		text("2");
		key(keys::enter);

		EXPECT_EQ(input->value(), 2.0);
		EXPECT_EQ(input->edit().selectedText(), input->edit().text());
	}

	TEST_F(InputIntegral, EnterCommitsAndSelectsAll) {

		input->setValue(7);
		router.focus(window, input);
		text("9");
		key(keys::enter);

		EXPECT_EQ(input->value(), 9);
		EXPECT_EQ(input->edit().selectedText(), input->edit().text());
	}

	TEST_F(InputFloat, EnterOnInvalidTextSelectsIt) {

		input->setValue(3.);
		commit("1e");

		EXPECT_EQ(input->value(), 3.);
		EXPECT_EQ(input->edit().text(), "1e");
		EXPECT_TRUE(invalid());
		EXPECT_EQ(input->edit().selectedText(), "1e");
	}

	TEST_F(InputFloat, EscapeOnPristineFieldBlurs) {

		auto changes = 0u;
		::hg::discard = input->onInputChange([&changes](ref<const InputChangeEvent>) {
			++changes;
			return EventResponse::eConsumed;
		});
		input->setValue(3.);
		router.focus(window, input);

		EXPECT_TRUE(key(keys::escape).isConsumed());
		EXPECT_FALSE(input->state().isFocus());
		EXPECT_EQ(changes, 0u);
	}

	TEST_F(InputIntegral, EscapeOnDirtyEditRevertsAndIsConsumed) {

		input->setValue(7);
		type("9");

		EXPECT_TRUE(key(keys::escape).isConsumed());
		EXPECT_EQ(input->edit().text(), "7");
		EXPECT_TRUE(input->state().isFocus());
	}

	TEST_F(InputFloat, InvalidShowsWhileTyping) {

		type("1e");
		EXPECT_TRUE(invalid());

		text("2");
		EXPECT_FALSE(invalid());
	}

	TEST_F(InputFloat, OutOfRangeCommitIsInvalidAndKeepsValue) {

		input->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { 0., 1. });
		input->setValue(0.5);
		listen();

		commit("5");
		EXPECT_EQ(input->value(), 0.5);
		EXPECT_EQ(input->edit().text(), "5");
		EXPECT_TRUE(invalid());
		EXPECT_TRUE(input->isDirty());
		EXPECT_FALSE(warning());
		EXPECT_TRUE(phases.empty());
	}

	TEST_F(InputFloat, OutOfRangeBlurKeepsLastValue) {

		input->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { 0., 1. });
		input->setValue(0.5);
		listen();

		type("5");
		blurAndTick();
		EXPECT_EQ(input->value(), 0.5);
		EXPECT_EQ(input->edit().text(), "5");
		EXPECT_TRUE(invalid());
		EXPECT_TRUE(input->isDirty());
		EXPECT_FALSE(warning());
		EXPECT_TRUE(phases.empty());
	}

	TEST_F(InputFloat, OutOfRangeShowsInvalidWhileTyping) {

		input->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { 0., 1. });

		type("5");
		EXPECT_TRUE(invalid());

		key(keys::backspace);
		text("0");
		EXPECT_FALSE(invalid());
	}

	TEST_F(InputFloat, RejectedTextStaysAfterBlur) {

		input->setValue(3.);
		type("1e");
		blurAndTick();

		EXPECT_EQ(input->value(), 3.);
		EXPECT_EQ(input->edit().text(), "1e");
		EXPECT_TRUE(invalid());
	}

	TEST_F(InputFloat, PressOnUnfocusableSiblingBlursAndCommits) {
		const auto sibling = make_sptr<Leaf>("sibling", &log);
		size(sibling, 20.F);
		mount(a);
		a->clearChildren();
		a->addChild(sibling);
		a->addChild(input);
		tick(window);
		type("7");

		mouse(5, 5, true);

		EXPECT_FALSE(input->state().isFocus());
		EXPECT_EQ(input->value(), 7);
	}

	TEST_F(InputFloat, LettersAreFiltered) {

		type("a1x.b5");
		EXPECT_EQ(input->edit().text(), "1.5");
	}

	TEST_F(InputFloat, DecimalCommaIsTypedAsPoint) {

		commit("2,5");
		EXPECT_EQ(input->value(), 2.5);
	}

	TEST_F(InputFloat, PastedDecimalCommaReadsAsPoint) {

		engine::core::Modules modules {};
		CommaClipboardPlatform platform {};
		modules.addRootModule(static_cast<ref<engine::Platform>>(platform));

		router.focus(window, input);
		key('v', mod::ctrl);
		key(keys::enter);
		modules.removeRootModule(static_cast<ref<engine::Platform>>(platform));

		EXPECT_EQ(input->value(), 1.5);
	}

	TEST_F(InputFloat, EmptyCommitIsZero) {

		input->setValue(3.);
		router.focus(window, input);
		key(keys::backspace);
		key(keys::enter);

		EXPECT_EQ(input->value(), 0.);
		EXPECT_FALSE(invalid());
	}

	TEST_F(InputFloat, NonFiniteCommitIsRejected) {

		for (const auto value : { std::numeric_limits<f64>::quiet_NaN(), std::numeric_limits<f64>::infinity() }) {
			input->setValue(value);
			router.focus(window, input);
			// Only a dirty field commits; this edits the field and restores its text
			key(keys::end);
			text("1");
			key(keys::backspace);
			key(keys::enter);

			EXPECT_TRUE(invalid()) << value;
			EXPECT_FALSE(std::isfinite(input->value())) << value;
			router.blur(window);
		}
	}

	TEST_F(InputFloat, CaretAndSelectionShownWhileFocused) {

		input->setValue(2.5);
		router.focus(window, input);
		const auto marks = valueText()->editMarks();
		ASSERT_TRUE(marks != None);
		EXPECT_EQ(marks->anchor, 0uz);
		EXPECT_EQ(marks->caret, 3uz);

		router.blur(window);
		EXPECT_TRUE(valueText()->editMarks() == None);
	}

	TEST_F(InputFloat, NarrowingDoesNotOvershootLimit) {

		// 0.1 rounds up in f32
		input->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { 0., 0.1 });

		commit("0.1");
		EXPECT_EQ(input->value(), 0.1);
		EXPECT_FALSE(warning());
	}

	TEST_F(InputIntegral, EmptyCommitIsZero) {

		input->setValue(7);
		router.focus(window, input);
		key(keys::backspace);
		key(keys::enter);

		EXPECT_EQ(input->value(), 0);
		EXPECT_FALSE(invalid());
	}

	TEST_F(InputIntegral, PasteWithOtherCharactersIsRejected) {

		input->setValue(7);
		paste("2.5");
		EXPECT_EQ(input->edit().text(), "7");

		key(keys::enter);
		EXPECT_EQ(input->value(), 7);
	}

	TEST_F(InputIntegral, PasteOfMinusIntoUnsignedIsRejected) {

		input->getDataAttributes().update<attr::InputData::precision>(uikit::InputIntegralPrecision::eU8);
		input->setValue(7);
		paste("-5");
		EXPECT_EQ(input->edit().text(), "7");
	}

	TEST_F(InputIntegral, PasteOfDigitsIsAccepted) {

		paste("42");
		key(keys::enter);
		EXPECT_EQ(input->value(), 42);
	}

	TEST_F(InputIntegral, PressOnUnfocusableSiblingBlursAndCommits) {
		const auto sibling = make_sptr<Leaf>("sibling", &log);
		size(sibling, 20.F);
		mount(a);
		a->clearChildren();
		a->addChild(sibling);
		a->addChild(input);
		tick(window);
		type("7");

		mouse(5, 5, true);

		EXPECT_FALSE(input->state().isFocus());
		EXPECT_EQ(input->value(), 7);
	}

	TEST_F(InputIntegral, MinusIsTyped) {

		commit("-3");
		EXPECT_EQ(input->value(), -3);
	}

	TEST_F(InputIntegral, OverflowIsRejected) {

		input->setValue(7);
		EXPECT_NO_THROW(commit("99999999999999999999"));
		EXPECT_EQ(input->value(), 7);
		EXPECT_TRUE(invalid());
	}

	TEST_F(InputIntegral, PrecisionRangeIsInvalidAndFiltersMinus) {

		input->getDataAttributes().update<attr::InputData::precision>(uikit::InputIntegralPrecision::eU8);
		listen();

		commit("-300");
		EXPECT_EQ(input->edit().text(), "300");
		EXPECT_EQ(input->value(), 0);
		EXPECT_TRUE(invalid());
		EXPECT_TRUE(phases.empty());
	}

	TEST_F(InputIntegral, OutOfRangeCommitIsInvalidAndKeepsValue) {

		input->getDataAttributes().update<attr::InputData::limits>(math::vec2_t<s64> { 0, 10 });
		input->setValue(5);
		listen();

		commit("50");
		EXPECT_EQ(input->value(), 5);
		EXPECT_EQ(input->edit().text(), "50");
		EXPECT_TRUE(invalid());
		EXPECT_TRUE(input->isDirty());
		EXPECT_FALSE(warning());
		EXPECT_TRUE(phases.empty());
	}

	TEST_F(InputFloat, UpDownStepByStep) {

		input->setValue(1.);
		listen();
		router.focus(window, input);

		EXPECT_TRUE(key(keys::up).isConsumed());
		EXPECT_NEAR(input->value(), 1.1, 1e-6);
		EXPECT_EQ(input->edit().selectedText(), input->edit().text());
		ASSERT_EQ(phases.size(), 1uz);
		EXPECT_EQ(phases[0], InputChangePhase::eCommit);
		EXPECT_NEAR(deltas[0], 0.1, 1e-6);
		EXPECT_EQ(input->gestureDelta(), 0.);

		key(keys::down);
		key(keys::down);
		EXPECT_NEAR(input->value(), 0.9, 1e-6);
	}

	TEST_F(InputFloat, ShiftStepIsFine) {

		input->setValue(1.);
		router.focus(window, input);
		key(keys::up, mod::shift);

		EXPECT_NEAR(input->value(), 1.01, 1e-6);
	}

	TEST_F(InputFloat, CtrlStepIsCoarse) {

		input->setValue(1.);
		router.focus(window, input);

		EXPECT_TRUE(key(keys::up, mod::ctrl).isConsumed());
		EXPECT_NEAR(input->value(), 2., 1e-6);

		// Ctrl wins over Shift
		EXPECT_TRUE(key(keys::down, mod::ctrl | mod::shift).isConsumed());
		EXPECT_NEAR(input->value(), 1., 1e-6);
	}

	TEST_F(InputFloat, CtrlStepClamps) {

		input->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { 0., 1.5 });
		input->setValue(1.);
		router.focus(window, input);
		key(keys::up, mod::ctrl);

		EXPECT_EQ(input->value(), 1.5);
		EXPECT_TRUE(warning());
	}

	TEST_F(InputIntegral, UpDownStepByStep) {

		input->setValue(7);
		router.focus(window, input);

		key(keys::up);
		EXPECT_EQ(input->value(), 8);
		key(keys::down);
		EXPECT_EQ(input->value(), 7);
	}

	TEST_F(InputIntegral, ShiftStepIsOne) {

		input->getDataAttributes().update<attr::InputData::step>(5);
		router.focus(window, input);

		key(keys::up);
		EXPECT_EQ(input->value(), 5);
		key(keys::up, mod::shift);
		EXPECT_EQ(input->value(), 6);
	}

	TEST_F(InputIntegral, CtrlStepIsTen) {

		input->getDataAttributes().update<attr::InputData::step>(5);
		input->setValue(7);
		router.focus(window, input);

		EXPECT_TRUE(key(keys::down, mod::ctrl).isConsumed());
		EXPECT_EQ(input->value(), -43);
		key(keys::up, mod::ctrl | mod::shift);
		EXPECT_EQ(input->value(), 7);
	}

	TEST_F(InputFloat, StepClampsAndWarns) {

		input->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { 0., 1. });
		input->setValue(1.);
		listen();
		router.focus(window, input);
		key(keys::up);

		EXPECT_EQ(input->value(), 1.);
		EXPECT_TRUE(warning());
		ASSERT_EQ(phases.size(), 1uz);
		EXPECT_EQ(phases[0], InputChangePhase::eCommit);
		EXPECT_EQ(deltas[0], 0.);
	}

	TEST_F(InputIntegral, StepAtTypeMaxSaturates) {

		input->getDataAttributes().update<attr::InputData::precision>(uikit::InputIntegralPrecision::eU8);
		input->setValue(255);
		router.focus(window, input);
		key(keys::up);

		EXPECT_EQ(input->value(), 255);
		EXPECT_TRUE(warning());

		constexpr auto max = std::numeric_limits<s64>::max();
		input->getDataAttributes().update<attr::InputData::precision>(uikit::InputIntegralPrecision::eS64);
		input->getDataAttributes().update<attr::InputData::limits>(math::vec2_t<s64> { 0, max });
		input->setValue(max);
		key(keys::up);

		EXPECT_EQ(input->value(), max);
		EXPECT_TRUE(warning());
	}

	TEST_F(InputIntegral, StepSaturatesAtUserAndSignedLimits) {

		input->getDataAttributes().update<attr::InputData::limits>(math::vec2_t<s64> { 0, 10 });
		input->setValue(10);
		router.focus(window, input);
		key(keys::up);

		EXPECT_EQ(input->value(), 10);
		EXPECT_TRUE(warning());

		constexpr auto min = std::numeric_limits<s64>::min();
		input->getDataAttributes().update<attr::InputData::limits>(math::vec2_t<s64> { min, 0 });
		input->setValue(min);
		key(keys::down);

		EXPECT_EQ(input->value(), min);
		EXPECT_TRUE(warning());
	}

	TEST_F(InputFloat, StepCommitIsSettledBeforeTheEvent) {

		input->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { 0., 1. });
		auto dirty = true;
		auto warned = false;
		::hg::discard = input->onInputChange([this, &dirty, &warned](ref<const InputChangeEvent>) {
			dirty = input->isDirty();
			warned = warning();
			return EventResponse::eConsumed;
		});

		type("1");
		key(keys::up);

		EXPECT_FALSE(dirty);
		EXPECT_TRUE(warned);
	}

	TEST_F(InputIntegral, StepCommitIsSettledBeforeTheEvent) {

		input->getDataAttributes().update<attr::InputData::limits>(math::vec2_t<s64> { 0, 10 });
		auto dirty = true;
		auto warned = false;
		::hg::discard = input->onInputChange([this, &dirty, &warned](ref<const InputChangeEvent>) {
			dirty = input->isDirty();
			warned = warning();
			return EventResponse::eConsumed;
		});

		type("10");
		key(keys::up);

		EXPECT_FALSE(dirty);
		EXPECT_TRUE(warned);
	}

	TEST_F(InputFloat, ZeroStepFallsBackToDefault) {

		input->getDataAttributes().update<attr::InputData::step>(0.);
		input->setValue(1.);
		router.focus(window, input);
		key(keys::up);

		EXPECT_NEAR(input->value(), 1.1, 1e-6);
	}

	TEST_F(InputIntegral, ZeroStepSendsNothing) {

		input->getDataAttributes().update<attr::InputData::step>(0);
		listen();
		router.focus(window, input);

		EXPECT_TRUE(key(keys::up).isConsumed());
		EXPECT_TRUE(phases.empty());
	}

	TEST_F(InputFloat, StepOnInvalidTextIsNoOp) {

		listen();
		type("1e");

		EXPECT_TRUE(key(keys::up).isConsumed());
		EXPECT_TRUE(phases.empty());
		EXPECT_EQ(input->edit().text(), "1e");
		EXPECT_TRUE(invalid());
	}

	TEST_F(InputFloat, StepOnOutOfRangeTextIsNoOp) {

		input->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { 0., 1. });
		listen();
		type("5");

		EXPECT_TRUE(key(keys::up).isConsumed());
		EXPECT_TRUE(phases.empty());
		EXPECT_EQ(input->edit().text(), "5");
		EXPECT_TRUE(invalid());
	}

	TEST_F(InputIntegral, StepOnOutOfRangeTextIsNoOp) {

		input->getDataAttributes().update<attr::InputData::limits>(math::vec2_t<s64> { 0, 10 });
		listen();
		type("50");

		EXPECT_TRUE(key(keys::up).isConsumed());
		EXPECT_TRUE(phases.empty());
		EXPECT_EQ(input->edit().text(), "50");
		EXPECT_TRUE(invalid());
	}

	TEST_F(InputFloat, StepFromTypedText) {

		input->setValue(1.);
		type("2");
		key(keys::up);

		EXPECT_NEAR(input->value(), 2.1, 1e-6);
	}

	TEST_F(InputFloat, StepIgnoredDuringComposition) {

		listen();
		router.focus(window, input);
		router.route(window, engine::input::event::TextInputEvent { String { "1" }, true });
		key(keys::up);

		EXPECT_TRUE(phases.empty());
		EXPECT_EQ(input->edit().composition(), "1");
	}

	TEST_F(InputFloat, CommitPhaseIsDefault) {

		listen();
		commit("2");

		ASSERT_EQ(phases.size(), 1uz);
		EXPECT_EQ(phases[0], InputChangePhase::eCommit);
		EXPECT_EQ(deltas[0], 0.);
	}
}
