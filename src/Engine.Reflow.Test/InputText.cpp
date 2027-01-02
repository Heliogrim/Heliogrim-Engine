#include "pch.h"

/**/

#include "DeathProbe.hpp"
#include "RouterFixture.hpp"
#include "WidgetTestKit.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Module;
import Engine.Platform;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;
#if defined(HG_ALLOC_GATE)
import Engine.Memory.Gate;
#endif

using namespace hg;
using namespace hg::engine::reflow;
using namespace ReflowModule;

namespace hg::test {
	namespace key = ::hg::engine::input::key;
	namespace mod = ::hg::engine::input::mod;

	class FakeTextClipboard final :
		public uikit::TextClipboard {
	public:
		String content;

	public:
		[[nodiscard]] String get() const override {
			return content;
		}

		void set(const StringView utf8_) override {
			content = utf8_;
		}
	};

	class InputTextFixture :
		public RouterFixture {
	public:
		sptr<uikit::InputText> input;

	public:
		void SetUp() override {
			RouterFixture::SetUp();
			input = uikit::makeInputText();
			mount(input);
		}

		void focusWith(const StringView value_) {
			input->setValue(value_);
			router.focus(window, input);
		}

		[[nodiscard]] sptr<uikit::Text> valueText() const {
			return input->valueText();
		}
	};

	using InputText = InputTextFixture;

	class CompositionPlatform final :
		public engine::Platform {
	public:
		u32 cleared = 0u;
		String clipboard;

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

		[[nodiscard]] String clipboardText() const override { return clipboard; }

		void setClipboardText(const StringView utf8_) override { clipboard = utf8_; }

		void clearTextComposition() override { ++cleared; }
	};

	TEST_F(InputText, SettleDropsAnOpenComposition) {
		focusWith("abc");
		auto changes = 0u;
		discard = input->onInputChange([&changes](const auto&) {
			++changes;
			return EventResponse::eConsumed;
		});
		router.route(window, ::hg::engine::input::event::TextInputEvent { String { "ka" }, true });
		ASSERT_FALSE(input->edit().composition().empty());

		engine::core::Modules modules {};
		CompositionPlatform platform {};
		modules.addRootModule(static_cast<ref<engine::Platform>>(platform));

		input->settleEdit();
		modules.removeRootModule(static_cast<ref<engine::Platform>>(platform));

		EXPECT_GE(platform.cleared, 1u);

		EXPECT_TRUE(input->edit().composition().empty());
		EXPECT_EQ(input->edit().text(), "abc");
		EXPECT_EQ(input->value(), "abc");
		EXPECT_EQ(changes, 0u);
	}

	TEST_F(InputText, ReadOnlyCopies) {
		// Committed once, so there is an undo step to refuse
		focusWith("KnightController");
		key(key::end);
		text(".cpp");
		key(key::enter);
		ASSERT_EQ(input->value(), "KnightController.cpp");
		auto changes = 0u;
		discard = input->onInputChange([&changes](const auto&) {
			++changes;
			return EventResponse::eConsumed;
		});
		engine::core::Modules modules {};
		CompositionPlatform platform {};
		platform.clipboard = "pasted";
		modules.addRootModule(static_cast<ref<engine::Platform>>(platform));

		input->setReadOnly(true);
		text("7");
		router.route(window, ::hg::engine::input::event::TextInputEvent { String { "ka" }, true });
		key('a', mod::ctrl);
		key('v', mod::ctrl);
		key('x', mod::ctrl);
		key('z', mod::ctrl);
		key(key::backspace);
		key(key::del);
		key('a', mod::ctrl);
		key('c', mod::ctrl);
		modules.removeRootModule(static_cast<ref<engine::Platform>>(platform));

		EXPECT_TRUE(input->isFocusable());
		EXPECT_TRUE(input->edit().composition().empty());
		EXPECT_EQ(input->edit().text(), "KnightController.cpp");
		EXPECT_EQ(input->value(), "KnightController.cpp");
		EXPECT_EQ(platform.clipboard, "KnightController.cpp");
		EXPECT_EQ(changes, 0u);
	}

	TEST_F(InputText, ReadOnlyDropsUncommittedText) {
		focusWith("abc");
		auto changes = 0u;
		discard = input->onInputChange([&changes](const auto&) {
			++changes;
			return EventResponse::eConsumed;
		});
		key(key::end);
		text("x");
		ASSERT_EQ(input->edit().text(), "abcx");

		input->setReadOnly(true);
		router.blur(window);

		EXPECT_EQ(input->edit().text(), "abc");
		EXPECT_EQ(valueText()->getText(), "abc");
		EXPECT_EQ(input->value(), "abc");
		EXPECT_TRUE(input->isPristine());
		EXPECT_EQ(changes, 0u);
	}

	TEST_F(InputText, ReadOnlyMovesCaretAndSelects) {
		input->setValue("abc");
		input->setReadOnly(true);
		tick(window);

		mouse(2, 2, true, ::hg::engine::input::mouse::left);
		mouse(2, 2, false, ::hg::engine::input::mouse::left);
		EXPECT_EQ(input->edit().selectedText(), "abc");

		// The first click only focuses, which selects all
		mouse(2, 2, true, ::hg::engine::input::mouse::left);
		mouse(2, 2, false, ::hg::engine::input::mouse::left);
		EXPECT_EQ(input->edit().marks().caret, 0uz);
		EXPECT_EQ(input->edit().selectedText(), "");

		key(key::end);
		EXPECT_EQ(input->edit().marks().caret, 3uz);
		key(key::left);
		EXPECT_EQ(input->edit().marks().caret, 2uz);
		key(key::home);
		EXPECT_EQ(input->edit().marks().caret, 0uz);
		key(key::right, mod::shift);
		key(key::right, mod::shift);
		EXPECT_EQ(input->edit().selectedText(), "ab");
	}

	TEST_F(InputText, ArrowKeysMoveCaretAndTypeNothing) {
		focusWith("abc");
		key(key::end);

		EXPECT_TRUE(key(key::left).isConsumed());
		EXPECT_EQ(input->edit().text(), "abc");
		EXPECT_EQ(input->edit().marks().caret, 2uz);

		key(key::right);
		EXPECT_EQ(input->edit().marks().caret, 3uz);
	}

	TEST_F(InputText, TextInputInsertsAtCaret) {
		focusWith("abc");
		key(key::end);
		key(key::left);

		EXPECT_TRUE(text("ä€").isConsumed());
		EXPECT_EQ(input->edit().text(), "abä€c");
		EXPECT_EQ(valueText()->getText(), "abä€c");
	}

	TEST_F(InputText, MinusIsTyped) {
		focusWith("");

		EXPECT_TRUE(key('-').isConsumed());
		text("-");
		EXPECT_EQ(input->edit().text(), "-");
	}

	TEST_F(InputText, TickSyncsBufferFromBoundValue) {
		input->setValue("guid");
		input->tick();
		EXPECT_EQ(valueText()->getText(), "guid");

		router.focus(window, input);
		key(key::end);
		text("x");
		EXPECT_EQ(input->edit().text(), "guidx");

		router.blur(window);
		EXPECT_EQ(input->value(), "guidx");
		EXPECT_FALSE(valueText()->editMarks().has_value());
	}

	TEST_F(InputText, CtrlSIsUnhandled) {
		focusWith("abc");

		EXPECT_FALSE(key('s', mod::ctrl).isConsumed());
	}

