#include "pch.h"

/**/

#include "RouterFixture.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

namespace hg::test {
	using namespace engine::reflow;
	using ReflowModule::RouterFixture;

	/**
	 * A box of 100 px holding ten rows of 20 px, the sixth of them focusable.
	 */
	class VScrollBox :
		public RouterFixture {
	public:
		sptr<uikit::VScrollBox> box;
		Vector<sptr<Leaf>> rows;

	public:
		void SetUp() override {
			RouterFixture::SetUp();

			box = make_sptr<uikit::VScrollBox>();
			size(box, 100.F);
			// Keeps the rows at multiples of their height
			box->set<attr::FlexLayout::rowGap>(0.F);
			for (u32 idx = 0u; idx < 10u; ++idx) {
				rows.emplace_back(make_sptr<Leaf>("row", &log));
				size(rows.back(), 20.F);
				box->addChild(rows.back());
			}
			rows[5]->focusable = true;
			mount(box);
		}

		void scrollBy(const float pixels_) {
			const auto delta = math::vec2 { 0.F, -pixels_ / 32.F };
			router.route(window, engine::input::event::MouseWheelEvent { math::ivec2 { 5, 5 }, delta });
			tick(window);
		}

		void keepRows(const size_t count_) {
			while (box->children()->size() > count_) {
				box->removeChild(rows[box->children()->size() - 1uz]);
			}
			tick(window);
		}

		void restoreRows() {
			for (auto idx = box->children()->size(); idx < rows.size(); ++idx) {
				box->addChild(rows[idx]);
			}
			tick(window);
		}

		// Top of the row below the top of the box
		[[nodiscard]] float topOf(const size_t row_) const {
			return rows[row_]->getLayoutState().layoutOffset.y - box->getLayoutState().layoutOffset.y;
		}

		void scrollTo(const size_t row_) {
			box->scrollTo(rows[row_]->getLayoutState().layoutOffset, rows[row_]->getLayoutState().layoutSize);
			tick(window);
		}
	};

	TEST_F(VScrollBox, EmptyRowTakesNoGap) {
		keepRows(3uz);
		// three rows and two gaps fill the box
		box->set<attr::FlexLayout::rowGap>(20.F);
		box->addChild(make_sptr<uikit::BoxLayout>());
		tick(window);

		scrollBy(40.F);
		EXPECT_EQ(topOf(0), 0.F);
	}

	TEST_F(VScrollBox, ContentAboveStaysWhenRowsBelowChange) {
		scrollBy(40.F);
		ASSERT_EQ(topOf(5), 60.F);

		keepRows(7uz);
		EXPECT_EQ(topOf(5), 60.F);
		restoreRows();
		EXPECT_EQ(topOf(5), 60.F);
		EXPECT_FLOAT_EQ(box->getScrollValue(), 0.4F);

		// A box without height must not lose the distance, even with less content than it
		size(box, 0.F);
		keepRows(1uz);
		restoreRows();
		size(box, 100.F);
		tick(window);
		EXPECT_EQ(topOf(5), 60.F);
	}

	TEST_F(VScrollBox, ClampsWithoutFocusInside) {
		scrollBy(100.F);
		ASSERT_EQ(topOf(0), -100.F);

		keepRows(7uz);
		EXPECT_EQ(topOf(0), -40.F);
		EXPECT_EQ(box->getScrollValue(), 1.F);
		restoreRows();
		EXPECT_EQ(topOf(0), -40.F);

		keepRows(2uz);
		EXPECT_EQ(topOf(0), 0.F);
		EXPECT_EQ(box->getScrollValue(), 0.F);
	}

	TEST_F(VScrollBox, FocusInsideKeepsTheDistancePastTheEnd) {
		router.focus(window, rows[5]);
		scrollBy(100.F);

		keepRows(7uz);
		EXPECT_EQ(topOf(5), 0.F);
		EXPECT_EQ(box->getScrollValue(), 1.F);
		EXPECT_TRUE(rows[5]->state().isFocus());
	}

	TEST_F(VScrollBox, NextScrollRemovesTheEmptySpace) {
		router.focus(window, rows[5]);

		// Onwards
		scrollBy(100.F);
		keepRows(7uz);
		ASSERT_EQ(topOf(0), -100.F);
		scrollBy(10.F);
		EXPECT_EQ(topOf(0), -40.F);

		// Backwards
		restoreRows();
		scrollBy(100.F);
		keepRows(7uz);
		ASSERT_EQ(topOf(0), -100.F);
		scrollBy(-10.F);
		EXPECT_EQ(topOf(0), -30.F);

		// Nothing left to scroll
		restoreRows();
		scrollBy(100.F);
		size(box, 200.F);
		tick(window);
		ASSERT_EQ(topOf(0), -100.F);
		scrollBy(10.F);
		EXPECT_EQ(topOf(0), 0.F);
	}

	TEST_F(VScrollBox, ScrollToWorksInTheKeptEmptySpace) {
		router.focus(window, rows[5]);
		scrollBy(100.F);
		size(box, 200.F);
		tick(window);
		ASSERT_EQ(topOf(0), -100.F);

		scrollTo(2);
		EXPECT_EQ(topOf(0), 0.F);
	}

	TEST_F(VScrollBox, ScrollToShowsTheChild) {
		// Visible from 4 to 92, content of 212
		box->set<attr::BoxLayout::padding>({ 0.F, 4.F, 0.F, 8.F });
		tick(window);

		// Partly hidden below
		scrollTo(4);
		EXPECT_EQ(topOf(4), 72.F);

		// Fully below
		scrollTo(9);
		EXPECT_EQ(topOf(9), 72.F);
		EXPECT_EQ(box->getScrollValue(), 1.F);

		// Above
		scrollTo(0);
		EXPECT_EQ(topOf(0), 4.F);

		// Taller than the visible area, its top stays inside
		size(rows[3], 120.F);
		tick(window);
		scrollTo(3);
		EXPECT_EQ(topOf(3), 4.F);

		keepRows(2uz);
		scrollTo(1);
		EXPECT_EQ(topOf(0), 4.F);
		EXPECT_EQ(box->getScrollValue(), 0.F);
	}
}
