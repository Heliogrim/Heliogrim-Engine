#include "pch.h"

/**/

#include "TreeFixture.hpp"

import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace ReflowModule;
using namespace hg::engine::reflow;
using namespace hg;

namespace hg::test {
	namespace {
		[[nodiscard]] ReflowUnit absolute(const f32 value_);

		/* A grid of a fixed width without padding, its cells a `columns_`th of it wide */
		[[nodiscard]] sptr<uikit::UniformGridLayout> makeGrid(const f32 width_, const f32 columns_, const f32 gap_);

		/* Twice as wide as high: its height is only known once the width of its cell is */
		class AspectPaint final :
			public uikit::Paint {
		public:
			PrefetchSizing prefetchSizing(const ReflowAxis axis_, ref<const ReflowState> state_) const override {
				auto sizing = Paint::prefetchSizing(axis_, state_);
				if (axis_ == ReflowAxis::eYAxis) {
					sizing.minSizing.y = sizing.sizing.y = getLayoutState().computeSize.x / 2.F;
				}
				return sizing;
			}
		};
	}

	class UniformGridLayout :
		public TreeFixture {
	public:
		/* Below a column, so that the grid keeps the height it asks for */
		void mount(sptr<uikit::UniformGridLayout> grid_) {
			auto column = make_sptr<uikit::VerticalLayout>();
			grid_->setParent(column);
			column->addChild(::hg::move(grid_));
			tick(column);
		}
	};

	TEST_F(UniformGridLayout, AutoCellHeightFollowsTheTallestChild) {
		const auto grid = makeGrid(206.F, 2.F, 6.F);
		const auto aspect = make_sptr<AspectPaint>();
		const auto flat = make_sptr<uikit::Paint>();
		const auto next = make_sptr<uikit::Paint>();
		flat->set<attr::BoxLayout::minHeight>(absolute(12.F));
		for (const sptr<Widget>& child : { sptr<Widget> { aspect }, sptr<Widget> { flat }, sptr<Widget> { next } }) {
			child->setParent(grid);
			grid->addChild(child);
		}

		mount(grid);

		// Cells are (206 - 6) / 2 = 100 wide
		EXPECT_FLOAT_EQ(aspect->getLayoutState().layoutSize.y, 50.F);
		EXPECT_FLOAT_EQ(flat->getLayoutState().layoutSize.y, 50.F);
		EXPECT_FLOAT_EQ(next->getLayoutState().layoutOffset.y, 56.F);
		EXPECT_FLOAT_EQ(grid->getLayoutState().layoutSize.y, 106.F);
	}

	TEST_F(UniformGridLayout, ThirdsStayOnOneLine) {
		for (const auto width : { 201.F, 257.F, 333.F, 376.F }) {
			for (const auto gap : { 0.F, 6.F }) {
				SCOPED_TRACE(std::format("width {} gap {}", width, gap));
				state.reset();

				const auto grid = makeGrid(width, 3.F, gap);
				grid->set<attr::GridCell::cellMinHeight>(absolute(20.F));
				grid->set<attr::GridCell::cellMaxHeight>(absolute(20.F));
				Vector<sptr<uikit::Paint>> cells {};
				for (auto index = 0; index < 3; ++index) {
					cells.emplace_back(make_sptr<uikit::Paint>());
					cells.back()->setParent(grid);
					grid->addChild(cells.back());
				}

				mount(grid);

				EXPECT_EQ(cells[2]->getLayoutState().layoutOffset.y, cells[0]->getLayoutState().layoutOffset.y);
				EXPECT_FLOAT_EQ(grid->getLayoutState().layoutSize.y, 20.F);
			}
		}
	}

	TEST_F(UniformGridLayout, AbsoluteCellHeightIsKept) {
		const auto grid = makeGrid(206.F, 2.F, 6.F);
		grid->set<attr::GridCell::cellMinHeight>(absolute(20.F));
		grid->set<attr::GridCell::cellMaxHeight>(absolute(20.F));
		const auto aspect = make_sptr<AspectPaint>();
		aspect->setParent(grid);
		grid->addChild(aspect);

		mount(grid);

		EXPECT_FLOAT_EQ(aspect->getLayoutState().layoutSize.y, 20.F);
		EXPECT_FLOAT_EQ(grid->getLayoutState().layoutSize.y, 20.F);
	}
}

/**/

namespace hg::test {
	namespace {
		[[nodiscard]] ReflowUnit absolute(const f32 value_) {
			return { ReflowUnitType::eAbsolute, value_ };
		}

		[[nodiscard]] sptr<uikit::UniformGridLayout> makeGrid(const f32 width_, const f32 columns_, const f32 gap_) {
			auto grid = make_sptr<uikit::UniformGridLayout>();
			grid->set<attr::BoxLayout::minWidth>(absolute(width_));
			grid->set<attr::BoxLayout::maxWidth>(absolute(width_));
			grid->set<attr::BoxLayout::padding>(Padding { 0.F });
			grid->set<attr::FlexLayout::colGap>(gap_);
			grid->set<attr::FlexLayout::rowGap>(gap_);
			grid->set<attr::GridCell::cellMinWidth>({ ReflowUnitType::eRelative, 1.F / columns_ });
			grid->set<attr::GridCell::cellMaxWidth>({ ReflowUnitType::eRelative, 1.F / columns_ });
			return grid;
		}
	}
}