	TEST_F(InputText, EscapeRevertsToValue) {
		u32 changes = 0u;
		::hg::discard = input->onInputChange([&changes](ref<const InputChangeEvent>) {
			++changes;
			return EventResponse::eConsumed;
		});
		focusWith("abc");
		text("x");

		EXPECT_TRUE(key(key::escape).isConsumed());
		EXPECT_EQ(input->edit().text(), "abc");
		EXPECT_EQ(valueText()->getText(), "abc");

		router.blur(window);
		EXPECT_EQ(input->value(), "abc");
		EXPECT_EQ(changes, 0u);
	}

	TEST_F(InputText, EnterCommitsAndSelectsAll) {
		auto changes = 0u;
		::hg::discard = input->onInputChange([&changes](ref<const InputChangeEvent>) {
			++changes;
			return EventResponse::eConsumed;
		});
		focusWith("abc");
		key(key::end);
		text("x");

		key(key::enter);
		EXPECT_EQ(input->value(), "abcx");
		EXPECT_EQ(input->edit().selectedText(), "abcx");

		key(key::home);
		key(key::enter);
		EXPECT_EQ(input->value(), "abcx");
		EXPECT_EQ(changes, 1u);
		EXPECT_EQ(input->edit().selectedText(), "abcx");
	}

	TEST_F(InputText, EnterLeavesNoCaretWhenTheListenerBlurs) {
		focusWith("abc");
		::hg::discard = input->onInputChange([this](ref<const InputChangeEvent>) {
			router.blur(window);
			return EventResponse::eConsumed;
		});
		text("x");

		key(key::enter);

		EXPECT_FALSE(valueText()->editMarks().has_value());
		EXPECT_EQ(input->edit().selectedText(), "");
	}

	TEST_F(InputText, EscapeOnDirtyEditRevertsAndIsConsumed) {
		focusWith("abc");
		text("x");

		EXPECT_TRUE(key(key::escape).isConsumed());
		EXPECT_EQ(input->edit().text(), input->value());
		EXPECT_TRUE(input->state().isFocus());
	}

	TEST_F(InputText, EscapeOnPristineFieldBlurs) {
		auto changes = 0u;
		::hg::discard = input->onInputChange([&changes](ref<const InputChangeEvent>) {
			++changes;
			return EventResponse::eConsumed;
		});
		focusWith("abc");

		EXPECT_TRUE(key(key::escape).isConsumed());
		EXPECT_FALSE(input->state().isFocus());
		EXPECT_EQ(changes, 0u);
	}

	TEST_F(InputText, EscapeDuringCompositionKeepsFocus) {
		focusWith("abc");
		router.route(window, ::hg::engine::input::event::TextInputEvent { String { "ka" }, true });

		EXPECT_TRUE(key(key::escape).isConsumed());
		EXPECT_TRUE(input->edit().composition().empty());
		EXPECT_EQ(input->edit().text(), "abc");
		EXPECT_TRUE(input->state().isFocus());

		EXPECT_TRUE(key(key::escape).isConsumed());
		EXPECT_FALSE(input->state().isFocus());
	}

	TEST_F(InputText, EnterDuringCompositionCommitsComposedText) {
		focusWith("abc");
		router.route(window, ::hg::engine::input::event::TextInputEvent { String { "ab" }, true });

		EXPECT_TRUE(key(key::enter).isConsumed());
		EXPECT_TRUE(input->edit().composition().empty());
		EXPECT_EQ(input->value(), "ab");
		EXPECT_EQ(input->edit().selectedText(), "ab");
	}

	TEST_F(InputText, FocusClickSelectsAllLaterClickPlacesCaret) {
		input->setValue("abc");
		input->tick();
		tick(window);

		mouse(2, 2, true, ::hg::engine::input::mouse::left);
		mouse(2, 2, false, ::hg::engine::input::mouse::left);
		EXPECT_EQ(input->edit().selectedText(), "abc");

		mouse(2, 2, true, ::hg::engine::input::mouse::left);
		mouse(2, 2, false, ::hg::engine::input::mouse::left);
		EXPECT_FALSE(input->edit().hasSelection());
		EXPECT_EQ(input->edit().marks().caret, 0uz);
	}

	TEST_F(InputText, FocusBeforeMouseDownKeepsSelectAll) {
		input->setValue("abc");
		input->tick();
		tick(window);

		// A router that focuses first: the press is already marked
		input->state() |= WidgetStateFlagBits::ePress;
		router.focus(window, input);
		mouse(2, 2, true, ::hg::engine::input::mouse::left);
		mouse(2, 2, false, ::hg::engine::input::mouse::left);
		EXPECT_EQ(input->edit().selectedText(), "abc");

		mouse(2, 2, true, ::hg::engine::input::mouse::left);
		mouse(2, 2, false, ::hg::engine::input::mouse::left);
		EXPECT_FALSE(input->edit().hasSelection());
	}

	TEST_F(InputText, PressConsumedInPreviewDoesNotSwallowNextClick) {
		input->setValue("abc");
		input->tick();
		tick(window);

		// The router focuses, but the down never reaches the field
		input->state() |= WidgetStateFlagBits::ePress;
		router.focus(window, input);
		mouse(2, 2, false, ::hg::engine::input::mouse::left);

		mouse(2, 2, true, ::hg::engine::input::mouse::left);
		EXPECT_FALSE(input->edit().hasSelection());
	}

	TEST_F(InputText, ClickCancelsOpenComposition) {
		focusWith("ab");
		key(key::end);
		tick(window);
		router.route(window, ::hg::engine::input::event::TextInputEvent { String { "か" }, true });

		engine::core::Modules modules {};
		CompositionPlatform platform {};
		modules.addRootModule(static_cast<ref<engine::Platform>>(platform));

		mouse(2, 2, true, ::hg::engine::input::mouse::left);
		modules.removeRootModule(static_cast<ref<engine::Platform>>(platform));

		EXPECT_EQ(platform.cleared, 1u);
		EXPECT_TRUE(input->edit().composition().empty());
		EXPECT_EQ(valueText()->getText(), "ab");
		EXPECT_EQ(input->edit().marks().caret, 0uz);
	}

	TEST_F(InputText, EditingChordsAndEscapeEndComposition) {
		focusWith("ab");
		text("c");

		engine::core::Modules modules {};
		CompositionPlatform platform {};
		modules.addRootModule(static_cast<ref<engine::Platform>>(platform));

		auto cleared = 0u;
		const auto endsComposition = [&](const u32 key_, const u16 modifier_) {
			router.route(window, ::hg::engine::input::event::TextInputEvent { String { "か" }, true });
			key(key_, modifier_);
			EXPECT_TRUE(input->edit().composition().empty()) << key_;
			EXPECT_EQ(platform.cleared, ++cleared) << key_;
		};

		endsComposition('z', mod::ctrl);
		endsComposition('y', mod::ctrl);
		endsComposition('a', mod::ctrl);
		endsComposition('v', mod::ctrl);
		endsComposition(key::enter, {});
		endsComposition(key::escape, {});

		modules.removeRootModule(static_cast<ref<engine::Platform>>(platform));
	}

	TEST_F(InputText, MinLengthRejectsCommit) {
		input->getDataAttributes().update<attr::InputData::limits>(math::vec2_t<String::size_type> { 3uz, 8uz });
		auto changes = 0u;
		discard = input->onInputChange([&changes](const auto&) {
			++changes;
			return EventResponse::eConsumed;
		});
		focusWith("abc");

		text("ab");
		router.blur(window);
		EXPECT_EQ(input->value(), "abc");
		EXPECT_EQ(changes, 0u);
	}

