#include "pch.h"

/**/

#include <Engine.Reflow.Uikit/Atom/Layout/VerticalLayout.hpp>
#include <Engine.Reflow.Uikit/Molecule/Layout/OverflowRow.hpp>

#include "RouterFixture.hpp"
#include "TestWindowManager.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg;
using namespace hg::engine::reflow;
using namespace ReflowModule;

namespace hg::test {
	namespace keys = ::hg::engine::input::key;

	/* Items 50 wide, "more" 54, gap 4, trailing 40 */
	class OverflowRow :
		public RouterFixture {
	public:
		Vector<sptr<Leaf>> items;
		sptr<Leaf> more;
		string moreText;
		sptr<Leaf> trailing;
		sptr<uikit::OverflowRow> row;
		sptr<uikit::VerticalLayout> column;
		Vector<std::pair<u32, bool>> reports;

	public:
		void SetUp() override {
			RouterFixture::SetUp();
			TestWindowManager::install(window);
		}

		void TearDown() override {
			TestWindowManager::uninstall(window);
			RouterFixture::TearDown();
		}

		void build(const u32 count_) {
			more = make_sptr<Leaf>("more", &log);
			more->focusable = true;
			size(more, 54.F);
			trailing = make_sptr<Leaf>("trailing", &log);
			size(trailing, 40.F);
			row = uikit::makeOverflowRow(more, trailing);
			row->onOverflow = [this](const u32 hidden_, const bool current_) {
				reports.emplace_back(hidden_, current_);
				moreText = std::format("+{} \u25BE", hidden_);
			};

			Vector<sptr<Widget>> added {};
			for (u32 i = 0u; i < count_; ++i) {
				items.emplace_back(make_sptr<Leaf>(std::format("item{}", i), &log));
				size(items.back(), 50.F);
				added.emplace_back(items.back());
			}
			row->setItems(added);
		}

		// The test engine lays the window out at 320 x 240, so the column bounds the row
		void bound(const float width_) {
			column->set<attr::BoxLayout::minWidth>({ ReflowUnitType::eAbsolute, width_ });
			column->set<attr::BoxLayout::maxWidth>({ ReflowUnitType::eAbsolute, width_ });
			column->markLayoutPending();
		}

		void resize(const float width_) {
			bound(width_);
			tick(window);
		}

		void show(const float width_) {
			column = make_sptr<uikit::VerticalLayout>();
			column->addChild(row);
			bound(width_);
			mount(column);
		}

		[[nodiscard]] static float left(ref<const sptr<Widget>> widget_) {
			return widget_->getLayoutState().layoutOffset.x;
		}

		[[nodiscard]] static float width(ref<const sptr<Widget>> widget_) {
			return widget_->getLayoutState().layoutSize.x;
		}
	};

	TEST_F(OverflowRow, AllFit) {
		build(3u);
		show(202.F);

		EXPECT_EQ(row->hiddenCount(), 0u);
		EXPECT_TRUE(reports.empty());
		EXPECT_FALSE(more->state().isVisible());
		EXPECT_EQ(width(more), 0.F);
		EXPECT_EQ(width(items[2]), 50.F);
		EXPECT_EQ(left(trailing), 162.F);
	}

	TEST_F(OverflowRow, FoldsWhatDoesNotFit) {
		build(3u);
		show(201.F);

		EXPECT_EQ(row->hiddenCount(), 2u);
		EXPECT_EQ(width(items[0]), 50.F);
		EXPECT_FALSE(items[1]->state().isVisible());
		EXPECT_FALSE(items[2]->state().isVisible());
		EXPECT_EQ(width(items[2]), 0.F);
		EXPECT_EQ(left(more), 54.F);
		EXPECT_EQ(left(trailing), 112.F);
	}

	TEST_F(OverflowRow, CountIsRightInTheSameFrame) {
		build(3u);
		show(202.F);

		resize(201.F);
		ASSERT_EQ(reports.size(), 1uz);
		EXPECT_EQ(reports[0], (std::pair { 2u, false }));
		EXPECT_EQ(moreText, string { "+2 \u25BE" });
		EXPECT_EQ(width(more), 54.F);
		EXPECT_FALSE(window->state().isLayoutPending());
		EXPECT_FALSE(row->state().isLayoutPending());

		tick(window);
		EXPECT_EQ(reports.size(), 1uz);
		EXPECT_FALSE(row->state().isLayoutPending());
	}

	TEST_F(OverflowRow, FirstItemShrinks) {
		build(3u);
		size(items[0], 200.F);
		show(160.F);

		EXPECT_EQ(row->hiddenCount(), 2u);
		EXPECT_EQ(width(items[0]), 58.F);
		EXPECT_EQ(width(more), 54.F);
		EXPECT_EQ(width(trailing), 40.F);
		EXPECT_EQ(left(trailing) + width(trailing), 160.F);
	}

