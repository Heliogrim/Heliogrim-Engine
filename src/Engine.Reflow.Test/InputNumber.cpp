#include "pch.h"

/**/

#include <Engine.Reflow.Uikit/Molecule/Input/InputFloatInternal.hpp>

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
		[[nodiscard]] sptr<uikit::Surface> fixedWidthPart(const f32 width_);
	}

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
				cref<math::Extent2i32>,
				const engine::platform::WindowFrame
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
			return input->styleStates() & state_;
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

		[[nodiscard]] s32 midY() const {
			const auto& layout = input->getLayoutState();
			return static_cast<s32>(layout.layoutOffset.y + layout.layoutSize.y / 2.F);
		}

		void press(const s32 x_ = 20) {
			mouse(x_, midY(), true, ::hg::engine::input::mouse::left);
		}

		// A move with the left button held
		EventReply drag(const s32 x_, const u32 modifier_ = 0u) {
			return move(static_cast<f32>(x_), static_cast<f32>(midY()), 1u, modifier_);
		}

		void release(const s32 x_ = 20) {
			mouse(x_, midY(), false, ::hg::engine::input::mouse::left);
		}
	};

	using InputFloat = InputNumberFixture<uikit::InputFloat>;
	using InputIntegral = InputNumberFixture<uikit::InputIntegral>;

	TEST(InputFloatNumber, SameNumberCountsNanAsEqual) {
		constexpr auto nan = std::numeric_limits<f64>::quiet_NaN();
		EXPECT_TRUE(uikit::sameNumber(1.5, 1.5));
		EXPECT_FALSE(uikit::sameNumber(1.5, 2.5));
		EXPECT_TRUE(uikit::sameNumber(nan, nan));
		EXPECT_FALSE(uikit::sameNumber(nan, 1.5));
		EXPECT_FALSE(uikit::sameNumber(1.5, nan));
		EXPECT_TRUE(uikit::sameNumber(0., -0.));
	}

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

	TEST_F(InputFloat, ClickBelowThresholdEntersEditing) {

		input->setValue(1.);
		listen();
		tick(window);
		press();
		drag(22);
		release(22);

		EXPECT_TRUE(phases.empty());
		EXPECT_EQ(window->getFocusTarget(), input);
		EXPECT_FALSE(input->isScrubbing());
		EXPECT_EQ(input->edit().text(), "1");
	}

	TEST_F(InputFloat, ScrubSensitivityShiftAndCtrl) {

		input->setValue(1.);
		press();

		drag(30);
		EXPECT_NEAR(input->value(), 1.1, 1e-6);
		drag(30, mod::shift);
		EXPECT_NEAR(input->value(), 1.1, 1e-6);
		drag(40, mod::shift);
		EXPECT_NEAR(input->value(), 1.11, 1e-6);
		drag(42, mod::ctrl);
		EXPECT_NEAR(input->value(), 1.31, 1e-6);
		drag(43, mod::ctrl | mod::shift);
		EXPECT_NEAR(input->value(), 1.41, 1e-6);
	}

	TEST_F(InputFloat, CtrlScrubMovesTenfoldFromWhereItIs) {

		input->setValue(25.5);
		press();
		drag(30);
		EXPECT_NEAR(input->value(), 25.6, 1e-6);

		drag(30, mod::ctrl);
		EXPECT_NEAR(input->value(), 25.6, 1e-6);
		drag(40, mod::ctrl);
		EXPECT_NEAR(input->value(), 26.6, 1e-6);

		drag(40);
		EXPECT_NEAR(input->value(), 26.6, 1e-6);
		drag(50);
		EXPECT_NEAR(input->value(), 26.7, 1e-6);
	}

	TEST_F(InputFloat, CtrlScrubClampsAtLimits) {

		input->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { 0., 25.7 });
		input->setValue(25.2);
		press();
		drag(24, mod::ctrl);

		EXPECT_NEAR(input->value(), 25.6, 1e-6);
		EXPECT_FALSE(warning());

		drag(30, mod::ctrl);

		EXPECT_NEAR(input->value(), 25.7, 1e-6);
		EXPECT_TRUE(warning());
	}

	TEST_F(InputFloat, CtrlScrubClampsAtLowerLimit) {

		input->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { 5.3, 25.7 });
		input->setValue(5.8);
		press();
		drag(16, mod::ctrl);

		EXPECT_NEAR(input->value(), 5.4, 1e-6);
		EXPECT_FALSE(warning());

		drag(-20, mod::ctrl);

		EXPECT_NEAR(input->value(), 5.3, 1e-6);
		EXPECT_TRUE(warning());
	}

	TEST_F(InputIntegral, CtrlScrubClampsAtLimits) {

		input->getDataAttributes().update<attr::InputData::limits>(math::vec2_t<s64> { 0, 20 });
		input->setValue(7);
		press();
		drag(30, mod::ctrl);

		EXPECT_EQ(input->value(), 17);
		EXPECT_FALSE(warning());

		drag(40, mod::ctrl);

		EXPECT_EQ(input->value(), 20);
		EXPECT_TRUE(warning());
	}

	TEST_F(InputIntegral, CtrlScrubMovesTenfold) {

		input->setValue(7);
		press();
		drag(34, mod::ctrl);
		EXPECT_EQ(input->value(), 21);

		drag(34);
		EXPECT_EQ(input->value(), 21);
		drag(44);
		EXPECT_EQ(input->value(), 22);

		drag(44, mod::ctrl | mod::shift);
		EXPECT_EQ(input->value(), 22);
		drag(46, mod::ctrl | mod::shift);
		EXPECT_EQ(input->value(), 24);
	}

	TEST_F(InputIntegral, ScrubRoundsToWhole) {

		input->setValue(7);
		press();
		drag(34);

		EXPECT_EQ(input->value(), 8);
	}

	TEST_F(InputFloat, ScrubClampsAtLimits) {

		input->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { 0., 2. });
		input->setValue(1.);
		press();
		drag(20 - 500);

		EXPECT_EQ(input->value(), 0.);
		EXPECT_TRUE(warning());

		release(20 - 500);
		EXPECT_TRUE(warning());
	}

	TEST_F(InputIntegral, ScrubClampsAtTypeLimits) {

		input->getDataAttributes().update<attr::InputData::precision>(uikit::InputIntegralPrecision::eU8);
		input->setValue(250);
		press();
		drag(10'020);

		EXPECT_EQ(input->value(), 255);
		EXPECT_TRUE(warning());
	}

	TEST_F(InputIntegral, ScrubSaturatesAtTheWidestType) {

		constexpr auto max = std::numeric_limits<s64>::max();
		input->setValue(max - 1);
		press();
		drag(10'020);

		EXPECT_EQ(input->value(), max);
	}

	TEST_F(InputFloat, ShiftDuringScrubScalesOnlyWhatFollows) {

		input->setValue(1.);
		press();

		drag(30, mod::shift);
		EXPECT_NEAR(input->value(), 1.01, 1e-6);
		drag(30);
		EXPECT_NEAR(input->value(), 1.01, 1e-6);
		drag(40);
		EXPECT_NEAR(input->value(), 1.11, 1e-6);
		drag(40, mod::shift);
		EXPECT_NEAR(input->value(), 1.11, 1e-6);
		drag(50, mod::shift);
		EXPECT_NEAR(input->value(), 1.12, 1e-6);
		drag(50);
		drag(60);
		EXPECT_NEAR(input->value(), 1.22, 1e-6);
	}

	TEST_F(InputFloat, CtrlWinsOverShiftDuringScrub) {

		input->setValue(1.);
		press();
		drag(34);
		drag(134, mod::shift);
		EXPECT_NEAR(input->value(), 1.24, 1e-6);

		drag(134, mod::shift | mod::ctrl);
		EXPECT_NEAR(input->value(), 1.24, 1e-6);
		drag(144, mod::shift | mod::ctrl);
		EXPECT_NEAR(input->value(), 2.24, 1e-6);

		drag(144, mod::shift);
		EXPECT_NEAR(input->value(), 2.24, 1e-6);
		drag(154, mod::shift);
		EXPECT_NEAR(input->value(), 2.25, 1e-6);
	}

	TEST_F(InputFloat, ShiftAtALimitContinuesFromIt) {

		input->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { 0., 2. });
		input->setValue(1.);
		press();
		drag(520);

		drag(520, mod::shift);
		EXPECT_EQ(input->value(), 2.);
		drag(510, mod::shift);
		EXPECT_NEAR(input->value(), 1.99, 1e-6);
	}

	TEST_F(InputIntegral, SlowShiftScrubKeepsTheUnroundedPosition) {

		input->setValue(7);
		press();
		drag(30);

		for (auto x = 30; x <= 90; ++x) {
			drag(x, mod::shift);
		}
		EXPECT_EQ(input->value(), 9);

		// 8.6 so far, 8.4 has to survive the rounding
		drag(70, mod::shift);
		drag(70);
		EXPECT_EQ(input->value(), 8);
		drag(72);
		EXPECT_EQ(input->value(), 9);
	}

	TEST_F(InputIntegral, ShiftDuringScrubKeepsTheValue) {

		input->setValue(7);
		press();
		drag(120);

		drag(120, mod::shift);
		EXPECT_EQ(input->value(), 17);
		drag(220, mod::shift);
		EXPECT_EQ(input->value(), 18);
		drag(220);
		EXPECT_EQ(input->value(), 18);
		drag(230, mod::ctrl);
		EXPECT_EQ(input->value(), 28);
	}

	TEST_F(InputIntegral, ShiftAtATypeLimitContinuesFromIt) {

		input->getDataAttributes().update<attr::InputData::precision>(uikit::InputIntegralPrecision::eU8);
		input->setValue(250);
		press();
		drag(520);

		drag(520, mod::shift);
		EXPECT_EQ(input->value(), 255);
		drag(420, mod::shift);
		EXPECT_EQ(input->value(), 254);
	}

	TEST_F(InputFloat, UnparsableTextDoesNotScrub) {

		listen();
		type("1e");
		press();
		drag(40);

		EXPECT_TRUE(phases.empty());
		EXPECT_EQ(input->edit().text(), "1e");
		EXPECT_FALSE(input->isScrubbing());
	}

	TEST_F(InputFloat, ScrubSendsLiveThenOneCommit) {

		input->setValue(1.);
		listen();
		press();
		drag(30);
		drag(40);
		drag(50);
		EXPECT_TRUE(has(InteractiveStateFlagBits::eDrag));
		release(50);

		const auto expected = Vector<InputChangePhase> {
			InputChangePhase::eLive,
			InputChangePhase::eLive,
			InputChangePhase::eLive,
			InputChangePhase::eCommit
		};
		EXPECT_EQ(phases, expected);
		EXPECT_NEAR(deltas.back(), 0.3, 1e-6);
		EXPECT_EQ(input->gestureDelta(), 0.);
		EXPECT_EQ(router.captured(), nullptr);
		EXPECT_FALSE(has(InteractiveStateFlagBits::eDrag));
		EXPECT_EQ(window->getFocusTarget(), input);
		EXPECT_EQ(input->edit().selectedText(), input->edit().text());
	}

	TEST_F(InputFloat, ScrubKeepsUnitText) {

		input = uikit::makeInputFloat("m");
		mount(input);
		input->setValue(0.45);
		press(100);

		drag(145);
		EXPECT_EQ(input->unitText()->getText(), "m");
		EXPECT_TRUE(has(InteractiveStateFlagBits::eDrag));

	}

	TEST_F(InputFloat, LeadingPartSitsAtTheLeftEdge) {

		const auto leading = fixedWidthPart(16.F);
		input = uikit::makeInputFloat("m", leading);
		auto& host = static_cast<ref<uikit::Stack>>(*input->children()->front());
		host.set<attr::BoxLayout::maxHeight>(ReflowUnit { ReflowUnitType::eAbsolute, 32.F });
		host.set<attr::BoxLayout::maxWidth>(ReflowUnit { ReflowUnitType::eAbsolute, 40.F });
		mount(input);
		input->setValue(123456789.);
		tick(window);

		const auto& field = input->getLayoutState();
		const auto& part = leading->getLayoutState();
		EXPECT_EQ(part.layoutOffset.x, field.layoutOffset.x);
		EXPECT_EQ(part.layoutOffset.y, field.layoutOffset.y);
		EXPECT_EQ(part.layoutSize.x, 16.F);
		EXPECT_EQ(part.layoutSize.y, field.layoutSize.y);
		EXPECT_EQ(field.layoutSize.y, 32.F);
	}

	// Without a font every hit is byte 0, so this pins the origin the hit test measures from
	TEST_F(InputFloat, CaretHitsTheTextBesideALeadingPart) {

		const auto leading = fixedWidthPart(16.F);
		input = uikit::makeInputFloat("", leading);
		mount(input);
		input->setValue(2.5);
		tick(window);

		const auto& part = leading->getLayoutState();
		const auto& value = valueText()->getLayoutState();
		ASSERT_EQ(part.layoutSize.x, 16.F);
		EXPECT_GE(value.layoutOffset.x, part.layoutOffset.x + part.layoutSize.x);

		router.focus(window, input);
		press(static_cast<s32>(value.layoutOffset.x) + 1);
		release(static_cast<s32>(value.layoutOffset.x) + 1);

		const auto marks = valueText()->editMarks();
		ASSERT_TRUE(marks != None);
		EXPECT_EQ(marks->caret, 0uz);
		EXPECT_EQ(marks->anchor, 0uz);
	}

	TEST_F(InputFloat, ScrubStartsOnTheLeadingPart) {

		const auto leading = fixedWidthPart(16.F);
		input = uikit::makeInputFloat("", leading);
		mount(input);
		input->setValue(1.);
		tick(window);

		press(8);
		release(8);
		EXPECT_EQ(window->getFocusTarget(), input);
		EXPECT_EQ(input->value(), 1.);
		blurAndTick();

		press(8);
		drag(40);
		EXPECT_TRUE(has(InteractiveStateFlagBits::eDrag));
		EXPECT_NE(input->value(), 1.);
		release(40);
	}

	TEST_F(InputFloat, WithoutLeadingPartNothingChanges) {

		const auto partsOf = [](ref<const uikit::InputFloat> field_) {
			const auto stack = field_.children()->front();
			return (*stack->children())[1]->children()->size();
		};

		// pad, value, gap, unit, pad
		EXPECT_EQ(partsOf(*uikit::makeInputFloat()), 5uz);
		EXPECT_EQ(partsOf(*uikit::makeInputFloat("m", nullptr)), 5uz);
		EXPECT_EQ(partsOf(*uikit::makeInputFloat("m", fixedWidthPart(16.F))), 6uz);
	}

	TEST_F(InputFloat, EscapeCancelsScrub) {

		input->setValue(1.);
		auto seen = 0.;
		::hg::discard = input->onInputChange([this, &seen](ref<const InputChangeEvent> event_) {
			phases.push_back(event_.phase);
			seen = input->value();
			return EventResponse::eConsumed;
		});
		press();
		drag(40);

		EXPECT_TRUE(key(keys::escape).isConsumed());
		EXPECT_EQ(input->value(), 1.);
		EXPECT_EQ(phases.back(), InputChangePhase::eCancel);
		EXPECT_EQ(seen, 1.);
		EXPECT_FALSE(has(InteractiveStateFlagBits::eDrag));
		EXPECT_EQ(router.captured(), nullptr);
	}

	TEST_F(InputFloat, ScrubEndsForGoodAfterEscape) {

		listen();
		press();
		drag(40);
		key(keys::escape);
		const auto count = phases.size();
		drag(60);

		EXPECT_EQ(phases.size(), count);
		EXPECT_FALSE(input->isScrubbing());
	}

	TEST_F(InputFloat, KeysAndTextAreInertWhileScrubbing) {

		listen();
		press();
		drag(40);
		key(keys::up);
		key(keys::enter);
		text("7");
		input->stepBy(true, false);
		drag(50);

		const auto expected = Vector<InputChangePhase> { InputChangePhase::eLive, InputChangePhase::eLive };
		EXPECT_EQ(phases, expected);
		EXPECT_NEAR(input->value(), 0.3, 1e-6);
		EXPECT_EQ(input->edit().text(), "0.3");
	}

	TEST_F(InputFloat, CaptureLossCancelsScrub) {

		input->setValue(1.);
		listen();
		press();
		drag(40);

		const auto leaf = make_sptr<Leaf>("m", &log);
		const auto handle = router.openModal(window, leaf, {});

		ASSERT_FALSE(phases.empty());
		EXPECT_EQ(phases.back(), InputChangePhase::eCancel);
		EXPECT_FALSE(has(InteractiveStateFlagBits::eDrag));
		EXPECT_EQ(input->value(), 1.);
		router.closeModal(handle);
	}

	TEST_F(InputFloat, MoveWithoutButtonCancelsScrub) {

		input->setValue(1.);
		listen();
		press();
		drag(40);
		move(50.F, static_cast<f32>(midY()), 0u);

		ASSERT_FALSE(phases.empty());
		EXPECT_EQ(phases.back(), InputChangePhase::eCancel);
		EXPECT_EQ(input->value(), 1.);
	}

	TEST_F(InputFloat, RightDragDoesNotScrub) {

		listen();
		mouse(20, midY(), true, 3u);
		move(40.F, static_cast<f32>(midY()), 4u);

		EXPECT_TRUE(phases.empty());
		EXPECT_FALSE(input->isScrubbing());
	}

	TEST_F(InputFloat, OtherButtonReleaseDoesNotEndScrub) {

		listen();
		press();
		drag(40);
		mouse(40, midY(), false, 3u);

		EXPECT_TRUE(input->isScrubbing());
		EXPECT_EQ(std::ranges::count(phases, InputChangePhase::eCommit), 0);

		release(40);

		EXPECT_FALSE(input->isScrubbing());
		EXPECT_EQ(std::ranges::count(phases, InputChangePhase::eCommit), 1);
	}

	TEST_F(InputFloat, CancelAfterTypedStartRestoresCommittedValue) {

		input->setValue(1.);
		auto cancelled = false;
		::hg::discard = input->onInputChange([this, &cancelled](ref<const InputChangeEvent> event_) {
			phases.push_back(event_.phase);
			if (event_.phase == InputChangePhase::eCancel) {
				cancelled = true;
				EXPECT_EQ(input->value(), 1.);
				EXPECT_EQ(input->gestureDelta(), 0);
			}
			return EventResponse::eConsumed;
		});

		type("2");
		press();
		drag(30);
		key(keys::escape);

		EXPECT_TRUE(cancelled);
		EXPECT_EQ(input->value(), 1.);
		EXPECT_EQ(input->edit().text(), "2");
		EXPECT_TRUE(input->isDirty());
		EXPECT_EQ(std::ranges::count(phases, InputChangePhase::eCommit), 0);
	}

	TEST_F(InputIntegral, CancelAfterTypedStartRestoresCommittedValue) {

		input->setValue(1);
		auto cancelled = false;
		::hg::discard = input->onInputChange([this, &cancelled](ref<const InputChangeEvent> event_) {
			phases.push_back(event_.phase);
			if (event_.phase == InputChangePhase::eCancel) {
				cancelled = true;
				EXPECT_EQ(input->value(), 1);
				EXPECT_EQ(input->gestureDelta(), 0);
			}
			return EventResponse::eConsumed;
		});

		type("2");
		press();
		drag(30);
		key(keys::escape);

		EXPECT_TRUE(cancelled);
		EXPECT_EQ(input->value(), 1);
		EXPECT_EQ(input->edit().text(), "2");
		EXPECT_TRUE(input->isDirty());
		EXPECT_EQ(std::ranges::count(phases, InputChangePhase::eCommit), 0);
	}

	TEST_F(InputFloat, BlurAfterTypedStartCancelsThenCommits) {

		input->setValue(1.);
		listen();
		type("2");
		press();
		drag(30);
		blurAndTick();

		const auto expected = Vector<InputChangePhase> {
			InputChangePhase::eLive,
			InputChangePhase::eCancel,
			InputChangePhase::eCommit
		};
		EXPECT_EQ(phases, expected);
		EXPECT_EQ(input->value(), 2.);
		EXPECT_FALSE(input->isDirty());
	}

	TEST_F(InputFloat, ScrubCommitWarningIsSetBeforeTheEvent) {

		input->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { 0., 2. });
		input->setValue(1.);
		auto warned = false;
		::hg::discard = input->onInputChange([this, &warned](ref<const InputChangeEvent> event_) {
			if (event_.phase == InputChangePhase::eCommit) {
				warned = warning();
			}
			return EventResponse::eConsumed;
		});

		press();
		drag(20 - 500);
		release(20 - 500);

		EXPECT_TRUE(warned);
	}

	TEST_F(InputFloat, CancelKeepsTheEarlierWarning) {

		input->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { 0., 1. });
		input->setValue(1.);
		router.focus(window, input);
		key(keys::up);
		ASSERT_TRUE(warning());

		press(100);
		drag(60);
		ASSERT_FALSE(warning());
		key(keys::escape);

		EXPECT_EQ(input->value(), 1.);
		EXPECT_TRUE(warning());
	}

	TEST_F(InputIntegral, CancelKeepsTheEarlierWarning) {

		input->getDataAttributes().update<attr::InputData::limits>(math::vec2_t<s64> { 0, 10 });
		input->setValue(10);
		router.focus(window, input);
		key(keys::up);
		ASSERT_TRUE(warning());

		press(100);
		drag(60);
		ASSERT_FALSE(warning());
		key(keys::escape);

		EXPECT_EQ(input->value(), 10);
		EXPECT_TRUE(warning());
	}

	TEST_F(InputFloat, ScrubStartsFromTypedText) {

		input->setValue(1.);
		type("2");
		press();
		drag(30);

		EXPECT_NEAR(input->value(), 2.1, 1e-6);
	}

	TEST_F(InputFloat, NanStepFallsBackToDefault) {

		input->getDataAttributes().update<attr::InputData::step>(std::numeric_limits<f64>::quiet_NaN());
		input->setValue(1.);
		router.focus(window, input);
		key(keys::up);

		EXPECT_NEAR(input->value(), 1.1, 1e-6);
	}

	TEST_F(InputFloat, ScrubWithZeroStepUsesDefault) {

		input->getDataAttributes().update<attr::InputData::step>(0.);
		input->setValue(1.);
		press();
		drag(30);

		EXPECT_NEAR(input->value(), 1.1, 1e-6);
	}

	TEST_F(InputIntegral, ScrubWithZeroStepUsesOne) {

		input->getDataAttributes().update<attr::InputData::step>(0);
		input->setValue(1);
		press();
		drag(30);

		EXPECT_EQ(input->value(), 2);
	}

	TEST_F(InputFloat, StepOnNonFiniteValueIsNoOp) {

		listen();
		router.focus(window, input);
		for (const auto value : { std::numeric_limits<f64>::infinity(), std::numeric_limits<f64>::quiet_NaN() }) {
			input->setValue(value);
			key(keys::up);
		}

		EXPECT_TRUE(phases.empty());
	}

	TEST_F(InputFloat, SinglePrecisionStepSaturatesAtTheWidestFinite) {

		input->getDataAttributes().update<attr::InputData::precision>(uikit::InputFloatPrecision::eF32);
		input->getDataAttributes().update<attr::InputData::step>(1e38);
		input->setValue(3e38);
		router.focus(window, input);
		key(keys::up);

		EXPECT_EQ(input->value(), static_cast<f64>(std::numeric_limits<f32>::max()));
	}

	TEST_F(InputFloat, NarrowedValueOnALimitIsNotAChange) {

		input->getDataAttributes().update<attr::InputData::precision>(uikit::InputFloatPrecision::eF32);
		for (const auto limit : { 0.1, 0.01 }) {
			// 0.1 as the maximum, 0.01 as the minimum
			input->getDataAttributes().update<attr::InputData::limits>(
				limit == 0.1 ? math::dvec2 { 0., limit } : math::dvec2 { limit, 1. }
			);
			input->setDefaultValue(SomeVal<f64>(limit));
			const auto narrow = static_cast<f32>(limit);

			input->setValue(static_cast<f64>(narrow));
			EXPECT_FALSE(input->isChanged()) << limit;

			const auto beyond = std::nextafter(narrow, limit == 0.1 ? 1.F : 0.F);
			input->setValue(static_cast<f64>(beyond));
			EXPECT_TRUE(input->isChanged()) << limit;
		}
	}

	TEST_F(InputFloat, EnableKeepsTheExactValue) {

		input->getDataAttributes().update<attr::InputData::precision>(uikit::InputFloatPrecision::eF32);
		input->setValue(1.23456789);
		tick(window);
		listen();

		input->disable();
		input->enable();
		EXPECT_EQ(input->value(), 1.23456789);

		input->disable();
		input->setValue(2.3456789);
		tick(window);
		input->enable();
		EXPECT_EQ(input->value(), 2.3456789);
		EXPECT_TRUE(phases.empty());
	}

	TEST_F(InputFloat, ScrubBackToStartDoesNotCommit) {

		input->setValue(1.);
		type("2");
		listen();
		const auto before = input->edit().marks();
		press();
		drag(30);
		drag(20);
		release();

		EXPECT_EQ(std::ranges::count(phases, InputChangePhase::eCommit), 0);
		ASSERT_FALSE(phases.empty());
		EXPECT_EQ(phases.back(), InputChangePhase::eCancel);
		EXPECT_EQ(input->value(), 1.);
		EXPECT_EQ(input->edit().text(), "2");
		EXPECT_TRUE(input->isDirty());
		EXPECT_EQ(input->edit().marks().caret, before.caret);
		EXPECT_EQ(input->edit().marks().anchor, before.anchor);
	}

	TEST_F(InputIntegral, JitterPastThresholdDoesNotCommit) {

		input->setValue(1);
		type("2");
		listen();
		const auto before = input->edit().marks();
		press();
		drag(24);
		release(24);

		EXPECT_EQ(std::ranges::count(phases, InputChangePhase::eCommit), 0);
		ASSERT_FALSE(phases.empty());
		EXPECT_EQ(phases.back(), InputChangePhase::eCancel);
		EXPECT_EQ(input->value(), 1);
		EXPECT_EQ(input->edit().text(), "2");
		EXPECT_TRUE(input->isDirty());
		EXPECT_EQ(input->edit().marks().caret, before.caret);
		EXPECT_EQ(input->edit().marks().anchor, before.anchor);
	}

	TEST_F(InputFloat, MoveOverInvalidTextIsNotConsumed) {

		type("1e");
		press();

		EXPECT_FALSE(drag(40).isConsumed());
		EXPECT_FALSE(input->isScrubbing());
	}

	TEST_F(InputIntegral, MoveOverInvalidTextIsNotConsumed) {

		router.focus(window, input);
		input->setEditText("1e");
		press();

		EXPECT_FALSE(drag(40).isConsumed());
		EXPECT_FALSE(input->isScrubbing());
	}

	TEST_F(InputFloat, ClickAfterEscapeCancelBehavesAsClick) {

		input->setValue(1.);
		press();
		drag(40);
		key(keys::escape);
		release(40);
		press();
		release();

		EXPECT_FALSE(input->isScrubbing());
		EXPECT_FALSE(input->edit().hasSelection());
		EXPECT_EQ(router.captured(), nullptr);
	}

	TEST_F(InputIntegral, ScrubbingIsReportedUntilTheRelease) {

		input->setValue(10);
		EXPECT_FALSE(input->isScrubbing());
		press();
		drag(40);
		EXPECT_TRUE(input->isScrubbing());
		release(40);

		EXPECT_FALSE(input->isScrubbing());
	}

	TEST_F(InputIntegral, ReleaseCommitsAndKeepsTheClampWarning) {

		input->getDataAttributes().update<attr::InputData::limits>(math::vec2_t<s64> { 0, 2 });
		input->setValue(1);
		listen();
		press();
		drag(520);
		release(520);

		ASSERT_FALSE(phases.empty());
		EXPECT_EQ(phases.back(), InputChangePhase::eCommit);
		EXPECT_EQ(input->value(), 2);
		EXPECT_TRUE(warning());
	}

	TEST_F(InputIntegral, ScrubClampsAtTheLowerLimit) {

		input->getDataAttributes().update<attr::InputData::limits>(math::vec2_t<s64> { 0, 10 });
		input->setValue(1);
		press(100);
		drag(0);

		EXPECT_EQ(input->value(), 0);
		EXPECT_TRUE(warning());
	}

	TEST_F(InputIntegral, MoveWithoutButtonCancelsScrub) {

		input->setValue(10);
		listen();
		press();
		drag(40);
		move(50.F, static_cast<f32>(midY()), 0u);

		ASSERT_FALSE(phases.empty());
		EXPECT_EQ(phases.back(), InputChangePhase::eCancel);
		EXPECT_EQ(input->value(), 10);
		EXPECT_FALSE(input->isScrubbing());
	}

	TEST_F(InputIntegral, BlurAfterTypedStartCancelsThenCommits) {

		input->setValue(1);
		listen();
		type("2");
		press();
		drag(30);
		blurAndTick();

		const auto expected = Vector<InputChangePhase> {
			InputChangePhase::eLive,
			InputChangePhase::eCancel,
			InputChangePhase::eCommit
		};
		EXPECT_EQ(phases, expected);
		EXPECT_EQ(input->value(), 2);
		EXPECT_FALSE(input->isDirty());
	}

	TEST_F(InputIntegral, KeysAndTextAreInertWhileScrubbing) {

		input->setValue(10);
		press();
		drag(40);

		EXPECT_TRUE(key(keys::up).isConsumed());
		text("7");

		EXPECT_EQ(input->value(), 12);
		EXPECT_EQ(input->edit().text(), "12");
		EXPECT_TRUE(input->isScrubbing());
	}

	TEST_F(InputIntegral, DisabledFieldDoesNotScrub) {

		input->setValue(10);
		input->disable();
		press();
		drag(60);

		EXPECT_FALSE(input->isScrubbing());
		EXPECT_EQ(input->value(), 10);
	}

	// The status has no accessor
	struct InputStatusPeek :
		InputBase {
		using InputBase::_status;
	};

	template <typename Input_>
	class InputNumberMixed :
		public InputNumberFixture<Input_> {
	public:
		std::vector<bool> mixed;

	public:
		void setMixed() {
			this->input->setMixed(true);
			this->tick(this->window);
		}

		void listenMixed() {
			::hg::discard = this->input->onInputChange([this](ref<const InputChangeEvent> event_) {
				this->phases.push_back(event_.phase);
				this->deltas.push_back(this->input->gestureDelta());
				mixed.push_back(this->input->isMixed());
				return EventResponse::eConsumed;
			});
		}

		void setStep() {
			if constexpr (std::is_same_v<Input_, uikit::InputFloat>) {
				this->input->getDataAttributes().template update<attr::InputData::step>(5.);
			} else {
				this->input->getDataAttributes().template update<attr::InputData::step>(5);
			}
		}

		void expectShown(const StringView text_, const bool word_) {
			const auto value = this->valueText();
			const auto& classes = value->getStaticClassList();
			EXPECT_EQ(value->getText(), text_);
			EXPECT_EQ(classes.contains(uikit::UikitComponentNames::fieldMixedText), word_);
			EXPECT_EQ(classes.contains(uikit::UikitComponentNames::fieldText), not word_);
		}

		void expectMixedShown() {
			EXPECT_TRUE(this->input->isMixed());
			expectShown("mixed", true);
		}
	};

	using NumberInputs = ::testing::Types<uikit::InputFloat, uikit::InputIntegral>;
	TYPED_TEST_SUITE(InputNumberMixed, NumberInputs);

	TYPED_TEST(InputNumberMixed, MixedShowsWordWithMixedKey) {
		this->input->setValue(3);
		this->setMixed();
		this->expectMixedShown();

		this->input->setMixed(false);
		this->tick(this->window);
		EXPECT_FALSE(this->input->isMixed());
		this->expectShown("3", false);
	}

	TYPED_TEST(InputNumberMixed, MixedTypingReplacesWord) {
		this->setMixed();
		this->listenMixed();

		this->type("5");
		this->expectShown("5", false);

		this->key(keys::enter);
		EXPECT_EQ(this->input->value(), 5);
		EXPECT_FALSE(this->input->isMixed());
		EXPECT_EQ(this->phases, std::vector { InputChangePhase::eCommit });
		EXPECT_EQ(this->mixed, std::vector { false });
	}

	TYPED_TEST(InputNumberMixed, MixedEmptyCommitIsNoOp) {
		this->input->setValue(3);
		this->setMixed();
		this->listenMixed();

		const auto expectUntouched = [this] {
			this->blurAndTick();
			this->input->disable();
			this->input->enable();
			this->tick(this->window);

			EXPECT_EQ(this->input->value(), 3);
			EXPECT_FALSE(this->invalid());
			EXPECT_TRUE(this->phases.empty());
			this->expectMixedShown();
		};

		this->router.focus(this->window, this->input);
		this->key(keys::enter);
		expectUntouched();

		this->type("5");
		this->key(keys::backspace);
		this->expectShown("mixed", true);
		EXPECT_FALSE(this->input->isDirty());
		this->key(keys::enter);
		expectUntouched();
	}

	TYPED_TEST(InputNumberMixed, MixedEscapeReturnsToMixed) {
		this->setMixed();
		this->listenMixed();

		this->type("5");
		this->key(keys::escape);

		this->expectMixedShown();
		EXPECT_TRUE(this->phases.empty());
	}

	TYPED_TEST(InputNumberMixed, MixedStepReportsDelta) {
		this->input->setValue(2);
		this->setStep();
		this->setMixed();
		this->listenMixed();

		this->input->stepBy(true, false);

		EXPECT_EQ(this->phases, std::vector { InputChangePhase::eCommit });
		EXPECT_EQ(this->mixed, std::vector { true });
		ASSERT_EQ(this->deltas.size(), 1uz);
		EXPECT_EQ(this->deltas.front(), 5);
		this->expectMixedShown();
	}

	TYPED_TEST(InputNumberMixed, MixedClampedStepStaysMixed) {
		this->input->getDataAttributes().template update<attr::InputData::limits>(math::dvec2 { 0., 2. });
		this->input->setValue(2);
		this->setMixed();
		this->listenMixed();

		this->input->stepBy(true, false);

		EXPECT_EQ(this->mixed, std::vector { true });
		ASSERT_EQ(this->deltas.size(), 1uz);
		EXPECT_EQ(this->deltas.front(), 0);
		this->expectMixedShown();
	}

	TYPED_TEST(InputNumberMixed, MixedScrubKeepsMixed) {
		this->input->setValue(10);
		this->setStep();
		this->setMixed();
		this->listenMixed();

		// 40 pixels at step 5 are a delta of 20
		const auto drag = [this](const StringView shown_) {
			this->press();
			this->drag(60);
			EXPECT_TRUE(this->input->isScrubbing());
			EXPECT_TRUE(this->input->isMixed());
			EXPECT_EQ(this->valueText()->getText(), shown_);
		};
		const auto expectPhases = [this](const InputChangePhase last_, const std::vector<int>& deltas_) {
			ASSERT_FALSE(this->phases.empty());
			EXPECT_EQ(this->phases.back(), last_);
			EXPECT_TRUE(std::ranges::equal(this->deltas, deltas_)) << ::testing::PrintToString(this->deltas);
			this->deltas.clear();
			EXPECT_TRUE(std::ranges::all_of(this->mixed, std::identity {}));
			this->expectMixedShown();
			this->phases.clear();
		};

		drag("30");
		this->release(60);
		expectPhases(InputChangePhase::eCommit, { 20, 20 });

		drag("50");
		this->input->endScrub(InputChangePhase::eCancel);
		this->release(60);
		expectPhases(InputChangePhase::eCancel, { 20, 0 });

		drag("50");
		this->drag(20);
		this->release();
		expectPhases(InputChangePhase::eCancel, { 20, 0, 0 });
	}

	TYPED_TEST(InputNumberMixed, MixedStepFromTypedTextIsAbsolute) {
		this->setStep();
		this->setMixed();
		this->listenMixed();

		this->type("5");
		this->key(keys::up);

		EXPECT_EQ(this->input->value(), 10);
		EXPECT_EQ(this->mixed, std::vector { false });
		EXPECT_FALSE(this->input->isMixed());
	}

	TYPED_TEST(InputNumberMixed, MixedSetFromListenerSurvives) {
		::hg::discard = this->input->onInputChange([this](ref<const InputChangeEvent>) {
			this->input->setMixed(true);
			return EventResponse::eConsumed;
		});

		this->commit("5");
		this->expectMixedShown();
	}

	TYPED_TEST(InputNumberMixed, MixedSettles) {
		this->setMixed();
		this->tick(this->window);

		EXPECT_FALSE(this->input->shouldTick());
		this->expectMixedShown();
	}

	TYPED_TEST(InputNumberMixed, MixedShowsComposition) {
		this->setMixed();
		this->router.focus(this->window, this->input);
		this->router.route(this->window, ::hg::engine::input::event::TextInputEvent { String { "1" }, true });

		this->expectShown("1", false);
		EXPECT_TRUE(this->input->isMixed());
	}

	TYPED_TEST(InputNumberMixed, MixedSetOnTypedTextKeepsIt) {
		this->type("5");
		this->setMixed();

		this->expectShown("5", false);
		EXPECT_TRUE(this->input->isDirty());

		this->key(keys::enter);
		EXPECT_EQ(this->input->value(), 5);
		EXPECT_FALSE(this->input->isMixed());
	}

	TYPED_TEST(InputNumberMixed, MixedSetOnEmptiedTextShowsMixed) {
		this->router.focus(this->window, this->input);
		this->key(keys::backspace);
		ASSERT_TRUE(this->input->isDirty());
		ASSERT_TRUE(this->input->edit().text().empty());

		this->setMixed();

		this->expectMixedShown();
		EXPECT_FALSE(this->input->isDirty());
		EXPECT_FALSE(this->invalid());
	}

	TYPED_TEST(InputNumberMixed, MixedSetEndsComposition) {
		this->router.focus(this->window, this->input);
		this->router.route(this->window, ::hg::engine::input::event::TextInputEvent { String { "1" }, true });
		ASSERT_FALSE(this->input->edit().composition().empty());

		this->setMixed();

		EXPECT_TRUE(this->input->edit().composition().empty());
		this->expectMixedShown();
	}

	TYPED_TEST(InputNumberMixed, MixedUnchangedBySetValue) {
		this->setMixed();
		this->input->setValue(7);
		this->tick(this->window);
		EXPECT_EQ(this->input->value(), 7);
		this->expectMixedShown();

		this->input->setMixed(false);
		this->input->setValue(8);
		this->tick(this->window);
		EXPECT_FALSE(this->input->isMixed());
		this->expectShown("8", false);
	}

	TYPED_TEST(InputNumberMixed, MixedScrubFromTypedTextCommitsAbsolute) {
		this->setStep();
		this->setMixed();
		this->listenMixed();

		this->type("5");
		this->press();
		this->drag(60);
		this->release(60);

		ASSERT_FALSE(this->phases.empty());
		EXPECT_EQ(this->phases.back(), InputChangePhase::eCommit);
		EXPECT_TRUE(std::ranges::none_of(this->mixed, std::identity {}));
		EXPECT_FALSE(this->input->isMixed());
		// The typed 5 plus 40 pixels at step 5
		EXPECT_EQ(this->input->value(), 25);
	}

	TYPED_TEST(InputNumberMixed, MixedScrubFromTypedTextCancelRestoresMixed) {
		this->setMixed();
		this->listenMixed();

		this->type("5");
		this->press();
		this->drag(60);
		this->input->endScrub(InputChangePhase::eCancel);
		this->release(60);

		ASSERT_FALSE(this->mixed.empty());
		EXPECT_TRUE(this->mixed.back());
		EXPECT_TRUE(this->input->isMixed());
		EXPECT_TRUE(this->input->isDirty());
		this->expectShown("5", false);
	}

	TYPED_TEST(InputNumberMixed, MixedSetFromStepListenerSurvives) {
		::hg::discard = this->input->onInputChange([this](ref<const InputChangeEvent>) {
			this->input->setMixed(true);
			return EventResponse::eConsumed;
		});

		this->input->stepBy(true, false);
		this->expectMixedShown();
	}

	TYPED_TEST(InputNumberMixed, MixedSetFromScrubListenerSurvives) {
		this->setStep();
		::hg::discard = this->input->onInputChange([this](ref<const InputChangeEvent>) {
			this->input->setMixed(true);
			return EventResponse::eConsumed;
		});

		this->press();
		this->drag(60);
		EXPECT_TRUE(this->input->isScrubbing());
		EXPECT_TRUE(this->input->isMixed());
		this->expectShown("20", false);
		this->release(60);
		this->expectMixedShown();
	}

	TYPED_TEST(InputNumberMixed, MixedClickThenType) {
		this->setMixed();
		this->router.focus(this->window, this->input);

		this->press();
		this->release();
		this->expectMixedShown();

		this->text("5");
		this->expectShown("5", false);
		this->key(keys::enter);
		EXPECT_EQ(this->input->value(), 5);
		EXPECT_FALSE(this->input->isMixed());
	}

	TYPED_TEST(InputNumberMixed, MixedValidationDuringScrubIsInert) {
		this->input->setValue(10);
		this->setMixed();
		this->listenMixed();

		this->press();
		this->drag(60);
		ASSERT_EQ(this->phases.size(), 1uz);

		const auto status = [this] { return static_cast<InputBase&>(*this->input).*(&InputStatusPeek::_status); };
		const auto expectStillScrubbing = [this, &status] {
			EXPECT_EQ(this->phases.size(), 1uz);
			EXPECT_TRUE(this->input->isScrubbing());
			EXPECT_TRUE(this->input->isMixed());
			EXPECT_EQ(status(), InputControlStatus::eValid);
		};

		this->input->updateValueAndValidity(true, true);
		expectStillScrubbing();

		this->release(60);
		EXPECT_EQ(this->phases, (std::vector { InputChangePhase::eLive, InputChangePhase::eCommit }));
		this->expectMixedShown();
	}

	template <class Input_>
	class InputNumberReset :
		public InputNumberMixed<Input_> {
	public:
		using value_type = std::decay_t<decltype(std::declval<Input_>().value())>;

	public:
		void setDefault(const int value_) {
			this->input->setDefaultValue(SomeVal<value_type>(static_cast<value_type>(value_)));
		}

		void expectResetCommit(const int value_) {
			// A pending validation must not send a second event
			this->tick(this->window);
			EXPECT_EQ(this->phases, std::vector { InputChangePhase::eCommit });
			EXPECT_EQ(this->input->value(), static_cast<value_type>(value_));
			EXPECT_FALSE(this->input->isMixed());
			EXPECT_FALSE(this->input->isChanged());
			EXPECT_TRUE(this->input->isPristine());
			EXPECT_FALSE(this->invalid());
			EXPECT_FALSE(this->warning());
			EXPECT_EQ(this->valueText()->getText(), std::to_string(value_));
			this->phases.clear();
		}
	};

	TYPED_TEST_SUITE(InputNumberReset, NumberInputs);

	TYPED_TEST(InputNumberReset, IsChangedAgainstDefault) {
		this->input->setValue(5);
		EXPECT_FALSE(this->input->isChanged());

		this->setDefault(5);
		EXPECT_FALSE(this->input->isChanged());

		this->setDefault(7);
		EXPECT_TRUE(this->input->isChanged());

		this->setDefault(5);
		this->setMixed();
		EXPECT_TRUE(this->input->isChanged());

		this->input->setDefaultValue(None);
		EXPECT_FALSE(this->input->isChanged());
	}

	TYPED_TEST(InputNumberReset, ResetCommitsDefaultOnce) {
		this->input->getDataAttributes().template update<attr::InputData::limits>(math::dvec2 { 0., 10. });
		this->setDefault(3);
		this->input->setValue(5);
		this->listenMixed();

		this->input->reset();
		this->expectResetCommit(3);

		this->input->reset();
		this->expectResetCommit(3);

		this->setMixed();
		this->input->reset();
		this->expectResetCommit(3);

		this->type("7");
		this->input->reset();
		this->expectResetCommit(3);

		this->commit("+");
		ASSERT_TRUE(this->invalid());
		this->phases.clear();
		this->input->reset();
		this->expectResetCommit(3);

		EXPECT_EQ(this->deltas.back(), 0);
	}

	TYPED_TEST(InputNumberReset, ResetClampsDefaultOutsideLimits) {
		this->input->getDataAttributes().template update<attr::InputData::limits>(math::dvec2 { 0., 10. });
		this->setDefault(20);
		this->input->setValue(5);
		this->listenMixed();

		this->input->reset();

		this->expectResetCommit(10);
	}

	TYPED_TEST(InputNumberReset, ResetWithoutDefaultIsNoOp) {
		this->setMixed();
		this->type("7");
		this->listen();

		this->input->reset();

		EXPECT_TRUE(this->phases.empty());
		EXPECT_TRUE(this->input->isMixed());
		EXPECT_TRUE(this->input->isDirty());
		EXPECT_EQ(this->valueText()->getText(), "7");
	}

	TYPED_TEST(InputNumberReset, ResetEndsScrub) {
		this->setDefault(3);
		this->setMixed();
		this->listenMixed();
		this->press();
		this->drag(60);
		ASSERT_TRUE(this->input->isScrubbing());

		this->input->reset();

		EXPECT_FALSE(this->input->isScrubbing());
		EXPECT_EQ(this->phases, (std::vector { InputChangePhase::eLive, InputChangePhase::eCommit }));
		EXPECT_EQ(this->deltas.back(), 0);
		EXPECT_FALSE(this->input->isMixed());

		this->phases.clear();
		this->drag(90);
		this->release(90);
		this->input->endScrub(InputChangePhase::eCancel);

		EXPECT_TRUE(this->phases.empty());
		EXPECT_EQ(this->input->value(), 3);
		EXPECT_FALSE(this->input->isMixed());
	}

	TYPED_TEST(InputNumberReset, ResetEndsComposition) {
		this->setDefault(3);
		this->router.focus(this->window, this->input);
		this->router.route(this->window, ::hg::engine::input::event::TextInputEvent { String { "1" }, true });
		this->listen();

		this->input->reset();

		EXPECT_TRUE(this->input->edit().composition().empty());
		this->expectResetCommit(3);
	}

	TYPED_TEST(InputNumberReset, ResetKeepsDisabled) {
		this->setDefault(3);
		this->input->disable();
		this->listen();

		this->input->reset();

		EXPECT_FALSE(this->input->isEnabled());
		EXPECT_EQ(this->input->value(), 3);
		EXPECT_EQ(this->phases, std::vector { InputChangePhase::eCommit });
	}

	TEST_F(InputFloat, ResetNarrowedDefaultIsUnchanged) {
		input->getDataAttributes().update<attr::InputData::precision>(uikit::InputFloatPrecision::eF32);
		input->setDefaultValue(SomeVal<f64>(0.1));
		input->setValue(static_cast<f64>(0.1F));
		EXPECT_FALSE(input->isChanged());

		listen();
		input->reset();

		EXPECT_EQ(phases, std::vector { InputChangePhase::eCommit });
		EXPECT_EQ(input->value(), static_cast<f64>(0.1F));
		EXPECT_FALSE(input->isChanged());
	}

	template <class Input_>
	class InputNumberBinding :
		public InputNumberFixture<Input_> {
	public:
		using value_type = typename Input_::value_type;

	public:
		Signal<value_type> signal { value_type { 1 } };
		Opt<value_type> polled { value_type { 1 } };

	public:
		void bindSignal() {
			bindSlot<attr::InputData::value>(*this->input, signal.source());
			this->runBindings();
		}

		void bindPolled() {
			bindSlot<attr::InputData::value>(*this->input, poll<value_type>([this] { return polled; }));
			this->runBindings();
		}

		void follow(const value_type value_) {
			signal.set(value_);
			this->runBindings();
		}

		void expectValue(const value_type value_, const StringView text_) {
			EXPECT_EQ(this->input->value(), value_);
			EXPECT_EQ(this->valueText()->getText(), text_);
		}
	};

	TYPED_TEST_SUITE(InputNumberBinding, NumberInputs);

	TYPED_TEST(InputNumberBinding, BoundValueShowsAfterLayout) {
		this->bindSignal();
		this->expectValue(1, "1");

		this->follow(2);
		this->expectValue(2, "2");
	}

	TYPED_TEST(InputNumberBinding, BoundValueOutsideLimitsIsChanged) {
		this->input->getDataAttributes().template update<attr::InputData::limits>(math::dvec2 { 0., 10. });
		this->input->setDefaultValue(SomeVal<typename TestFixture::value_type>(typename TestFixture::value_type { 10 }));
		this->bindSignal();

		this->follow(15);
		EXPECT_TRUE(this->input->isChanged());

		this->follow(10);
		EXPECT_FALSE(this->input->isChanged());

		this->input->setDefaultValue(None);
		this->input->setMixed(true);
		EXPECT_FALSE(this->input->isChanged());
	}

	TYPED_TEST(InputNumberBinding, BoundValueWaitsWhileTyping) {
		this->bindSignal();
		this->type("7");

		this->follow(2);
		this->expectValue(1, "7");

		this->key(keys::escape);
		this->runBindings();
		this->expectValue(2, "2");
	}

	TYPED_TEST(InputNumberBinding, BoundValueWaitsWhileScrubbing) {
		this->bindSignal();
		this->press();
		this->drag(60);
		ASSERT_TRUE(this->input->isScrubbing());
		const auto value = this->input->value();
		const auto delta = this->input->gestureDelta();

		this->follow(100);

		EXPECT_EQ(this->input->value(), value);
		EXPECT_EQ(this->input->gestureDelta(), delta);
	}

	TYPED_TEST(InputNumberBinding, BoundValueWhileFocusedShowsOnBlur) {
		this->bindSignal();
		this->router.focus(this->window, this->input);
		this->tick(this->window);

		this->follow(2);
		this->blurAndTick();

		this->expectValue(2, "2");
	}

	TYPED_TEST(InputNumberBinding, BoundValueFollowsAfterCommit) {
		this->bindSignal();
		this->commit("7");

		this->follow(2);
		this->expectValue(2, "2");
	}

	TYPED_TEST(InputNumberBinding, RejectedEditShowsTheDataAgain) {
		this->bindPolled();
		auto commits = 0;
		::hg::discard = this->input->onInputChange([&commits](ref<const InputChangeEvent>) {
			++commits;
			return EventResponse::eConsumed;
		});
		this->commit("7");

		this->runBindings();
		EXPECT_EQ(commits, 1);
		this->expectValue(1, "1");
	}

	TYPED_TEST(InputNumberBinding, MissingValueEmptiesAndDisables) {
		this->bindPolled();

		this->polled = None;
		this->runBindings();
		EXPECT_EQ(this->valueText()->getText(), "");
		EXPECT_FALSE(this->input->isEnabled());
		EXPECT_TRUE(this->has(InteractiveStateFlagBits::eDisable));

		this->input->enable();
		EXPECT_FALSE(this->input->isEnabled());
		EXPECT_TRUE(this->has(InteractiveStateFlagBits::eDisable));

		this->polled = Some(typename TestFixture::value_type { 2 });
		this->runBindings();
		EXPECT_TRUE(this->input->isEnabled());
		EXPECT_FALSE(this->has(InteractiveStateFlagBits::eDisable));
		this->expectValue(2, "2");
	}

	TYPED_TEST(InputNumberBinding, ReturningValueShowsBeforeEnable) {
		this->bindPolled();
		this->polled = None;
		this->runBindings();

		this->polled = Some(typename TestFixture::value_type { 2 });
		this->now += std::chrono::seconds { 1 };
		::hg::discard = this->scheduler.tick(this->now);

		EXPECT_TRUE(this->input->isEnabled());
		this->expectValue(2, "2");
	}

	TYPED_TEST(InputNumberBinding, MissingSlotDropsTypedText) {
		this->input->setValue(typename TestFixture::value_type { 3 });
		this->tick(this->window);
		this->type("7");

		this->input->onBindingMissing(attr::InputData::value, true);
		this->tick(this->window);
		this->router.blur(this->window);

		EXPECT_TRUE(this->phases.empty());
		EXPECT_EQ(this->input->value(), typename TestFixture::value_type { 3 });
		EXPECT_FALSE(this->input->isDirty());
	}

	TYPED_TEST(InputNumberBinding, MissingValueDoesNotReset) {
		this->input->setDefaultValue(Some(typename TestFixture::value_type { 1 }));
		this->input->setValue(typename TestFixture::value_type { 3 });
		this->input->onBindingMissing(attr::InputData::value, true);
		this->tick(this->window);

		this->input->reset();

		EXPECT_TRUE(this->phases.empty());
		EXPECT_EQ(this->input->value(), typename TestFixture::value_type { 3 });
	}

	TYPED_TEST(InputNumberBinding, EnableWhileMissingStaysValid) {
		this->bindPolled();
		this->polled = None;
		this->runBindings();

		this->input->disable();
		this->input->enable();
		EXPECT_FALSE(this->invalid());

		this->polled = Some(typename TestFixture::value_type { 2 });
		this->runBindings();
		EXPECT_TRUE(this->input->isEnabled());
		EXPECT_FALSE(this->invalid());
		this->expectValue(2, "2");
	}

	TYPED_TEST(InputNumberBinding, CodeDisableSurvivesMissing) {
		this->bindPolled();
		this->input->disable();

		this->polled = None;
		this->runBindings();
		this->polled = Some(typename TestFixture::value_type { 2 });
		this->runBindings();

		EXPECT_FALSE(this->input->isEnabled());
		EXPECT_TRUE(this->has(InteractiveStateFlagBits::eDisable));
		this->input->enable();
		EXPECT_TRUE(this->input->isEnabled());
	}

	TYPED_TEST(InputNumberBinding, ReadOnlySurvivesMissing) {
		this->bindPolled();
		this->input->setReadOnly(true);

		this->polled = None;
		this->runBindings();
		EXPECT_FALSE(this->input->isEnabled());
		this->polled = Some(typename TestFixture::value_type { 2 });
		this->runBindings();

		EXPECT_TRUE(this->input->isEnabled());
		EXPECT_TRUE(this->input->isReadOnly());
		EXPECT_TRUE(this->has(InteractiveStateFlagBits::eDisable));
	}

	TYPED_TEST(InputNumberBinding, MixedShowsNothingWhileMissing) {
		this->bindPolled();
		this->input->setMixed(true);
		this->runBindings();
		EXPECT_EQ(this->valueText()->getText(), "mixed");

		this->polled = None;
		this->runBindings();
		EXPECT_EQ(this->valueText()->getText(), "");

		this->polled = Some(typename TestFixture::value_type { 2 });
		this->runBindings();
		EXPECT_EQ(this->valueText()->getText(), "mixed");
	}

	TYPED_TEST(InputNumberBinding, BoundValueWaitsWhileComposing) {
		this->bindSignal();
		this->router.focus(this->window, this->input);
		this->router.route(this->window, ::hg::engine::input::event::TextInputEvent { String { "7" }, true });

		this->follow(2);

		EXPECT_EQ(this->input->value(), 1);
		EXPECT_EQ(this->input->edit().composition(), "7");
	}

	TYPED_TEST(InputNumberBinding, RejectedTextKeepsBindingDeferred) {
		this->bindSignal();
		this->commit("-");
		ASSERT_TRUE(this->invalid());
		this->blurAndTick();

		this->follow(2);
		this->expectValue(1, "-");

		this->router.focus(this->window, this->input);
		this->key(keys::escape);
		this->runBindings();
		this->expectValue(2, "2");
	}

	TYPED_TEST(InputNumberBinding, SetValueMarksLayoutWithoutHandMark) {
		::hg::discard = this->input->clearLayoutPending();

		this->input->setValue(3);

		EXPECT_TRUE(this->input->state().isLayoutPending());
	}

	TYPED_TEST(InputNumberBinding, DisabledFocusedInputIgnoresKeys) {
		this->input->setValue(1);
		this->router.focus(this->window, this->input);
		this->input->disable();
		this->listen();

		EXPECT_FALSE(this->text("5").isConsumed());
		EXPECT_FALSE(this->key(keys::enter).isConsumed());
		EXPECT_FALSE(this->key(keys::up).isConsumed());
		this->tick(this->window);

		this->expectValue(1, "1");
		EXPECT_TRUE(this->phases.empty());
	}

	TYPED_TEST(InputNumberBinding, DisableDropsTheEdit) {
		this->input->setValue(1);
		this->type("7");
		this->listen();

		this->input->disable();
		this->blurAndTick();

		this->expectValue(1, "1");
		EXPECT_TRUE(this->phases.empty());
	}

	TYPED_TEST(InputNumberBinding, DisableDropsRejectedText) {
		this->input->setValue(1);
		this->commit("-");
		ASSERT_TRUE(this->invalid());

		this->input->disable();
		this->input->enable();
		this->tick(this->window);

		EXPECT_FALSE(this->invalid());
		this->expectValue(1, "1");
	}

	TYPED_TEST(InputNumberBinding, DisableCancelsTheScrub) {
		this->input->setValue(1);
		this->tick(this->window);
		// Ahead of listen(), which consumes the event
		s32 cancels = 0;
		::hg::discard = this->input->onInputChange([this, &cancels](ref<const InputChangeEvent> event_) {
			if (event_.phase == InputChangePhase::eCancel) {
				++cancels;
				EXPECT_TRUE(this->input->isEnabled());
			}
			return EventResponse::eHandled;
		});
		this->listen();
		this->press();
		this->drag(60);
		ASSERT_NE(this->input->value(), 1);

		this->input->disable();
		EXPECT_EQ(cancels, 1);
		this->release(60);
		this->tick(this->window);

		EXPECT_EQ(std::ranges::count(this->phases, InputChangePhase::eCancel), 1);
		EXPECT_EQ(this->phases.back(), InputChangePhase::eCancel);
		EXPECT_EQ(this->input->value(), 1);
	}

	TYPED_TEST(InputNumberBinding, DisableFromCancelListenerDoesNotRecurse) {
		this->input->setValue(1);
		this->tick(this->window);
		s32 cancels = 0;
		::hg::discard = this->input->onInputChange([this, &cancels](ref<const InputChangeEvent> event_) {
			if (event_.phase == InputChangePhase::eCancel && ++cancels == 1) {
				this->input->disable();
			}
			return EventResponse::eConsumed;
		});
		this->press();
		this->drag(60);

		this->input->disable();

		EXPECT_EQ(cancels, 1);
		EXPECT_FALSE(this->input->isEnabled());
		EXPECT_FALSE(this->input->isScrubbing());
		this->expectValue(1, "1");
	}

	TYPED_TEST(InputNumberBinding, DisabledPressDoesNotScrub) {
		this->input->setValue(1);
		this->tick(this->window);
		this->listen();
		this->press();

		this->input->disable();
		this->drag(60);
		this->release(60);

		EXPECT_EQ(this->input->value(), 1);
		EXPECT_TRUE(this->phases.empty());
	}

	TYPED_TEST(InputNumberBinding, ReenabledPressDoesNotScrub) {
		this->input->setValue(1);
		this->tick(this->window);
		this->listen();
		this->press();

		this->input->disable();
		this->input->enable();
		this->drag(60);
		this->release(60);

		EXPECT_EQ(this->input->value(), 1);
		EXPECT_TRUE(this->phases.empty());
	}

	TYPED_TEST(InputNumberBinding, MissingPressDoesNotScrub) {
		this->bindPolled();
		this->listen();
		this->press();

		this->polled = None;
		this->runBindings();
		ASSERT_FALSE(this->input->isEnabled());
		this->drag(60);

		// The value returns while the button is down
		this->polled = Some(typename TestFixture::value_type { 1 });
		this->runBindings();
		ASSERT_TRUE(this->input->isEnabled());
		this->drag(120);
		this->release(120);

		EXPECT_EQ(this->input->value(), 1);
		EXPECT_TRUE(this->phases.empty());
	}

	TYPED_TEST(InputNumberBinding, MissingValueIsNotChanged) {
		this->input->setDefaultValue(SomeVal<typename TestFixture::value_type>(typename TestFixture::value_type { 1 }));
		this->bindPolled();

		this->polled = Some(typename TestFixture::value_type { 5 });
		this->runBindings();
		EXPECT_TRUE(this->input->isChanged());

		this->polled = None;
		this->runBindings();
		EXPECT_FALSE(this->input->isChanged());

		this->polled = Some(typename TestFixture::value_type { 5 });
		this->runBindings();
		EXPECT_TRUE(this->input->isChanged());
	}

	TYPED_TEST(InputNumberBinding, MissingMixedPressShowsNoMixedWord) {
		this->bindPolled();
		this->input->setMixed(true);

		this->polled = None;
		this->runBindings();
		this->press();

		EXPECT_EQ(this->valueText()->getText(), "");
		this->release(0);
	}

	template <class Input_>
	class InputNumber :
		public InputNumberFixture<Input_> {};

	TYPED_TEST_SUITE(InputNumber, NumberInputs);

	TYPED_TEST(InputNumber, ReadOnlyKeepsValue) {
		auto changes = 0u;
		this->input->setValue(2);
		::hg::discard = this->input->onInputChange([&changes](const auto&) {
			++changes;
			return EventResponse::eConsumed;
		});

		this->input->setReadOnly(true);

		EXPECT_TRUE(this->input->isEnabled());
		EXPECT_FALSE(this->input->isEditable());
		EXPECT_TRUE(this->input->isFocusable());
		EXPECT_TRUE(this->has(InteractiveStateFlagBits::eDisable));

		this->router.focus(this->window, this->input);
		this->text("7");
		this->key(keys::up);
		EXPECT_TRUE(this->key(keys::up, mod::ctrl).isConsumed());
		EXPECT_EQ(this->input->value(), 2);
		this->paste("5");
		this->key('x', mod::ctrl);
		this->key(keys::backspace);
		this->press(20);
		this->drag(60);
		this->release(60);
		this->key(keys::enter);

		EXPECT_EQ(this->input->value(), 2);
		EXPECT_EQ(this->input->edit().text(), this->valueText()->getText());
		EXPECT_TRUE(this->input->isPristine());
		EXPECT_EQ(changes, 0u);

		this->input->disable();
		this->input->enable();
		EXPECT_TRUE(this->input->isReadOnly());
		EXPECT_FALSE(this->input->isEditable());
		EXPECT_TRUE(this->has(InteractiveStateFlagBits::eDisable));
	}

	TYPED_TEST(InputNumber, ReadOnlyDropsUncommittedText) {
		this->input->setValue(2);
		this->listen();
		this->type("7");
		ASSERT_TRUE(this->input->isDirty());

		this->input->setReadOnly(true);
		this->blurAndTick();

		EXPECT_EQ(this->input->value(), 2);
		EXPECT_EQ(this->input->edit().text(), "2");
		EXPECT_EQ(this->valueText()->getText(), "2");
		EXPECT_TRUE(this->input->isPristine());
		EXPECT_TRUE(this->phases.empty());
	}

	TYPED_TEST(InputNumber, ReadOnlyCancelsScrub) {
		this->input->setValue(2);
		this->listen();
		this->router.focus(this->window, this->input);
		this->press(20);
		this->drag(60);
		ASSERT_TRUE(this->input->isScrubbing());

		this->input->setReadOnly(true);

		EXPECT_FALSE(this->input->isScrubbing());
		EXPECT_EQ(this->input->value(), 2);
		EXPECT_EQ(this->phases.back(), InputChangePhase::eCancel);
	}

	template <class Input_>
	class InputNumberSettle :
		public InputNumberFixture<Input_> {};

	TYPED_TEST_SUITE(InputNumberSettle, NumberInputs);

	TYPED_TEST(InputNumberSettle, SettleCommitsTypedText) {

		constexpr auto fractional = std::same_as<TypeParam, uikit::InputFloat>;
		this->listen();
		this->type(fractional ? "12.5" : "12");
		this->input->settleEdit();

		EXPECT_EQ(this->input->value(), fractional ? 12.5 : 12);
		EXPECT_EQ(this->phases, (Vector<InputChangePhase> { InputChangePhase::eCommit }));
		EXPECT_FALSE(this->input->isDirty());
		EXPECT_TRUE(this->input->state().isFocus());
	}

	TYPED_TEST(InputNumberSettle, SettleDropsRejectedText) {

		using limits_type = std::conditional_t<std::same_as<TypeParam, uikit::InputFloat>, math::dvec2, math::vec2_t<s64>>;
		this->input->getDataAttributes().template update<attr::InputData::limits>(limits_type { 0, 1 });
		this->input->setValue(1);
		this->listen();
		this->type("7");
		this->input->settleEdit();

		EXPECT_EQ(this->input->value(), 1);
		EXPECT_EQ(this->input->edit().text(), "1");
		EXPECT_EQ(this->valueText()->getText(), "1");
		EXPECT_TRUE(this->phases.empty());
		EXPECT_FALSE(this->input->isDirty());
		EXPECT_FALSE(this->invalid());
		EXPECT_TRUE(this->input->state().isFocus());
	}

	TYPED_TEST(InputNumberSettle, SettleCancelsAScrub) {

		this->input->setValue(1);
		this->listen();
		this->press();
		this->drag(40);
		this->input->settleEdit();

		EXPECT_EQ(this->input->value(), 1);
		EXPECT_EQ(std::ranges::count(this->phases, InputChangePhase::eCancel), 1);
		EXPECT_EQ(this->phases.back(), InputChangePhase::eCancel);
		EXPECT_FALSE(this->input->isScrubbing());
	}

	TYPED_TEST(InputNumberSettle, SettleWithoutEditIsSilent) {

		this->input->setValue(1);
		this->router.focus(this->window, this->input);
		this->listen();
		this->key('a', mod::ctrl);
		this->input->settleEdit();

		EXPECT_EQ(this->input->value(), 1);
		EXPECT_TRUE(this->phases.empty());
		EXPECT_FALSE(this->input->isDirty());
		EXPECT_FALSE(this->invalid());
		EXPECT_FALSE(this->warning());
		EXPECT_TRUE(this->input->state().isFocus());

		// The selection is still there to be replaced
		this->text("5");
		EXPECT_EQ(this->input->edit().text(), "5");
	}

	TYPED_TEST(InputNumberSettle, SettleClearsAHeldPress) {

		this->input->setValue(1);
		this->listen();
		this->press();
		this->input->settleEdit();
		this->drag(40);

		EXPECT_EQ(this->input->value(), 1);
		EXPECT_TRUE(this->phases.empty());
		EXPECT_FALSE(this->input->isScrubbing());
	}

	TEST_F(InputFloat, SettleDropsAnOpenComposition) {

		input->setValue(1);
		router.focus(window, input);
		listen();
		router.route(window, ::hg::engine::input::event::TextInputEvent { String { "2" }, true });
		ASSERT_FALSE(input->edit().composition().empty());
		input->settleEdit();

		EXPECT_TRUE(input->edit().composition().empty());
		EXPECT_EQ(input->edit().text(), "1");
		EXPECT_EQ(input->value(), 1);
		EXPECT_TRUE(phases.empty());
	}

	TEST_F(InputFloat, SettleCommitsTextTypedBeforeAScrub) {

		listen();
		type("7");
		press();
		drag(40);
		ASSERT_TRUE(input->isScrubbing());
		input->settleEdit();

		EXPECT_EQ(input->value(), 7);
		EXPECT_EQ(std::ranges::count(phases, InputChangePhase::eCancel), 1);
		EXPECT_EQ(std::ranges::count(phases, InputChangePhase::eCommit), 1);
		ASSERT_GE(phases.size(), 2uz);
		EXPECT_EQ(phases[phases.size() - 2uz], InputChangePhase::eCancel);
		EXPECT_EQ(phases.back(), InputChangePhase::eCommit);
		EXPECT_FALSE(input->isScrubbing());
	}

	TEST_F(InputFloat, SettleEditsReachesNestedFields) {

		const auto outer = make_sptr<uikit::VerticalLayout>();
		const auto hidden = make_sptr<uikit::VerticalLayout>();
		const auto shallow = uikit::makeInputFloat();
		const auto deep = uikit::makeInputFloat();
		outer->addChild(shallow);
		outer->addChild(hidden);
		hidden->addChild(deep);
		hidden->state().unset(WidgetStateFlagBits::eVisible);

		shallow->setEditText("2");
		deep->setEditText("3");
		settleEdits(outer);

		EXPECT_EQ(shallow->value(), 2.);
		EXPECT_EQ(deep->value(), 3.);
		EXPECT_FALSE(shallow->isDirty());
		EXPECT_FALSE(deep->isDirty());
	}

	TEST_F(InputFloat, SettleEditsSurvivesARemovingListener) {

		const auto layout = make_sptr<uikit::VerticalLayout>();
		const auto first = uikit::makeInputFloat();
		auto second = uikit::makeInputFloat();
		layout->addChild(first);
		layout->addChild(second);
		first->setEditText("2");
		second->setEditText("3");

		// The layout and this test hold the only references to the second field
		::hg::discard = first->onInputChange([&layout, &second](ref<const InputChangeEvent>) {
			layout->removeChild(second);
			second.reset();
			return EventResponse::eConsumed;
		});
		settleEdits(layout);

		EXPECT_EQ(first->value(), 2.);
		EXPECT_EQ(layout->children()->size(), 1uz);
	}

	TYPED_TEST(InputNumber, MessageOnlyAfterCommit) {
		this->input->getDataAttributes().template update<attr::InputData::limits>(math::dvec2 { 1., 4. });
		this->input->setValue(4);

		this->type("9");
		EXPECT_TRUE(this->input->message().empty());

		this->key(keys::enter);
		EXPECT_EQ(this->input->message(), "Must be between 1 and 4. The last valid value (4) is used until fixed.");

		this->type("3");
		EXPECT_FALSE(this->input->message().empty());

		this->key(keys::enter);
		EXPECT_TRUE(this->input->message().empty());
	}

	TYPED_TEST(InputNumber, RejectedEntryStartsNoScrub) {
		this->input->getDataAttributes().template update<attr::InputData::limits>(math::dvec2 { 1., 4. });
		this->input->setValue(4);
		this->commit("9");
		this->blurAndTick();
		const auto message = String { this->input->message() };
		ASSERT_FALSE(message.empty());

		this->press();
		this->drag(60);

		EXPECT_FALSE(this->input->isScrubbing());
		EXPECT_TRUE(this->invalid());
		EXPECT_EQ(this->input->message(), message);
	}

	TYPED_TEST(InputNumber, MessageClearsOnEscape) {
		this->input->setValue(4);
		this->commit("+");
		ASSERT_FALSE(this->input->message().empty());

		this->key(keys::escape);

		EXPECT_TRUE(this->input->message().empty());
	}

	TYPED_TEST(InputNumber, MessageTexts) {
		const auto messageFor = [this](const math::dvec2 limits_, const StringView text_) {
			using limits_type = std::conditional_t<std::is_same_v<TypeParam, uikit::InputFloat>,
				math::dvec2, math::vec2_t<s64>>;
			this->input->getDataAttributes().template update<attr::InputData::limits>(
				limits_type {
					static_cast<typename limits_type::value_type>(limits_.x),
					static_cast<typename limits_type::value_type>(limits_.y)
				}
			);
			this->input->setValue(4);
			this->commit(text_);
			return String { this->input->message() };
		};
		const auto suffix = String { " The last valid value (4) is used until fixed." };

		EXPECT_EQ(messageFor({ 1., 1000. }, "0"), "Must be between 1 and 1000." + suffix);
		EXPECT_EQ(messageFor({ 0., 1000. }, "+"), "Not a number." + suffix);
	}

	TEST_F(InputFloat, MessageTextsOfOneBound) {
		constexpr auto infinity = std::numeric_limits<f64>::infinity();
		const auto suffix = String { " The last valid value (4) is used until fixed." };
		const auto messageFor = [this](const f64 min_, const f64 max_, const StringView text_) {
			input->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { min_, max_ });
			input->setValue(4.);
			commit(text_);
			return String { input->message() };
		};

		EXPECT_EQ(messageFor(0., infinity, "-1"), "Must be at least 0." + suffix);
		EXPECT_EQ(messageFor(-infinity, 4., "9"), "Must be at most 4." + suffix);
		EXPECT_EQ(messageFor(-infinity, infinity, "1e999"), "The number is too large." + suffix);
		// The key filter drops these letters, only setEditText gets them in
		const auto messageOfSet = [this](const StringView text_) {
			input->setValue(4.);
			input->setEditText(text_);
			key(keys::enter);
			return String { input->message() };
		};
		EXPECT_EQ(messageOfSet("inf"), "The number is too large." + suffix);
		EXPECT_EQ(messageOfSet("nan"), "Not a number." + suffix);

		input->getDataAttributes().update<attr::InputData::precision>(uikit::InputFloatPrecision::eF32);
		EXPECT_EQ(messageFor(-infinity, infinity, "1e39"), "The number is too large." + suffix);
	}

	TEST_F(InputIntegral, MessageTextsOfTypeBounds) {
		const auto suffix = String { " The last valid value (4) is used until fixed." };
		input->setValue(4);

		commit("99999999999999999999");
		EXPECT_EQ(input->message(), "The number is too large." + suffix);

		input->getDataAttributes().update<attr::InputData::precision>(uikit::InputIntegralPrecision::eU8);
		commit("300");
		EXPECT_EQ(input->message(), "The number is too large." + suffix);

		input->getDataAttributes().update<attr::InputData::precision>(uikit::InputIntegralPrecision::eS8);
		commit("-200");
		EXPECT_EQ(input->message(), "The number is too large." + suffix);
		input->getDataAttributes().update<attr::InputData::precision>(uikit::InputIntegralPrecision::eU8);

		input->getDataAttributes().update<attr::InputData::limits>(math::vec2_t<s64> { 2, 10 });
		commit("1");
		EXPECT_EQ(input->message(), "Must be between 2 and 10." + suffix);
	}

	TEST_F(InputFloat, MessageNamesTheUnit) {
		input = uikit::makeInputFloat("ms");
		mount(input);
		input->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { 1., 4. });
		input->setValue(4.);

		commit("9");

		EXPECT_EQ(input->message(), "Must be between 1 and 4. The last valid value (4 ms) is used until fixed.");
	}

	TEST_F(InputIntegral, MessageNamesTheUnit) {
		input = uikit::makeInputIntegral("ms");
		mount(input);
		input->getDataAttributes().update<attr::InputData::limits>(math::vec2_t<s64> { 1, 4 });
		input->setValue(4);

		commit("9");

		EXPECT_EQ(input->message(), "Must be between 1 and 4. The last valid value (4 ms) is used until fixed.");
	}

	TYPED_TEST(InputNumber, MessageGoneWhenMixedFieldIsEmptied) {
		this->input->getDataAttributes().template update<attr::InputData::limits>(math::dvec2 { 0., 4. });
		this->input->setMixed(true);
		this->type("9");
		this->key(keys::enter);
		ASSERT_TRUE(this->input->message().ends_with(" The last valid values are used until fixed."));

		this->key(keys::backspace);
		this->key(keys::enter);

		EXPECT_TRUE(this->input->message().empty());
	}

	TEST_F(InputFloat, HighlightFindsTheFormattedValue) {
		input->setValue(0.30000001);
		tick(window);

		EXPECT_TRUE(input->highlightValue("0.3"));
		EXPECT_EQ(input->valueText()->highlighted(), "0.3");
		EXPECT_FALSE(input->highlightValue("0.30000001"));
	}

	TEST_F(InputFloat, UnitIsNoHit) {
		input = uikit::makeInputFloat("\u00B0");
		mount(input);
		input->setValue(90.);
		tick(window);
		ASSERT_EQ(input->unitText()->getText(), "\u00B0");

		EXPECT_TRUE(input->highlightValue("90"));
		EXPECT_FALSE(input->highlightValue("\u00B0"));
		EXPECT_TRUE(input->unitText()->highlighted().empty());
	}

	TEST_F(InputIntegral, HighlightFindsTheFormattedValue) {
		input->setValue(1234);
		tick(window);

		EXPECT_TRUE(input->highlightValue("23"));
		EXPECT_EQ(input->valueText()->highlighted(), "23");
		EXPECT_FALSE(input->highlightValue("32"));
	}

	TEST_F(InputIntegral, UnitIsNoHit) {
		input = uikit::makeInputIntegral("\u00B0");
		mount(input);
		input->setValue(90);
		tick(window);
		ASSERT_EQ(input->unitText()->getText(), "\u00B0");

		EXPECT_TRUE(input->highlightValue("90"));
		EXPECT_FALSE(input->highlightValue("\u00B0"));
		EXPECT_TRUE(input->unitText()->highlighted().empty());
	}

	TEST_F(InputFloat, ScrubIsInUse) {
		EXPECT_FALSE(input->isInUse());

		input->scrubBy(20.F, 0u);
		EXPECT_TRUE(input->isInUse());

		input->endScrub(InputChangePhase::eCommit);
		EXPECT_FALSE(input->isInUse());
	}
}

/**/

namespace hg::test {
	namespace {
		[[nodiscard]] sptr<uikit::Surface> fixedWidthPart(const f32 width_) {
			auto part = make_sptr<uikit::Surface>();
			part->getLayoutAttributes().update<attr::BoxLayout::minWidth>({ ReflowUnitType::eAbsolute, width_ });
			part->getLayoutAttributes().update<attr::BoxLayout::maxWidth>({ ReflowUnitType::eAbsolute, width_ });
			return part;
		}
	}
}