	TEST_F(InputText, RejectedTextStaysAfterBlur) {
		input->getDataAttributes().update<attr::InputData::limits>(math::vec2_t<String::size_type> { 3uz, 8uz });
		focusWith("abc");

		text("ab");
		router.blur(window);
		tick(window);
		EXPECT_EQ(input->edit().text(), "ab");
		EXPECT_EQ(valueText()->getText(), "ab");

		router.focus(window, input);
		EXPECT_EQ(input->edit().text(), "ab");
	}

	TEST_F(InputText, SettleCommitsTypedText) {
		auto changes = 0u;
		discard = input->onInputChange([&changes](const auto&) {
			++changes;
			return EventResponse::eConsumed;
		});
		focusWith("abc");

		text("hello");
		input->settleEdit();

		EXPECT_EQ(input->value(), "hello");
		EXPECT_EQ(changes, 1u);
		EXPECT_FALSE(input->isDirty());
		EXPECT_TRUE(input->state().isFocus());
	}

	TEST_F(InputText, SettleDropsRejectedText) {
		input->getDataAttributes().update<attr::InputData::limits>(math::vec2_t<String::size_type> { 3uz, 8uz });
		auto changes = 0u;
		discard = input->onInputChange([&changes](const auto&) {
			++changes;
			return EventResponse::eConsumed;
		});
		focusWith("abc");

		text("ab");
		input->settleEdit();

		EXPECT_EQ(input->value(), "abc");
		EXPECT_EQ(input->edit().text(), "abc");
		EXPECT_EQ(valueText()->getText(), "abc");
		EXPECT_EQ(changes, 0u);
		EXPECT_FALSE(input->isDirty());
		EXPECT_FALSE(input->styleStates() & InteractiveStateFlagBits::eInvalid);
		EXPECT_TRUE(input->state().isFocus());
	}

	TEST_F(InputText, MissingSlotDropsTypedText) {
		focusWith("abc");
		auto changes = 0u;
		discard = input->onInputChange([&changes](const auto&) {
			++changes;
			return EventResponse::eConsumed;
		});
		text("x");

		input->onBindingMissing(attr::InputData::value, true);
		tick(window);
		router.blur(window);

		EXPECT_EQ(changes, 0u);
		EXPECT_EQ(input->value(), "abc");
		EXPECT_FALSE(input->isDirty());
	}

	TEST_F(InputText, MissingValueDoesNotReset) {
		input->setDefaultValue(Some(String { "def" }));
		focusWith("abc");
		auto changes = 0u;
		discard = input->onInputChange([&changes](const auto&) {
			++changes;
			return EventResponse::eConsumed;
		});
		input->onBindingMissing(attr::InputData::value, true);
		tick(window);

		input->reset();

		EXPECT_EQ(changes, 0u);
		EXPECT_EQ(input->value(), "abc");
	}

	TEST_F(InputText, SettleWithoutEditIsSilent) {
		focusWith("abc");
		auto changes = 0u;
		discard = input->onInputChange([&changes](const auto&) {
			++changes;
			return EventResponse::eConsumed;
		});
		key('a', mod::ctrl);

		input->settleEdit();

		EXPECT_EQ(input->value(), "abc");
		EXPECT_EQ(changes, 0u);
		EXPECT_FALSE(input->isDirty());
		EXPECT_FALSE(input->styleStates() & InteractiveStateFlagBits::eInvalid);
		EXPECT_FALSE(input->styleStates() & InteractiveStateFlagBits::eWarning);
		EXPECT_TRUE(input->state().isFocus());

		// The selection is still there to be replaced
		text("x");
		EXPECT_EQ(input->edit().text(), "x");
	}

	TEST_F(InputText, SettleForgetsTheUndoHistory) {
		focusWith("abc");
		key(key::end);
		text("d");
		input->settleEdit();

		key('z', mod::ctrl);
		EXPECT_EQ(input->edit().text(), "abcd");
		EXPECT_EQ(input->value(), "abcd");
	}

	TEST_F(InputText, PressOnUnfocusableSiblingBlursAndCommits) {
		const auto sibling = make_sptr<Leaf>("sibling", &log);
		size(sibling, 20.F);
		mount(a);
		a->clearChildren();
		a->addChild(sibling);
		a->addChild(input);
		tick(window);
		focusWith("abc");
		text("x");

		mouse(5, 5, true);

		EXPECT_FALSE(input->state().isFocus());
		EXPECT_EQ(input->value(), "x");
	}

	TEST_F(InputText, PressInsideFocusedFieldKeepsFocus) {
		focusWith("abc");

		mouse(5, 5, true);

		EXPECT_TRUE(input->state().isFocus());
	}

	TEST_F(InputText, UndoInsideField) {
		focusWith("abc");
		key(key::end);
		text("d");

		key('z', mod::ctrl);
		EXPECT_EQ(input->edit().text(), "abc");
		EXPECT_EQ(input->value(), "abc");
	}

	TEST_F(InputText, MaxLengthFromLimits) {
		input->getDataAttributes().update<attr::InputData::limits>(math::vec2_t<String::size_type> { 0uz, 3uz });
		focusWith("");

		text("abcdef");
		EXPECT_EQ(input->edit().text(), "abc");

		router.blur(window);
		EXPECT_EQ(input->value(), "abc");
	}

	TEST_F(InputText, CompositionIsDrawnButNotEntered) {
		focusWith("ab");
		key(key::end);

		router.route(window, ::hg::engine::input::event::TextInputEvent { String { "か" }, true });
		EXPECT_EQ(input->edit().text(), "ab");
		EXPECT_EQ(valueText()->getText(), "abか");
		ASSERT_TRUE(valueText()->editMarks().has_value());
		EXPECT_EQ(valueText()->editMarks()->caret, valueText()->getText().size());

		text("漢");
		EXPECT_EQ(input->edit().text(), "ab漢");
		EXPECT_EQ(valueText()->getText(), "ab漢");

		router.route(window, ::hg::engine::input::event::TextInputEvent { String { "か" }, true });
		router.blur(window);
		EXPECT_EQ(valueText()->getText(), "ab漢");
		EXPECT_EQ(input->value(), "ab漢");
	}

	TEST_F(InputText, ValueTextCarriesFieldTextComponent) {
		const auto value = valueText();
		ASSERT_NE(value, nullptr);

		const auto& classes = value->getStaticClassList();
		EXPECT_TRUE(std::ranges::any_of(classes, [](const auto& entry_) {
			return std::visit([](const auto& name_) { return StringView { name_ } == uikit::UikitComponentNames::fieldText; }, entry_);
		}));
		EXPECT_EQ(value->stateHost.lock(), input);
		EXPECT_EQ(input->getContent()->getLayoutAttributes().valueOf<attr::BoxLayout::placement>(), ReflowPlacement::eMiddleLeft);
		EXPECT_EQ(value->getLayoutAttributes().valueOf<attr::BoxLayout::widthGrow>(), 1.F);
	}

	TEST_F(InputText, EmptyFieldKeepsOneLineBoxHeight) {
		const auto value = valueText();
		const auto& style = value->getStyleAttributes();
		const auto& padding = value->getLayoutAttributes().valueOf<attr::BoxLayout::padding>();
		const auto expected = style.valueOf<attr::TextStyle::fontSize>() * style.valueOf<attr::TextStyle::lineHeight>()
			+ padding.y + padding.w;

		const auto minHeight = value->getLayoutAttributes().valueOf<attr::BoxLayout::minHeight>();
		EXPECT_EQ(minHeight.type, ReflowUnitType::eAbsolute);
		EXPECT_EQ(minHeight.value, expected);
		EXPECT_EQ(value->getLayoutState().layoutSize.y, expected);
	}

