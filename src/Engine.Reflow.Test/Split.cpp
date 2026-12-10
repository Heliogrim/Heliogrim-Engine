#include "pch.h"

/**/

#include "RouterFixture.hpp"

import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;

using namespace hg::engine::reflow;
using namespace hg::engine::reflow::uikit;
using namespace hg;

namespace hg::test {
	namespace {
		struct SplitFixture :
			public ReflowModule::RouterFixture {
			sptr<Split> split;
			Vector<sptr<RouterFixture::Leaf>> panels;

			void build(std::span<const float> fractions_, const float length_ = 400.F) {
				split = make_sptr<Split>(SplitAxis::eHorizontal);
				size(split, length_);
				for (const auto fraction : fractions_) {
					panels.push_back(make_sptr<RouterFixture::Leaf>("p", &log));
					split->addChild(panels.back(), fraction);
				}
				window->setClientSize(math::vec2 { length_, 200.F });
				mount(split);
			}

			[[nodiscard]] float widthOf(const size_t idx_) const {
				return panels[idx_]->getLayoutState().layoutSize.x;
			}
		};
	}

	TEST_F(SplitFixture, LaysOutByFraction) {
		build(std::array { 0.25F, 0.75F });
		EXPECT_FLOAT_EQ(widthOf(0), 98.F);
		EXPECT_FLOAT_EQ(widthOf(1), 298.F);
		EXPECT_FLOAT_EQ(panels[1]->getLayoutState().layoutOffset.x, 102.F);
	}

	TEST_F(SplitFixture, DragHandleMovesNeighbours) {
		build(std::array { 0.25F, 0.75F });
		auto fired = 0;
		split->onResized = [&](std::span<const float>) { ++fired; };

		mouse(100, 5, true);
		move(150.F, 5.F);
		EXPECT_EQ(fired, 0);
		mouse(150, 5, false);

		EXPECT_EQ(fired, 1);
		EXPECT_NEAR(split->fractions()[0], 0.375F, 1e-4F);
		EXPECT_NEAR(split->fractions()[1], 0.625F, 1e-4F);
		tick(window);
		EXPECT_FLOAT_EQ(widthOf(0), 148.F);
	}

	TEST_F(SplitFixture, DragClampsToMinExtent) {
		build(std::array { 0.25F, 0.75F });
		mouse(100, 5, true);
		move(-500.F, 5.F);
		mouse(-500, 5, false);
		tick(window);
		EXPECT_FLOAT_EQ(widthOf(0), 64.F);

		mouse(66, 5, true);
		move(900.F, 5.F);
		mouse(900, 5, false);
		tick(window);
		EXPECT_FLOAT_EQ(widthOf(1), 64.F);
	}

	TEST_F(SplitFixture, RebuildDuringDragResetsIt) {
		build(std::array { 0.2F, 0.3F, 0.5F });
		auto fired = 0;
		split->onResized = [&](std::span<const float>) { ++fired; };

		mouse(80, 5, true);
		move(120.F, 5.F);
		split->removeChild(panels[2].get());
		mouse(120, 5, false);

		EXPECT_EQ(fired, 0);
	}

	TEST_F(SplitFixture, RemoveChildRenormalises) {
		build(std::array { 0.2F, 0.3F, 0.5F });
		split->removeChild(panels[1].get());
		ASSERT_EQ(split->fractions().size(), 2uz);
		EXPECT_NEAR(split->fractions()[0], 0.2857F, 1e-4F);
		EXPECT_NEAR(split->fractions()[1], 0.7143F, 1e-4F);
	}
}