	TEST_F(OverflowRow, CurrentItemHidden) {
		build(3u);
		show(201.F);
		reports.clear();
		const auto moreAt = left(more);
		const auto trailingAt = left(trailing);

		row->setCurrent(SomeVal<u32>(2u));
		tick(window);
		row->setCurrent(SomeVal<u32>(0u));
		tick(window);

		EXPECT_EQ(reports, (Vector<std::pair<u32, bool>> { { 2u, true }, { 2u, false } }));
		EXPECT_EQ(left(more), moreAt);
		EXPECT_EQ(left(trailing), trailingAt);
		EXPECT_EQ(width(items[0]), 50.F);
	}

	TEST_F(OverflowRow, HiddenItemsAreSkipped) {
		build(3u);
		items[0]->focusable = true;
		items[1]->focusable = true;
		items[2]->focusable = true;
		trailing->focusable = true;
		show(201.F);

		items[0]->focus();
		key(keys::tab);
		EXPECT_TRUE(more->state().isFocus());
		key(keys::tab);
		EXPECT_TRUE(trailing->state().isFocus());

		log.clear();
		mouse(static_cast<s32>(left(items[2])), 0, true);
		EXPECT_EQ(std::ranges::count(log, string { "down:item2" }), 0);
	}

	TEST_F(OverflowRow, LostFocusGoesToMore) {
		build(3u);
		items[2]->focusable = true;
		show(202.F);
		items[2]->focus();

		resize(201.F);
		tick(window);
		EXPECT_TRUE(more->state().isFocus());
	}

	TEST_F(OverflowRow, LostFocusOfMoreGoesToTheFirstItem) {
		build(3u);
		items[0]->focusable = true;
		show(201.F);
		more->focus();

		resize(202.F);
		tick(window);
		EXPECT_TRUE(items[0]->state().isFocus());
	}

	TEST_F(OverflowRow, FoldedItemDoesNotRaiseTheRow) {
		build(3u);
		items[2]->set<attr::BoxLayout::minHeight>({ .type = ReflowUnitType::eAbsolute, .value = 200.F });
		items[2]->set<attr::BoxLayout::maxHeight>({ .type = ReflowUnitType::eAbsolute, .value = 200.F });
		show(201.F);

		EXPECT_EQ(row->getLayoutState().layoutSize.y, 54.F);
	}

	TEST_F(OverflowRow, LongSecondItemFolds) {
		build(2u);
		size(items[1], 500.F);
		show(300.F);

		EXPECT_EQ(row->hiddenCount(), 1u);
		EXPECT_EQ(width(items[0]), 50.F);
		EXPECT_EQ(left(more), 54.F);
	}

	TEST_F(OverflowRow, OnlyItemShrinks) {
		build(1u);
		size(items[0], 200.F);
		show(160.F);

		EXPECT_EQ(width(items[0]), 116.F);
		EXPECT_EQ(left(trailing), 120.F);
		EXPECT_FALSE(more->state().isVisible());
		EXPECT_TRUE(reports.empty());
	}

	TEST_F(OverflowRow, SettledRowDoesNotTick) {
		build(3u);
		show(201.F);
		tick(window);

		EXPECT_FALSE(row->shouldTick());
	}

	TEST_F(OverflowRow, UnfoldsAndFoldsAgain) {
		build(3u);
		show(201.F);

		resize(202.F);
		EXPECT_EQ(row->hiddenCount(), 0u);
		EXPECT_FALSE(more->state().isVisible());
		EXPECT_TRUE(items[2]->state().isVisible());
		EXPECT_EQ(width(items[2]), 50.F);
		EXPECT_EQ(left(trailing), 162.F);

		resize(201.F);
		EXPECT_EQ(row->hiddenCount(), 2u);
		EXPECT_TRUE(more->state().isVisible());
		EXPECT_FALSE(items[2]->state().isVisible());
		EXPECT_EQ(width(items[2]), 0.F);
		EXPECT_EQ(left(trailing), 112.F);
	}

	TEST_F(OverflowRow, FewerItemsAfterFolding) {
		build(3u);
		show(201.F);

		row->setItems({ items[2] });
		tick(window);

		EXPECT_EQ(row->hiddenCount(), 0u);
		EXPECT_EQ(reports.back(), (std::pair { 0u, false }));
		EXPECT_TRUE(items[1]->state().isVisible());
		EXPECT_TRUE(items[2]->state().isVisible());
		EXPECT_EQ(width(items[2]), 50.F);
		EXPECT_FALSE(more->state().isVisible());
		EXPECT_EQ(left(trailing), 54.F);
	}

	TEST_F(OverflowRow, NoItemsAfterFolding) {
		build(3u);
		show(201.F);
		more->focus();

		row->setItems({});
		tick(window);
		tick(window);

		EXPECT_EQ(row->hiddenCount(), 0u);
		EXPECT_EQ(reports.back(), (std::pair { 0u, false }));
		EXPECT_FALSE(more->state().isVisible());
		EXPECT_EQ(left(trailing), 0.F);
		EXPECT_FALSE(more->state().isFocus());
	}
}