	TEST(TextEditClipboard, CopyWithoutSelectionKeepsClipboard) {
		TextEditModel model {};
		model.reset("hello");
		FakeTextClipboard clipboard {};
		clipboard.content = "keep";

		uikit::routeTextEditKey(model, ::hg::engine::input::event::KeyboardEvent { 'c', true, mod::ctrl }, clipboard);
		EXPECT_EQ(clipboard.content, "keep");
	}

	TEST(TextEditClipboard, CopyWritesSelectionAndKeepsText) {
		TextEditModel model {};
		model.reset("hello");
		model.setCaret(1uz, false);
		model.setCaret(4uz, true);
		FakeTextClipboard clipboard {};

		const auto [reply, action] = uikit::routeTextEditKey(model, ::hg::engine::input::event::KeyboardEvent { 'c', true, mod::ctrl }, clipboard);
		EXPECT_TRUE(reply.isConsumed());
		EXPECT_EQ(action, TextEditKeyAction::eCopy);
		EXPECT_EQ(clipboard.content, "ell");
		EXPECT_EQ(model.text(), "hello");
		EXPECT_EQ(model.selectedText(), "ell");
	}

	TEST(TextEditClipboard, CutWritesSelectionAndErasesIt) {
		TextEditModel model {};
		model.reset("hello");
		model.setCaret(4uz, false);
		model.setCaret(1uz, true);
		FakeTextClipboard clipboard {};
		const auto cut = ::hg::engine::input::event::KeyboardEvent { 'x', true, mod::ctrl };

		EXPECT_EQ(uikit::routeTextEditKey(model, cut, clipboard).second, TextEditKeyAction::eEdited);
		EXPECT_EQ(clipboard.content, "ell");
		EXPECT_EQ(model.text(), "ho");
		EXPECT_EQ(model.marks().caret, 1uz);

		EXPECT_EQ(uikit::routeTextEditKey(model, cut, clipboard).second, TextEditKeyAction::eSwallowed);
		EXPECT_EQ(clipboard.content, "ell");
		EXPECT_EQ(model.text(), "ho");
	}

	TEST(TextEditClipboard, PasteReplacesSelection) {
		TextEditModel model {};
		model.reset("hello");
		model.setCaret(1uz, false);
		model.setCaret(4uz, true);
		FakeTextClipboard clipboard {};
		const auto paste = ::hg::engine::input::event::KeyboardEvent { 'v', true, mod::ctrl };

		EXPECT_EQ(uikit::routeTextEditKey(model, paste, clipboard).second, TextEditKeyAction::eSwallowed);
		EXPECT_EQ(model.text(), "hello");

		clipboard.content = "ä€";
		EXPECT_EQ(uikit::routeTextEditKey(model, paste, clipboard).second, TextEditKeyAction::eEdited);
		EXPECT_EQ(model.text(), "hä€o");
		EXPECT_EQ(model.marks().caret, String { "hä€" }.size());
	}

	class InputTextMixed :
		public InputTextFixture {
	public:
		s32 changes = 0;

	public:
		void SetUp() override {
			InputTextFixture::SetUp();
			input->setValue("abc");
		}

		void listen() {
			::hg::discard = input->onInputChange([this](ref<const InputChangeEvent>) {
				++changes;
				return EventResponse::eConsumed;
			});
		}

		void expectShown(const StringView text_, const bool word_, const StringView key_ = uikit::UikitComponentNames::fieldText) {
			const auto value = valueText();
			const auto& classes = value->getStaticClassList();
			EXPECT_EQ(value->getText(), text_);
			EXPECT_EQ(classes.contains(uikit::UikitComponentNames::fieldMixedText), word_);
			EXPECT_EQ(classes.contains(key_), not word_);
		}

		void expectMixedShown() {
			EXPECT_TRUE(input->isMixed());
			expectShown("mixed", true);
		}
	};

	TEST_F(InputTextMixed, MixedShowsWordWithMixedKey) {
		input->setMixed(true);
		tick(window);
		expectMixedShown();

		input->setMixed(false);
		tick(window);
		EXPECT_FALSE(input->isMixed());
		expectShown("abc", false);
	}

	TEST_F(InputTextMixed, MixedRestoresMonoKey) {
		input = uikit::makeInputText(uikit::UikitComponentNames::fieldMonoText);
		mount(input);

		input->setMixed(true);
		expectMixedShown();

		input->setMixed(false);
		expectShown("", false, uikit::UikitComponentNames::fieldMonoText);
	}

	TEST_F(InputTextMixed, MixedTypingReplacesWord) {
		input->setMixed(true);
		listen();
		router.focus(window, input);
		expectMixedShown();

		text("5");
		expectShown("5", false);

		key(key::enter);
		EXPECT_EQ(input->value(), "5");
		EXPECT_FALSE(input->isMixed());
		EXPECT_EQ(changes, 1);
	}

	TEST_F(InputTextMixed, MixedCheckedFieldAsksForAnyText) {
		auto asked = 0u;
		input->check = [&asked](const StringView) {
			++asked;
			return String { "Refused." };
		};
		input->setMixed(true);
		listen();
		router.focus(window, input);

		text("a");
		key(key::backspace);
		asked = 0u;
		key(key::enter);

		EXPECT_FALSE(input->isDirty());
		EXPECT_EQ(input->message(), "");
		EXPECT_EQ(asked, 0u);
		expectMixedShown();

		text("abc");
		asked = 0u;
		key(key::enter);

		EXPECT_EQ(asked, 1u);
		EXPECT_TRUE(input->message().starts_with("Refused."));
		EXPECT_TRUE(input->isMixed());
		EXPECT_EQ(changes, 0);
	}

	TEST_F(InputTextMixed, MixedEmptyCommitIsNoOp) {
		input->setMixed(true);
		listen();

		const auto expectUntouched = [this] {
			router.blur(window);
			tick(window);
			input->disable();
			input->enable();
			tick(window);

			EXPECT_EQ(input->value(), "abc");
			EXPECT_EQ(changes, 0);
			expectMixedShown();
		};

		router.focus(window, input);
		key(key::enter);
		expectUntouched();

		router.focus(window, input);
		text("5");
		key(key::backspace);
		expectShown("mixed", true);
		EXPECT_FALSE(input->isDirty());
		key(key::enter);
		expectUntouched();
	}

	TEST_F(InputTextMixed, MixedEscapeReturnsToMixed) {
		input->setMixed(true);
		listen();

		router.focus(window, input);
		text("5");
		key(key::escape);

		expectMixedShown();
		EXPECT_EQ(changes, 0);
	}

	TEST_F(InputTextMixed, MixedSetEndsComposition) {
		router.focus(window, input);
		router.route(window, ::hg::engine::input::event::TextInputEvent { String { "1" }, true });
		ASSERT_FALSE(input->edit().composition().empty());

		input->setMixed(true);

		EXPECT_TRUE(input->edit().composition().empty());
		expectMixedShown();
	}

	TEST_F(InputTextMixed, MixedSetOnTypedTextKeepsIt) {
		router.focus(window, input);
		text("5");
		input->setMixed(true);

		expectShown("5", false);
		EXPECT_TRUE(input->isDirty());

		key(key::enter);
		EXPECT_EQ(input->value(), "5");
		EXPECT_FALSE(input->isMixed());
	}

