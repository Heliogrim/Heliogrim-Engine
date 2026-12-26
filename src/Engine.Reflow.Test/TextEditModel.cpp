#include "pch.h"

/**/

import Engine.Common;
import Engine.Input;
import Engine.Reflow;

using namespace hg::engine::reflow;
using namespace hg;

namespace key = hg::engine::input::key;
namespace mod = hg::engine::input::mod;

namespace hg::test {
	static TextEditModel modelOf(const StringView text_) {
		auto model = TextEditModel {};
		model.reset(text_);
		return model;
	}

	static TextEditKeyAction press(ref<TextEditModel> model_, const u32 key_, const u32 modifier_ = 0u) {
		return applyTextEditKey(model_, KeyboardEvent { key_, true, modifier_ });
	}

	TEST(TextEditModel, InsertReplacesSelection) {
		auto model = modelOf("hello");
		model.setCaret(1uz, false);
		model.setCaret(4uz, true);
		EXPECT_EQ(model.selectedText(), "ell");

		EXPECT_TRUE(model.insert("EY"));
		EXPECT_EQ(model.text(), "hEYo");
		EXPECT_EQ(model.marks().caret, 3uz);
		EXPECT_FALSE(model.hasSelection());
	}

	TEST(TextEditModel, MovesStepWholeCodePoints) {
		auto model = modelOf("a\xC3\xA4" "b");
		model.setCaret(2uz, false);
		EXPECT_EQ(model.marks().caret, 1uz);

		model.move(TextEditMove::eCharRight, false);
		EXPECT_EQ(model.marks().caret, 3uz);
		model.move(TextEditMove::eCharLeft, false);
		EXPECT_EQ(model.marks().caret, 1uz);

		model.setCaret(3uz, false);
		EXPECT_TRUE(model.erase(TextEditMove::eCharLeft));
		EXPECT_EQ(model.text(), "ab");
	}

	TEST(TextEditModel, CharMoveCollapsesSelectionToItsEdge) {
		auto model = modelOf("hello");
		model.selectAll();
		model.move(TextEditMove::eCharLeft, false);
		EXPECT_EQ(model.marks().caret, 0uz);
		EXPECT_FALSE(model.hasSelection());
	}

	TEST(TextEditModel, CharMoveRightCollapsesSelectionToRightEdge) {
		auto model = modelOf("hello");
		model.setCaret(4uz, false);
		model.setCaret(1uz, true);
		model.move(TextEditMove::eCharRight, false);
		EXPECT_EQ(model.marks().caret, 4uz);
		EXPECT_FALSE(model.hasSelection());
	}

	TEST(TextEditKey, CtrlShiftOnNonUndoKeyIsUnhandled) {
		auto model = modelOf("ab");

		EXPECT_EQ(press(model, 'y', mod::ctrl | mod::shift), TextEditKeyAction::eUnhandled);
		EXPECT_EQ(model.text(), "ab");
	}

	TEST(TextEditModel, WordMovesStopAtWordEdges) {
		auto model = modelOf("foo bar.baz");

		for (const auto expected : { 8uz, 4uz, 0uz }) {
			model.move(TextEditMove::eWordLeft, false);
			EXPECT_EQ(model.marks().caret, expected);
		}

		model.move(TextEditMove::eWordRight, false);
		EXPECT_EQ(model.marks().caret, 3uz);
	}

	TEST(TextEditModel, WordMovesStepOverMultiByteText) {
		auto model = modelOf("a \xC3\xA4.b");

		for (const auto expected : { 5uz, 2uz, 0uz }) {
			model.move(TextEditMove::eWordLeft, false);
			EXPECT_EQ(model.marks().caret, expected);
		}

		for (const auto expected : { 1uz, 4uz, 6uz }) {
			model.move(TextEditMove::eWordRight, false);
			EXPECT_EQ(model.marks().caret, expected);
		}
	}

	TEST(TextEditModel, InsertResnapsCaretWhenBytesMerge) {
		auto model = modelOf("A\x82\xAC");
		model.setCaret(1uz, false);

		EXPECT_TRUE(model.insert("\xE2"));
		EXPECT_EQ(model.text(), "A\xE2\x82\xAC");
		EXPECT_EQ(model.marks().caret, 1uz);
	}

	TEST(TextEditModel, LineStartEndAndExtend) {
		auto model = modelOf("hello");
		model.move(TextEditMove::eLineStart, false);
		model.move(TextEditMove::eLineEnd, true);
		EXPECT_EQ(model.selectedText(), "hello");
	}

