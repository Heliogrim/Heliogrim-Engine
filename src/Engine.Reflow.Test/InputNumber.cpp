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
		EXPECT_EQ(input->value(), 1.);
		EXPECT_TRUE(warning());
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

	TEST_F(InputFloat, OutOfRangeCommitClampsAndWarns) {

		input->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { 0., 1. });

		commit("5");
		EXPECT_EQ(input->value(), 1.);
		EXPECT_EQ(input->edit().text(), "1");
		EXPECT_TRUE(warning());
		EXPECT_FALSE(invalid());

		text("0");
		EXPECT_FALSE(warning());
	}

	TEST_F(InputFloat, BlurCommitClampsAndKeepsWarning) {

		input->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { 0., 1. });

		type("5");
		blurAndTick();
		EXPECT_EQ(input->value(), 1.);
		EXPECT_TRUE(warning());

		type("0");
		EXPECT_FALSE(warning());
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

	TEST_F(InputIntegral, PrecisionRangeClampsAndFiltersMinus) {

		input->getDataAttributes().update<attr::InputData::precision>(uikit::InputIntegralPrecision::eU8);

		commit("-300");
		EXPECT_EQ(input->value(), 255);
		EXPECT_TRUE(warning());
	}
}