	TEST_F(InputTextMixed, MixedSetOnEmptiedTextShowsMixed) {
		router.focus(window, input);
		key(key::backspace);
		ASSERT_TRUE(input->isDirty());

		input->setMixed(true);

		expectMixedShown();
		EXPECT_FALSE(input->isDirty());
	}

	TEST_F(InputTextMixed, MixedClickThenType) {
		input->setMixed(true);
		router.focus(window, input);

		mouse(2, 2, true, ::hg::engine::input::mouse::left);
		mouse(2, 2, false, ::hg::engine::input::mouse::left);
		expectMixedShown();

		text("5");
		expectShown("5", false);
		key(key::enter);
		EXPECT_EQ(input->value(), "5");
		EXPECT_FALSE(input->isMixed());
	}

	TEST_F(InputTextMixed, MixedSetFromListenerSurvives) {
		::hg::discard = input->onInputChange([this](ref<const InputChangeEvent>) {
			input->setMixed(true);
			return EventResponse::eConsumed;
		});

		router.focus(window, input);
		text("5");
		key(key::enter);
		expectMixedShown();
	}

	TEST_F(InputTextMixed, MixedSettles) {
		input->setMixed(true);
		tick(window);
		tick(window);

		EXPECT_FALSE(input->shouldTick());
		expectMixedShown();
	}

	TEST_F(InputTextMixed, MixedShowsComposition) {
		input->setMixed(true);
		router.focus(window, input);
		router.route(window, ::hg::engine::input::event::TextInputEvent { String { "1" }, true });

		expectShown("1", false);
		EXPECT_TRUE(input->isMixed());
	}

	TEST_F(InputTextMixed, IsChangedAgainstDefault) {
		EXPECT_FALSE(input->isChanged());

		input->setDefaultValue(SomeVal<String>(String { "abc" }));
		EXPECT_FALSE(input->isChanged());

		input->setDefaultValue(SomeVal<String>(String { "xyz" }));
		EXPECT_TRUE(input->isChanged());

		input->setDefaultValue(SomeVal<String>(String { "abc" }));
		input->setMixed(true);
		EXPECT_TRUE(input->isChanged());

		input->setDefaultValue(None);
		EXPECT_FALSE(input->isChanged());
	}

	TEST_F(InputTextMixed, ResetCommitsDefaultOnce) {
		std::vector<InputChangePhase> phases {};
		::hg::discard = input->onInputChange([&phases](ref<const InputChangeEvent> event_) {
			phases.push_back(event_.phase);
			return EventResponse::eConsumed;
		});
		input->setDefaultValue(SomeVal<String>(String { "xyz" }));

		const auto expectResetCommit = [this, &phases] {
			// A pending validation must not send a second event
			tick(window);
			EXPECT_EQ(phases, std::vector { InputChangePhase::eCommit });
			EXPECT_EQ(input->value(), "xyz");
			EXPECT_FALSE(input->isMixed());
			EXPECT_FALSE(input->isChanged());
			EXPECT_TRUE(input->isPristine());
			expectShown("xyz", false);
			phases.clear();
		};

		input->reset();
		expectResetCommit();

		input->reset();
		expectResetCommit();

		input->setMixed(true);
		input->reset();
		expectResetCommit();

		router.focus(window, input);
		text("5");
		input->reset();
		expectResetCommit();
	}

	TEST_F(InputTextMixed, ResetWithoutDefaultIsNoOp) {
		input->setMixed(true);
		router.focus(window, input);
		text("5");
		listen();

		input->reset();

		EXPECT_EQ(changes, 0);
		EXPECT_TRUE(input->isMixed());
		EXPECT_TRUE(input->isDirty());
		expectShown("5", false);
	}

	TEST_F(InputTextMixed, ResetEndsComposition) {
		input->setDefaultValue(SomeVal<String>(String { "xyz" }));
		router.focus(window, input);
		router.route(window, ::hg::engine::input::event::TextInputEvent { String { "1" }, true });
		listen();

		input->reset();

		EXPECT_TRUE(input->edit().composition().empty());
		EXPECT_EQ(input->value(), "xyz");
		EXPECT_EQ(changes, 1);
		expectShown("xyz", false);
	}

	class InputTextBinding :
		public InputTextFixture {
	public:
		Signal<String> signal { String { "1" } };
		Opt<String> polled { String { "1" } };

	public:
		void bindSignal() {
			bindSlot<attr::InputData::value>(*input, signal.source());
			runBindings();
		}

		void bindPolled() {
			bindSlot<attr::InputData::value>(*input, poll<String>([this] { return polled; }));
			runBindings();
		}

		void follow(const StringView value_) {
			signal.set(String { value_ });
			runBindings();
		}

		void expectValue(const StringView value_, const StringView text_) {
			EXPECT_EQ(input->value(), value_);
			EXPECT_EQ(valueText()->getText(), text_);
		}
	};

	TEST_F(InputTextBinding, BoundValueShowsAfterLayout) {
		bindSignal();
		expectValue("1", "1");

		follow("2");
		expectValue("2", "2");
	}

	TEST_F(InputTextBinding, BoundValueWaitsWhileTyping) {
		bindSignal();
		router.focus(window, input);
		text("7");

		follow("2");
		expectValue("1", "7");

		key(::hg::engine::input::key::escape);
		runBindings();
		expectValue("2", "2");
	}

	TEST_F(InputTextBinding, BoundValueWhileFocusedShowsOnBlur) {
		bindSignal();
		router.focus(window, input);
		tick(window);

		follow("2");
		router.blur(window);
		tick(window);

		expectValue("2", "2");
	}

	TEST_F(InputTextBinding, BoundValueFollowsAfterCommit) {
		bindSignal();
		router.focus(window, input);
		text("7");
		key(::hg::engine::input::key::enter);

		follow("2");
		expectValue("2", "2");
	}

	TEST_F(InputTextBinding, MissingValueEmptiesAndDisables) {
		bindPolled();

		polled = None;
		runBindings();
		EXPECT_EQ(valueText()->getText(), "");
		EXPECT_FALSE(input->isEnabled());
		EXPECT_TRUE(input->styleStates() & InteractiveStateFlagBits::eDisable);

		input->enable();
		EXPECT_FALSE(input->isEnabled());

		polled = Some(String { "2" });
		runBindings();
		EXPECT_TRUE(input->isEnabled());
		EXPECT_FALSE(input->styleStates() & InteractiveStateFlagBits::eDisable);
		expectValue("2", "2");
	}

	TEST_F(InputTextBinding, EnableWhileMissingStaysValid) {
		bindPolled();
		polled = None;
		runBindings();

		input->disable();
		input->enable();
		EXPECT_FALSE(input->styleStates() & InteractiveStateFlagBits::eInvalid);

		polled = Some(String { "2" });
		runBindings();
		EXPECT_TRUE(input->isEnabled());
		EXPECT_FALSE(input->styleStates() & InteractiveStateFlagBits::eInvalid);
		expectValue("2", "2");
	}

	TEST_F(InputTextBinding, CodeDisableSurvivesMissing) {
		bindPolled();
		input->disable();

		polled = None;
		runBindings();
		polled = Some(String { "2" });
		runBindings();

		EXPECT_FALSE(input->isEnabled());
		EXPECT_TRUE(input->styleStates() & InteractiveStateFlagBits::eDisable);
	}

	TEST_F(InputTextBinding, MixedShowsNothingWhileMissing) {
		bindPolled();
		input->setMixed(true);
		runBindings();
		EXPECT_EQ(valueText()->getText(), "mixed");

		polled = None;
		runBindings();
		EXPECT_EQ(valueText()->getText(), "");

		polled = Some(String { "2" });
		runBindings();
		EXPECT_EQ(valueText()->getText(), "mixed");
	}