	TEST(TextEditModel, FilterDropsRejectedCodePoints) {
		auto model = TextEditModel {};
		model.setFilter(
			[](const u32 codePoint_) {
				return codePoint_ >= '0' && codePoint_ <= '9';
			}
		);

		EXPECT_TRUE(model.insert("1a2"));
		EXPECT_EQ(model.text(), "12");

		model.selectAll();
		EXPECT_FALSE(model.insert("a"));
		EXPECT_EQ(model.selectedText(), "12");
	}

	TEST(TextEditModel, MaxCodePointsTruncatesInsert) {
		auto model = TextEditModel {};
		model.setMaxCodePoints(3uz);

		EXPECT_TRUE(model.insert("a\xC3\xA4" "bc"));
		EXPECT_EQ(model.text(), "a\xC3\xA4" "b");
		EXPECT_FALSE(model.insert("d"));

		model.selectAll();
		EXPECT_TRUE(model.insert("wxyz"));
		EXPECT_EQ(model.text(), "wxy");
	}

	TEST(TextEditModel, MaxCodePointsZeroRejectsEveryInsert) {
		auto model = TextEditModel {};
		model.setMaxCodePoints(0uz);

		EXPECT_FALSE(model.insert("a"));
		EXPECT_EQ(model.text(), "");
		EXPECT_FALSE(model.undo());
	}

	TEST(TextEditModel, UndoRestoresTextAndCaret) {
		auto model = modelOf("ab");
		EXPECT_TRUE(model.insert("cd"));
		EXPECT_TRUE(model.erase(TextEditMove::eCharLeft));

		EXPECT_TRUE(model.undo());
		EXPECT_TRUE(model.undo());
		EXPECT_EQ(model.text(), "ab");
		EXPECT_EQ(model.marks().caret, 2uz);
		EXPECT_FALSE(model.undo());

		EXPECT_TRUE(model.redo());
		EXPECT_TRUE(model.redo());
		EXPECT_EQ(model.text(), "abc");
		EXPECT_EQ(model.marks().caret, 3uz);
		EXPECT_FALSE(model.redo());
	}

	TEST(TextEditModel, ForgetHistoryLeavesNothingToUndo) {
		auto model = modelOf("ab");
		EXPECT_TRUE(model.insert("cd"));
		model.forgetHistory();

		EXPECT_FALSE(model.undo());
		EXPECT_EQ(model.text(), "abcd");
		EXPECT_EQ(model.marks().caret, 4uz);
	}

	TEST(TextEditModel, UndoIsCappedAt64Steps) {
		auto model = TextEditModel {};
		for (auto i = 0; i < 70; ++i) {
			EXPECT_TRUE(model.insert("ab"));
		}

		auto steps = 0;
		while (model.undo()) {
			++steps;
		}

		EXPECT_EQ(steps, 64);
		// The six oldest inserts were evicted, so their text stays
		EXPECT_EQ(model.text(), "abababababab");
	}

	TEST(TextEditModel, TypingRunIsOneUndoStep) {
		auto model = TextEditModel {};
		model.insert("a");
		model.insert("b");
		model.insert("c");
		EXPECT_TRUE(model.undo());
		EXPECT_EQ(model.text(), "");

		model.insert("a");
		model.insert("b");
		model.move(TextEditMove::eLineEnd, false);
		model.insert("c");
		EXPECT_TRUE(model.undo());
		EXPECT_EQ(model.text(), "ab");
	}

	TEST(TextEditModel, CompositionShowsAtCaretWithoutCommitting) {
		auto model = modelOf("abc");
		model.setCaret(2uz, false);
		model.setComposition("xy");

		EXPECT_EQ(model.composition(), "xy");
		EXPECT_EQ(model.displayText(), "abxyc");
		EXPECT_EQ(model.text(), "abc");
	}

	TEST(TextEditKey, ArrowsMoveAndShiftExtends) {
		auto model = modelOf("foo bar");

		EXPECT_EQ(press(model, key::left), TextEditKeyAction::eMoved);
		EXPECT_EQ(model.marks().caret, 6uz);
		EXPECT_EQ(press(model, key::right), TextEditKeyAction::eMoved);
		EXPECT_EQ(model.marks().caret, 7uz);
		EXPECT_EQ(press(model, key::home), TextEditKeyAction::eMoved);
		EXPECT_EQ(model.marks().caret, 0uz);
		EXPECT_EQ(press(model, key::end), TextEditKeyAction::eMoved);
		EXPECT_EQ(model.marks().caret, 7uz);

		EXPECT_EQ(press(model, key::left, mod::ctrl), TextEditKeyAction::eMoved);
		EXPECT_EQ(model.marks().caret, 4uz);
		EXPECT_EQ(press(model, key::left, mod::shift), TextEditKeyAction::eMoved);
		EXPECT_EQ(model.marks().caret, 3uz);
		EXPECT_EQ(model.marks().anchor, 4uz);
	}

