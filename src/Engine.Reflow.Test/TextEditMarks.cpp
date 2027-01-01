#include "pch.h"

/**/

import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;

using namespace hg::engine::reflow;
using namespace hg;

namespace hg::test {

	TEST(TextEditMarks, SetAndClear) {

		auto text = make_sptr<uikit::Text>();
		text->setText("hello");

		const auto wrap = text->getStyleAttributes().valueOf<attr::TextStyle::textWrap>();
		const auto ellipse = text->getStyleAttributes().valueOf<attr::TextStyle::textEllipse>();
		const auto grow = text->getLayoutAttributes().valueOf<attr::BoxLayout::widthGrow>();

		ReflowState state {};
		const auto before = text->prefetchSizing(ReflowAxis::eXAxis, state);

		text->setEditMarks(TextEditMarks { .caret = 3uz, .anchor = 1uz });
		ASSERT_TRUE(text->editMarks().has_value());
		EXPECT_EQ(text->editMarks()->caret, 3uz);
		EXPECT_EQ(text->editMarks()->anchor, 1uz);

		const auto after = text->prefetchSizing(ReflowAxis::eXAxis, state);
		EXPECT_EQ(after.sizing.x, before.sizing.x);
		EXPECT_EQ(after.minSizing.x, before.minSizing.x);
		EXPECT_EQ(text->getStyleAttributes().valueOf<attr::TextStyle::textWrap>(), wrap);
		EXPECT_EQ(text->getStyleAttributes().valueOf<attr::TextStyle::textEllipse>(), ellipse);
		EXPECT_EQ(text->getLayoutAttributes().valueOf<attr::BoxLayout::widthGrow>(), grow);

		text->setEditMarks(None);
		EXPECT_FALSE(text->editMarks().has_value());
	}

	TEST(TextEditMarks, EllipsisOnlyWhileUnfocused) {

		auto text = make_sptr<uikit::Text>();
		EXPECT_FALSE(text->ellipsizes());

		text->getStyleAttributes().update<attr::TextStyle::textEllipse>(attr::TextEllipse::end);
		EXPECT_TRUE(text->ellipsizes());

		text->setEditMarks(TextEditMarks { 0, 0 });
		EXPECT_FALSE(text->ellipsizes());

		text->setEditMarks(None);
		EXPECT_TRUE(text->ellipsizes());

		text->getStyleAttributes().update<attr::TextStyle::textEllipse>(attr::TextEllipse::off);
		EXPECT_FALSE(text->ellipsizes());

		text->getStyleAttributes().update<attr::TextStyle::textEllipse>(attr::TextEllipse::front);
		EXPECT_TRUE(text->ellipsizes());
	}

	TEST(TextEditMarks, QueriesWithoutFontAreZero) {

		auto text = make_sptr<uikit::Text>();
		text->setText("hello");

		EXPECT_EQ(text->caretOffset(3uz), 0.F);
		EXPECT_EQ(text->hitIndex(42.F), 0uz);
	}

	TEST(TextEditMarks, StyleAttributesDefaultTransparent) {

		const auto text = make_sptr<uikit::Text>();
		EXPECT_EQ(text->getStyleAttributes().valueOf<attr::TextStyle::caretColor>().a, 0.F);
		EXPECT_EQ(text->getStyleAttributes().valueOf<attr::TextStyle::selectionColor>().a, 0.F);
		EXPECT_EQ(text->getStyleAttributes().valueOf<attr::TextStyle::highlightColor>().a, 0.F);

		const TextStyleAttributes style {};
		EXPECT_EQ(style.valueOf<attr::TextStyle::caretColor>().a, 0.F);
		EXPECT_EQ(style.valueOf<attr::TextStyle::selectionColor>().a, 0.F);
		EXPECT_EQ(style.valueOf<attr::TextStyle::highlightColor>().a, 0.F);
	}

	TEST(TextEditMarks, CaretAndSelectionClipToTextBounds) {

		using span = std::pair<f32, f32>;

		EXPECT_EQ(clipSpanX(-10.F, 20.F, 100.F), (span { 0.F, 20.F }));
		EXPECT_EQ(clipSpanX(90.F, 130.F, 100.F), (span { 90.F, 100.F }));

		const auto outside = clipSpanX(120.F, 121.F, 100.F);
		EXPECT_EQ(outside.first, outside.second);

		EXPECT_EQ(caretSpanX(100.F, 100.F), (span { 99.F, 100.F }));
		EXPECT_EQ(caretSpanX(10.F, 100.F), (span { 10.F, 11.F }));

		EXPECT_EQ(caretSpanX(-0.5F, 100.F), (span { 0.F, 1.F }));

		const auto before = caretSpanX(-5.F, 100.F);
		EXPECT_EQ(before.first, before.second);

		const auto past = caretSpanX(101.F, 100.F);
		EXPECT_EQ(past.first, past.second);
	}

	TEST(TextEditMarks, HighlightSaysWhetherItMatches) {

		auto text = make_sptr<uikit::Text>();
		text->setText("Material");

		EXPECT_TRUE(text->highlight("MAT"));
		EXPECT_EQ(text->highlighted(), "MAT");
		EXPECT_FALSE(text->highlight("xyz"));
		EXPECT_EQ(text->highlighted(), "xyz");
		EXPECT_FALSE(text->highlight(""));
		EXPECT_EQ(text->highlighted(), "");
	}

	TEST(TextEditMarks, SameHighlightDoesNotRepaint) {

		auto text = make_sptr<uikit::Text>();
		text->setText("Material");
		const auto clear = [&text] {
			text->clearLayoutPending();
			text->clearRenderPending();
			text->clearSubtreePending();
		};
		clear();

		text->highlight("mat");
		EXPECT_TRUE(text->state().isRenderPending());
		clear();

		text->highlight("mat");
		EXPECT_FALSE(text->state().isAnyPending());

		text->highlight("ter");
		EXPECT_TRUE(text->state().isRenderPending());
		EXPECT_FALSE(text->state().isLayoutPending());
	}
}