	TEST_F(InputTextBinding, BoundValueWaitsWhileComposing) {
		bindSignal();
		router.focus(window, input);
		router.route(window, ::hg::engine::input::event::TextInputEvent { String { "ka" }, true });

		follow("2");

		EXPECT_EQ(input->value(), "1");
		EXPECT_EQ(input->edit().composition(), "ka");
	}

	TEST_F(InputTextBinding, ReturningValueShowsBeforeEnable) {
		bindPolled();
		polled = None;
		runBindings();

		polled = Some(String { "2" });
		now += std::chrono::seconds { 1 };
		::hg::discard = scheduler.tick(now);

		EXPECT_TRUE(input->isEnabled());
		expectValue("2", "2");
	}

	TEST_F(InputTextBinding, SetValueMarksLayoutWithoutHandMark) {
		::hg::discard = input->clearLayoutPending();

		input->setValue("3");

		EXPECT_TRUE(input->state().isLayoutPending());
	}

	TEST_F(InputTextBinding, DisabledFocusedInputIgnoresKeys) {
		focusWith("abc");
		input->disable();
		s32 changes = 0;
		::hg::discard = input->onInputChange([&changes](ref<const InputChangeEvent>) {
			++changes;
			return EventResponse::eConsumed;
		});

		EXPECT_FALSE(text("5").isConsumed());
		EXPECT_FALSE(key(key::backspace).isConsumed());
		EXPECT_FALSE(key(key::enter).isConsumed());
		tick(window);

		expectValue("abc", "abc");
		EXPECT_EQ(changes, 0);
	}

	TEST_F(InputTextBinding, DisableDropsTheEdit) {
		focusWith("abc");
		text("7");
		s32 changes = 0;
		::hg::discard = input->onInputChange([&changes](ref<const InputChangeEvent>) {
			++changes;
			return EventResponse::eConsumed;
		});

		input->disable();
		router.blur(window);
		tick(window);

		expectValue("abc", "abc");
		EXPECT_EQ(changes, 0);
	}

	TEST_F(InputTextBinding, DisableDropsTheComposition) {
		focusWith("abc");
		router.route(window, ::hg::engine::input::event::TextInputEvent { String { "ka" }, true });
		ASSERT_EQ(input->edit().composition(), "ka");

		input->disable();

		EXPECT_EQ(input->edit().composition(), "");
	}

	TEST_F(InputText, MessageForLength) {
		namespace keys = ::hg::engine::input::key;
		focusWith("abc");
		// After the focus: a focused field takes no more than the maximum it had then
		input->getDataAttributes().update<attr::InputData::limits>(math::vec2_t<String::size_type> { 3uz, 8uz });

		text("abcdefghi");
		key(keys::enter);
		EXPECT_EQ(
			input->message(),
			"Must have at most 8 characters. The last valid value (abc) is used until fixed."
		);

		input->setValue("abc");
		router.focus(window, input);
		text("ab");
		key(keys::enter);
		EXPECT_EQ(
			input->message(),
			"Must have at least 3 characters. The last valid value (abc) is used until fixed."
		);
	}

	TEST_F(InputText, MessageWithoutALastValidText) {
		focusWith("");
		input->getDataAttributes().update<attr::InputData::limits>(math::vec2_t<String::size_type> { 3uz, 8uz });

		text("ab");
		key(::hg::engine::input::key::enter);

		EXPECT_EQ(input->message(), "Must have at least 3 characters. The last valid value is used until fixed.");
	}

	TEST_F(InputText, CheckRefusesWithItsReason) {
		focusWith("abc");
		auto changes = 0u;
		discard = input->onInputChange([&changes](const auto&) {
			++changes;
			return EventResponse::eConsumed;
		});
		auto asked = 0u;
		input->check = [&asked](const StringView text_) {
			++asked;
			return String { text_.contains('x') ? "Not a colour." : "" };
		};

		key(key::end);
		text("x");
		key(key::enter);

		EXPECT_EQ(input->message(), "Not a colour. The last valid value (abc) is used until fixed.");
		EXPECT_EQ(input->value(), "abc");
		EXPECT_EQ(input->edit().text(), "abcx");
		EXPECT_TRUE(input->isDirty());
		EXPECT_EQ(changes, 0u);

		key(key::end);
		key(key::backspace);
		text("d");
		key(key::enter);

		EXPECT_EQ(input->message(), "");
		EXPECT_EQ(input->value(), "abcd");
		EXPECT_EQ(changes, 1u);

		// The length limits come first
		input->getDataAttributes().update<attr::InputData::limits>(math::vec2_t<String::size_type> { 3uz, 8uz });
		text("x");
		asked = 0u;
		key(key::enter);

		EXPECT_EQ(
			input->message(),
			"Must have at least 3 characters. The last valid value (abcd) is used until fixed."
		);
		EXPECT_EQ(asked, 0u);
	}

	TEST_F(InputText, CheckMarksWhileTyping) {
		focusWith("abc");
		input->check = [](const StringView text_) { return String { text_.contains('x') ? "Not a colour." : "" }; };

		text("x");
		EXPECT_TRUE(input->styleStates() & InteractiveStateFlagBits::eInvalid);
		EXPECT_EQ(input->message(), "");

		key(key::backspace);
		EXPECT_FALSE(input->styleStates() & InteractiveStateFlagBits::eInvalid);
		EXPECT_EQ(input->value(), "abc");
	}

	TEST_F(InputText, SameCheckedTextIsNoEdit) {
		focusWith("abc");
		auto changes = 0u;
		discard = input->onInputChange([&changes](const auto&) {
			++changes;
			return EventResponse::eConsumed;
		});
		auto asked = 0u;
		input->check = [&asked](const StringView) {
			++asked;
			return String { "Refused." };
		};

		const auto expectNoEdit = [this, &changes, &asked] {
			EXPECT_FALSE(input->isDirty());
			EXPECT_FALSE(input->styleStates() & InteractiveStateFlagBits::eInvalid);
			EXPECT_EQ(input->message(), "");
			EXPECT_EQ(changes, 0u);
			EXPECT_EQ(asked, 0u);
		};

		text("abc");
		key(key::enter);
		expectNoEdit();

		key(key::end);
		text("d");
		key(key::backspace);
		asked = 0u;
		router.blur(window);
		expectNoEdit();

		focusWith("");
		text("a");
		key(key::backspace);
		asked = 0u;
		key(key::enter);
		expectNoEdit();

		// Without a check the same text is an edit as before
		input->check = nullptr;
		router.blur(window);
		focusWith("abc");
		text("abc");
		key(key::enter);
		EXPECT_EQ(changes, 1u);
	}

	TEST_F(InputText, DropInsideTheChangeIsSafe) {
		struct Row {
			const char* name;
			std::function<void(uikit::InputText&)> change;
		};
		const auto rows = std::array {
			Row { "commit", [](uikit::InputText& field_) { field_.updateValueAndValidity(true, true); } },
			Row { "typing", [](uikit::InputText& field_) {
				discard = field_.invokeOnTextInput(TextInputEvent { String { "y" }, false });
			} }
		};

		for (const auto& row : rows) {
			SCOPED_TRACE(row.name);
			input = uikit::makeInputText();
			mount(input);
			focusWith("abc");
			text("x");

			bool running = false;
			bool diedInside = false;
			auto probe = make_sptr<ReflowModule::DeathProbe>([&running] { return running; }, diedInside);
			std::weak_ptr<Widget> dropped = input;

			input->check = [this, &running, &dropped, held = ::hg::move(probe)](const StringView) {
				auto& inside = running;
				const auto& weak = dropped;
				inside = true;
				input->check = nullptr;
				mount(c);
				input.reset();
				EXPECT_FALSE(weak.expired());
				inside = false;
				return String {};
			};

			// Without the router, which holds the path of an event itself
			auto* const raw = input.get();
			row.change(*raw);

			EXPECT_EQ(input, nullptr);
			EXPECT_TRUE(dropped.expired());
			EXPECT_FALSE(diedInside);
		}
	}