	TEST(TextEditKey, BackspaceAndDeleteErase) {
		auto model = modelOf("foo bar");

		EXPECT_EQ(press(model, key::del), TextEditKeyAction::eSwallowed);
		EXPECT_EQ(press(model, key::backspace), TextEditKeyAction::eEdited);
		EXPECT_EQ(model.text(), "foo ba");
		EXPECT_EQ(press(model, key::home), TextEditKeyAction::eMoved);
		EXPECT_EQ(press(model, key::del, mod::ctrl), TextEditKeyAction::eEdited);
		EXPECT_EQ(model.text(), " ba");
	}

	TEST(TextEditKey, ClipboardChordsReportActions) {
		auto model = modelOf("ab");

		EXPECT_EQ(press(model, key::c, mod::ctrl), TextEditKeyAction::eCopy);
		EXPECT_EQ(press(model, key::x, mod::ctrl), TextEditKeyAction::eCut);
		EXPECT_EQ(press(model, key::v, mod::ctrl), TextEditKeyAction::ePaste);
		EXPECT_EQ(press(model, key::a, mod::ctrl), TextEditKeyAction::eMoved);
		EXPECT_EQ(model.selectedText(), "ab");

		model.insert("z");
		EXPECT_EQ(press(model, key::z, mod::ctrl), TextEditKeyAction::eEdited);
		EXPECT_EQ(model.text(), "ab");
		EXPECT_EQ(press(model, key::y, mod::ctrl), TextEditKeyAction::eEdited);
		EXPECT_EQ(model.text(), "z");
		EXPECT_EQ(press(model, key::z, mod::ctrl), TextEditKeyAction::eEdited);
		// SDL reports the shifted letter in upper case
		EXPECT_EQ(press(model, 'Z', mod::ctrl | mod::shift), TextEditKeyAction::eEdited);
		EXPECT_EQ(model.text(), "z");
	}

	TEST(TextEditKey, EnterCommitsEscapeCancels) {
		auto model = modelOf("ab");

		EXPECT_EQ(press(model, key::enter), TextEditKeyAction::eCommit);
		EXPECT_EQ(press(model, key::kpEnter), TextEditKeyAction::eCommit);
		EXPECT_EQ(press(model, key::escape), TextEditKeyAction::eCancel);
	}

	TEST(TextEditKey, PrintableKeyIsSwallowedNotTyped) {
		auto model = modelOf("ab");

		EXPECT_EQ(press(model, key::a), TextEditKeyAction::eSwallowed);
		EXPECT_EQ(press(model, key::space), TextEditKeyAction::eSwallowed);
		for (const auto keypad : {
				key::kpDivide, key::kpMultiply, key::kpMinus, key::kpPlus, key::kp1, key::kp9, key::kp0, key::kpPeriod,
				key::kpEquals
			}) {
			EXPECT_EQ(press(model, keypad, mod::num), TextEditKeyAction::eSwallowed);
		}
		EXPECT_EQ(model.text(), "ab");
	}

	TEST(TextEditKey, KeypadWithoutNumLockSwallowsOnlyTheOperators) {
		auto model = modelOf("ab");

		for (const auto keypad : { key::kp1, key::kp9, key::kp0, key::kpPeriod }) {
			EXPECT_EQ(press(model, keypad), TextEditKeyAction::eUnhandled);
		}
		for (const auto keypad : { key::kpDivide, key::kpMultiply, key::kpMinus, key::kpPlus, key::kpEquals }) {
			EXPECT_EQ(press(model, keypad), TextEditKeyAction::eSwallowed);
		}
	}

	TEST(TextEditKey, NonEditingChordsAreUnhandled) {
		auto model = modelOf("ab");

		EXPECT_EQ(press(model, key::s, mod::ctrl), TextEditKeyAction::eUnhandled);
		EXPECT_EQ(press(model, key::f6), TextEditKeyAction::eUnhandled);
		EXPECT_EQ(press(model, key::tab), TextEditKeyAction::eUnhandled);
		EXPECT_EQ(press(model, key::up), TextEditKeyAction::eUnhandled);
		EXPECT_EQ(press(model, key::down), TextEditKeyAction::eUnhandled);
		EXPECT_EQ(press(model, 'q', mod::ctrl | mod::alt), TextEditKeyAction::eUnhandled);
		EXPECT_EQ(applyTextEditKey(model, KeyboardEvent { key::backspace, false, 0u }), TextEditKeyAction::eUnhandled);
		EXPECT_EQ(model.text(), "ab");
	}
}
