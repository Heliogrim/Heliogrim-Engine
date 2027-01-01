#include "pch.h"

/**/

#include <Engine.Reflow.Uikit/Molecule/Layout/FilterColumn.hpp>
#include <Engine.Reflow.Uikit/Molecule/Layout/VScrollBox.hpp>

#include "RouterFixture.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg;
using namespace hg::engine::reflow;
using namespace ReflowModule;

namespace hg::test {
	/**
	 * A column of three rows of 20 px with a gap of 4 px, inside a plain column.
	 */
	class FilterColumn :
		public RouterFixture {
	public:
		sptr<uikit::FilterColumn> column;
		Vector<sptr<Leaf>> rows;

	public:
		void SetUp() override {
			RouterFixture::SetUp();

			column = make_sptr<uikit::FilterColumn>();
			column->set<attr::FlexLayout::rowGap>(4.F);
			for (const auto* name : { "first", "second", "third" }) {
				rows.emplace_back(make_sptr<Leaf>(name, &log));
				size(rows.back(), 20.F);
				// A hidden child must not grow, and a probe does by default
				rows.back()->set<attr::BoxLayout::heightGrow>(0.F);
				rows.back()->focusable = true;
				column->addChild(rows.back());
			}

			auto root = make_sptr<uikit::VerticalLayout>();
			root->addChild(column);
			mount(root);
		}

		void setShown(const size_t row_, const bool shown_) {
			column->setShown(rows[row_], shown_);
			tick(window);
		}

		// Height the column asks for
		[[nodiscard]] float height() const {
			return column->getLayoutState().prefetchSize.y;
		}

		// Top of the row below the top of the column
		[[nodiscard]] float topOf(const size_t row_) const {
			return rows[row_]->getLayoutState().layoutOffset.y - column->getLayoutState().layoutOffset.y;
		}

		[[nodiscard]] Vector<math::fvec4> rects() const {
			Vector<math::fvec4> result {};
			for (const auto& row : rows) {
				const auto& state = row->getLayoutState();
				result.emplace_back(state.layoutOffset.x, state.layoutOffset.y, state.layoutSize.x, state.layoutSize.y);
			}
			return result;
		}
	};

	TEST_F(FilterColumn, HiddenChildTakesNoSpaceAndNoGap) {
		ASSERT_EQ(height(), 68.F);

		setShown(1uz, false);

		EXPECT_EQ(height(), 44.F);
		EXPECT_EQ(topOf(2uz), 24.F);
		EXPECT_EQ(rows[1]->getLayoutState().layoutSize.y, 0.F);
	}

	TEST_F(FilterColumn, AllHiddenHasNoSize) {
		for (auto idx = 0uz; idx < rows.size(); ++idx) {
			setShown(idx, false);
		}

		EXPECT_EQ(height(), 0.F);
		EXPECT_EQ(column->getLayoutState().prefetchSize.x, 0.F);
	}

	TEST_F(FilterColumn, WidestHiddenDoesNotWiden) {
		rows[1]->set<attr::BoxLayout::maxWidth>(ReflowUnit { ReflowUnitType::eAbsolute, 50.F });
		rows[1]->set<attr::BoxLayout::minWidth>(ReflowUnit { ReflowUnitType::eAbsolute, 50.F });
		tick(window);
		ASSERT_EQ(column->getLayoutState().prefetchSize.x, 50.F);

		setShown(1uz, false);

		EXPECT_EQ(column->getLayoutState().prefetchSize.x, 20.F);
	}

	TEST_F(FilterColumn, ShownAgainHasItsOldPlace) {
		const auto before = rects();

		setShown(1uz, false);
		ASSERT_NE(rects(), before);
		setShown(1uz, true);

		EXPECT_EQ(rects(), before);
	}

	TEST_F(FilterColumn, SteadyLayoutStaysSettled) {
		setShown(1uz, false);
		tick(window);

		EXPECT_EQ(height(), 44.F);
		EXPECT_FALSE(window->state().isLayoutPending());
		EXPECT_FALSE(column->state().isLayoutPending());

		// Nothing changed, so nothing gets marked
		column->setShown(rows[1], false);
		EXPECT_FALSE(column->state().isLayoutPending());
	}

	TEST_F(FilterColumn, HiddenIsSkippedByTabAndHit) {
		const auto press = [this] {
			log.clear();
			mouse(5, 30, true);
			mouse(5, 30, false);
			return filtered("down:");
		};
		ASSERT_EQ(press(), (Vector<string> { "down:second" }));

		setShown(1uz, false);
		EXPECT_EQ(press(), (Vector<string> { "down:third" }));

		router.focus(window, rows[0]);
		key(engine::input::key::tab);
		EXPECT_TRUE(rows[2]->state().isFocus());
	}

	TEST_F(FilterColumn, ScrollRangeFollows) {
		auto box = make_sptr<uikit::VScrollBox>();
		size(box, 100.F);
		for (auto idx = rows.size(); idx < 10uz; ++idx) {
			rows.emplace_back(make_sptr<Leaf>("row", &log));
			size(rows.back(), 20.F);
			rows.back()->set<attr::BoxLayout::heightGrow>(0.F);
			column->addChild(rows.back());
		}
		box->addChild(column);
		mount(box);
		router.route(
			window,
			engine::input::event::MouseWheelEvent { math::ivec2 { 5, 5 }, math::vec2 { 0.F, -100.F } }
		);
		tick(window);
		ASSERT_EQ(box->getScrollValue(), 1.F);

		for (auto idx = 0uz; idx < 8uz; ++idx) {
			column->setShown(rows[idx], false);
		}
		tick(window);

		EXPECT_EQ(box->getScrollValue(), 0.F);
		EXPECT_EQ(rows[8]->getLayoutState().layoutOffset.y, box->getLayoutState().layoutOffset.y);
	}
}