	TEST_F(InputText, ShownTextAfterARefusalIsNoEdit) {
		focusWith("abc");
		auto changes = 0u;
		discard = input->onInputChange([&changes](const auto&) {
			++changes;
			return EventResponse::eConsumed;
		});
		auto asked = 0u;
		input->check = [&asked](const StringView) {
			++asked;
			return String { "Refused." };
		};

		text("x");
		key(key::enter);
		EXPECT_NE(input->message(), "");

		key(key::end);
		key(key::backspace);
		text("abc");
		asked = 0u;
		key(key::enter);

		EXPECT_FALSE(input->isDirty());
		EXPECT_FALSE(input->styleStates() & InteractiveStateFlagBits::eInvalid);
		EXPECT_EQ(input->message(), "");
		EXPECT_EQ(changes, 0u);
		EXPECT_EQ(asked, 0u);
	}

	TEST_F(InputText, DropInsideTheSearchCheckIsSafe) {
		auto field = uikit::makeSearchField("");
		auto searched = 0u;
		field->onSearch = [&searched](const StringView) {
			++searched;
		};
		input = field;
		mount(input);
		router.focus(window, input);

		auto* const raw = field.get();
		std::weak_ptr<Widget> dropped = input;
		input->check = [this](const StringView) {
			input->check = nullptr;
			mount(c);
			input.reset();
			return String {};
		};
		// The only holder left is `input`
		field.reset();

		// Without the router, which holds the path of an event itself
		discard = raw->invokeOnTextInput(TextInputEvent { String { "y" }, false });

		// A field that died under the check would not report
		EXPECT_EQ(searched, 1u);
		EXPECT_TRUE(dropped.expired());
	}

	TEST_F(InputText, PlaceholderShowsOnlyWhileEmpty) {
		input->setPlaceholder("Search");
		tick(window);
		EXPECT_EQ(valueText()->getText(), "Search");

		router.focus(window, input);
		EXPECT_EQ(valueText()->getText(), "Search");
		EXPECT_EQ(input->edit().text(), "");
		EXPECT_EQ(input->edit().selectedText(), "");

		text("a");
		EXPECT_EQ(valueText()->getText(), "a");

		key(key::backspace);
		EXPECT_EQ(valueText()->getText(), "Search");

		router.blur(window);
		EXPECT_EQ(valueText()->getText(), "Search");
		EXPECT_EQ(input->edit().text(), "");
		EXPECT_EQ(input->value(), "");
	}

	TEST_F(InputText, MixedWordStandsBeforeThePlaceholder) {
		input->setPlaceholder("Search");
		input->setMixed(true);
		tick(window);
		EXPECT_EQ(valueText()->getText(), "mixed");

		input->setMixed(false);
		tick(window);
		EXPECT_EQ(valueText()->getText(), "Search");
	}

	/**/

	class SearchFieldFixture :
		public InputTextFixture {
	public:
		sptr<uikit::SearchField> search;
		Vector<String> calls;

	public:
		void SetUp() override {
			RouterFixture::SetUp();
			search = uikit::makeSearchField("Search");
			search->onSearch = [this](StringView text_) { calls.emplace_back(text_); };
			input = search;
			mount(search);
			router.focus(window, search);
		}

		// The part of the row which stands before the closing pad
		[[nodiscard]] sptr<uikit::Text> total() const {
			const auto& row = (*search->getContent()->children())[1];
			const auto& parts = *row->children();
			return Cast<uikit::Text>(parts[parts.size() - 2uz]);
		}
	};

	using SearchField = SearchFieldFixture;

	TEST_F(SearchField, TrailingIsNoPartOfTheText) {
		text("a");
		search->setTrailing("4 hits");
		tick(window);

		EXPECT_EQ(total()->getText(), "4 hits");
		EXPECT_EQ(search->edit().text(), "a");
		EXPECT_EQ(calls, (Vector<String> { "a" }));
	}

	TEST_F(SearchField, PressOnTheTotalFocusesTheField) {
		search->setTrailing("4 hits");
		const auto part = total();
		ASSERT_EQ(part->getText(), "4 hits");

		// Without a font the total is 0 wide
		part->set<attr::BoxLayout::minWidth>(ReflowUnit { ReflowUnitType::eAbsolute, 40.F });
		router.blur(window);
		tick(window);
		ASSERT_FALSE(search->state().isFocus());

		const auto& place = part->getLayoutState();
		mouse(
			static_cast<s32>(place.layoutOffset.x + place.layoutSize.x / 2.F),
			static_cast<s32>(place.layoutOffset.y + place.layoutSize.y / 2.F),
			true,
			::hg::engine::input::mouse::left
		);

		EXPECT_TRUE(search->state().isFocus());
	}

	TEST_F(SearchField, ReportsEveryEdit) {
		text("a");
		text("b");
		key(key::backspace);

		EXPECT_EQ(calls, (Vector<String> { "a", "ab", "a" }));
	}

	TEST_F(SearchField, PasteReportsOnce) {
		engine::core::Modules modules {};
		CompositionPlatform platform {};
		modules.addRootModule(static_cast<ref<engine::Platform>>(platform));

		platform.clipboard = "abc";
		key('v', mod::ctrl);
		modules.removeRootModule(static_cast<ref<engine::Platform>>(platform));

		EXPECT_EQ(calls, (Vector<String> { "abc" }));
	}

	TEST_F(SearchField, CommitReportsNothing) {
		text("a");
		text("b");
		key(key::enter);

		EXPECT_EQ(calls.size(), 2uz);
		EXPECT_EQ(search->edit().text(), "ab");
		EXPECT_EQ(search->value(), "ab");
	}

	TEST_F(SearchField, EscapeClearsAndStays) {
		text("ab");

		EXPECT_EQ(key(key::escape).response, EventResponse::eConsumed);
		EXPECT_EQ(calls, (Vector<String> { "ab", "" }));
		EXPECT_EQ(search->edit().text(), "");
		EXPECT_TRUE(search->state().isFocus());
	}

	TEST_F(SearchField, EscapeCancelsACompositionFirst) {
		text("ab");
		router.route(window, ::hg::engine::input::event::TextInputEvent { String { "ka" }, true });
		key(key::escape);

		EXPECT_TRUE(search->edit().composition().empty());
		EXPECT_EQ(search->edit().text(), "ab");
		EXPECT_EQ(calls, (Vector<String> { "ab" }));
	}

	TEST_F(SearchField, SecondEscapeLeaves) {
		text("ab");
		key(key::escape);
		key(key::escape);

		EXPECT_FALSE(search->state().isFocus());
		EXPECT_EQ(calls.size(), 2uz);
	}

	// The text was deleted by hand, so Escape must not bring the committed one back behind the listener
	TEST_F(SearchField, EscapeNeverRestoresACommittedText) {
		text("a");
		key(key::enter);
		key(key::backspace);
		key(key::escape);
		tick(window);

		EXPECT_FALSE(search->state().isFocus());
		EXPECT_EQ(search->edit().text(), "");
		EXPECT_EQ(search->value(), "");
		EXPECT_EQ(calls, (Vector<String> { "a", "" }));
	}

	TEST_F(SearchField, ClearsCommittedText) {
		auto changes = 0u;
		discard = search->onInputChange([&changes](const auto&) {
			++changes;
			return EventResponse::eConsumed;
		});
		text("ab");
		key(key::enter);
		ASSERT_EQ(changes, 1u);
		calls.clear();

		search->clear();
		search->tick();

		EXPECT_EQ(search->edit().text(), "");
		EXPECT_EQ(search->value(), "");
		EXPECT_EQ(valueText()->getText(), "Search");
		EXPECT_EQ(calls, (Vector<String> { "" }));
		EXPECT_EQ(changes, 1u);
	}

	TEST_F(SearchField, ListenerWhichBlursLeavesNoCaret) {
		search->onSearch = [this](StringView) { router.blur(window); };

		text("a");

		EXPECT_FALSE(valueText()->editMarks().has_value());

		router.focus(window, search);
		key(key::backspace);

		EXPECT_EQ(search->edit().text(), "");
		EXPECT_FALSE(valueText()->editMarks().has_value());
	}

	TEST_F(SearchField, ListenerMayDropTheFieldOnClear) {
		auto field = uikit::makeSearchField("Search");
		auto token = make_sptr<u32>(0u);
		const auto watch = wptr<u32> { token };
		auto alive = false;
		field->onSearch = [&field, &watch, &alive, token = std::move(token)](StringView) {
			// Locals, the closure may be gone after the reset
			const auto& watched = watch;
			auto& result = alive;
			field.reset();
			result = not watched.expired();
		};

		field->clear();

		EXPECT_TRUE(alive);
	}

	TEST_F(SearchField, ClearSettlesARejectedText) {
		input->getDataAttributes().update<attr::InputData::limits>(math::vec2_t<String::size_type> { 3uz, 8uz });
		text("a");
		key(key::enter);
		ASSERT_TRUE(input->styleStates() & InteractiveStateFlagBits::eInvalid);

		search->clear();

		EXPECT_FALSE(input->styleStates() & InteractiveStateFlagBits::eInvalid);
	}

	TEST_F(SearchField, DisableReportsTheShownText) {
		text("a");
		calls.clear();

		search->disable();

		EXPECT_EQ(calls, (Vector<String> { "" }));
	}

	TEST_F(SearchField, ReadOnlyReportsTheShownText) {
		text("a");
		calls.clear();

		search->setReadOnly(true);
		search->setReadOnly(false);

		EXPECT_EQ(calls, (Vector<String> { "" }));
	}

	TEST_F(SearchField, EscapeDoesNothingWhileReadOnlyOrDisabled) {
		text("ab");
		key(key::enter);
		calls.clear();

		search->setReadOnly(true);
		key(key::escape);
		EXPECT_EQ(search->edit().text(), "ab");
		EXPECT_EQ(search->value(), "ab");

		search->setReadOnly(false);
		search->disable();
		key(key::escape);
		EXPECT_EQ(search->edit().text(), "ab");
		EXPECT_EQ(search->value(), "ab");
		EXPECT_TRUE(calls.empty());
	}

	TEST_F(SearchField, DisableAndReadOnlyReportNothingWhileEmpty) {
		search->setReadOnly(true);
		search->setReadOnly(false);
		search->disable();

		EXPECT_TRUE(calls.empty());
	}

	TEST_F(SearchField, DisableAndReadOnlyReportNothingForACommittedText) {
		text("ab");
		key(key::enter);
		calls.clear();

		search->setReadOnly(true);
		search->setReadOnly(false);
		search->disable();

		EXPECT_EQ(search->edit().text(), "ab");
		EXPECT_TRUE(calls.empty());
	}

	TEST_F(SearchField, CutReportsOnce) {
		engine::core::Modules modules {};
		CompositionPlatform platform {};
		modules.addRootModule(static_cast<ref<engine::Platform>>(platform));
		text("a");
		key('a', mod::ctrl);
		calls.clear();

		key('x', mod::ctrl);
		modules.removeRootModule(static_cast<ref<engine::Platform>>(platform));

		EXPECT_EQ(calls, (Vector<String> { "" }));
	}

	TEST_F(SearchField, UndoAndRedoReportOnceEach) {
		text("a");
		calls.clear();

		key('z', mod::ctrl);
		key('y', mod::ctrl);

		EXPECT_EQ(calls, (Vector<String> { "", "a" }));
	}

	TEST_F(SearchField, CommittedCompositionReportsOnce) {
		router.route(window, ::hg::engine::input::event::TextInputEvent { String { "ka" }, true });
		EXPECT_TRUE(calls.empty());

		text("ka");

		EXPECT_EQ(calls, (Vector<String> { "ka" }));
	}

	TEST_F(InputText, HighlightFindsTheShownValue) {
		input->setValue("Steel Plate");
		tick(window);

		EXPECT_TRUE(input->highlightValue("steel"));
		EXPECT_EQ(valueText()->highlighted(), "steel");
		EXPECT_FALSE(input->highlightValue("wood"));
		EXPECT_FALSE(input->highlightValue(""));
		EXPECT_TRUE(valueText()->highlighted().empty());
	}

	TEST_F(InputText, PlaceholderIsNoHit) {
		input->setPlaceholder("Name");
		input->setValue("Name");
		tick(window);
		ASSERT_TRUE(input->highlightValue("Name"));

		input->setValue("");
		tick(window);
		ASSERT_EQ(valueText()->getText(), "Name");

		EXPECT_FALSE(input->highlightValue("Name"));
		EXPECT_TRUE(valueText()->highlighted().empty());
	}

	TEST_F(InputText, OpenCompositionIsNoPlaceholder) {
		input->setPlaceholder("Name");
		router.focus(window, input);
		router.route(window, ::hg::engine::input::event::TextInputEvent { String { "ka" }, true });
		tick(window);
		ASSERT_EQ(valueText()->getText(), "ka");

		EXPECT_FALSE(input->highlightValue("Name"));
		EXPECT_TRUE(input->highlightValue("ka"));
		EXPECT_EQ(valueText()->highlighted(), "ka");
	}

	TEST_F(InputText, MissingValueIsNoHit) {
		input->setValue("Steel Plate");
		tick(window);
		ASSERT_TRUE(input->highlightValue("steel"));

		input->onBindingMissing(attr::InputData::value, true);
		tick(window);

		EXPECT_FALSE(input->highlightValue("steel"));
	}

	TEST_F(InputText, MixedIsAHit) {
		input->setMixed(true);
		tick(window);

		EXPECT_TRUE(input->highlightValue("mix"));
		EXPECT_EQ(valueText()->highlighted(), "mix");
	}

	TEST_F(InputText, SteadyHighlightAllocatesNothing) {
		// Longer than the small string buffer
		input->setValue("A steel plate with a name far too long to be stored inline");
		tick(window);
		ASSERT_TRUE(input->highlightValue("steel"));

		const auto before = allocations();
		EXPECT_TRUE(input->highlightValue("steel"));
		EXPECT_TRUE(input->highlightValue("steel"));
		EXPECT_EQ(allocations() - before, 0u);

		#if not defined(HG_ALLOC_GATE)
		GTEST_SKIP() << "allocations are only counted with HELIOGRIM_ALLOC_GATE";
		#endif
	}
}
