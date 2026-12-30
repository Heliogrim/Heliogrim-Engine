#include "pch.h"

/**/

#include "TreeFixture.hpp"

import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;

using namespace hg;
using namespace hg::engine::reflow;

namespace ReflowModule {
	namespace {
		struct FlexFixture :
			public ::testing::Test {
			Children children {};

			void add(const math::fvec2 computeSize_) {
				auto widget = make_sptr<uikit::BoxLayout>();
				widget->getLayoutState().computeSize = computeSize_;
				children.push_back(std::move(widget));
			}

			void addPrefetched(const math::fvec2 minSize_, const math::fvec2 size_) {
				auto widget = make_sptr<uikit::BoxLayout>();
				auto& state = widget->getLayoutState();
				state.prefetchMinSize = minSize_;
				state.prefetchSize = size_;
				state.computeSize = size_;
				children.push_back(std::move(widget));
			}

			[[nodiscard]] math::fvec2 offsetOf(const size_t idx_) const { return children[idx_]->getLayoutState().layoutOffset; }

			[[nodiscard]] math::fvec2 sizeOf(const size_t idx_) const { return children[idx_]->getLayoutState().layoutSize; }

			[[nodiscard]] static algorithm::LayoutBox box(
				const ReflowAxis axis_,
				const ReflowSpacing justify_,
				const ReflowAlignment align_ = ReflowAlignment::eStart,
				const math::fvec2 gapping_ = { 5.F, 5.F },
				const Padding padding_ = { 0.F, 0.F, 0.F, 0.F }
			) {
				return algorithm::LayoutBox {
					axis_, { 0.F, 0.F }, { 100.F, 50.F }, gapping_, padding_, align_, justify_
				};
			}
		};
	}

	/**/

	TEST(FlexUnits, AbsoluteAndNonAbsoluteBounds) {
		const auto abs = ReflowUnit { ReflowUnitType::eAbsolute, 12.F };
		const auto rel = ReflowUnit { ReflowUnitType::eRelative, 0.5F };

		const auto max = algorithm::unitAbsMax(abs, rel);
		EXPECT_EQ(max.x, 12.F);
		EXPECT_TRUE(std::isinf(max.y));

		const auto min = algorithm::unitAbsMin(abs, rel);
		EXPECT_EQ(min.x, 12.F);
		EXPECT_EQ(min.y, 0.F);
	}

	TEST(FlexUnits, NextUnitScalesRelativeOnly) {
		const auto abs = ReflowUnit { ReflowUnitType::eAbsolute, 12.F };
		const auto rel = ReflowUnit { ReflowUnitType::eRelative, 0.5F };

		const auto next = algorithm::nextUnit(rel, abs, { 200.F, 100.F }, { 7.F, 9.F });
		EXPECT_EQ(next.x, 100.F);
		EXPECT_EQ(next.y, 9.F);
	}

	/**/

	using FlexPrefetch = FlexFixture;

	TEST_F(FlexPrefetch, FixedBoxShortCircuits) {
		addPrefetched({ 1.F, 1.F }, { 50.F, 50.F });

		const algorithm::PrefetchBox box { ReflowAxis::eXAxis, { 30.F, 40.F }, { 30.F, 40.F }, { 3.F, 3.F }, { 1.F, 1.F, 1.F, 1.F } };
		const auto res = algorithm::prefetch(ReflowAxis::eXAxis, box, &children);

		EXPECT_EQ(res.minSizing, (math::fvec2 { 30.F, 40.F }));
		EXPECT_EQ(res.sizing, (math::fvec2 { 30.F, 40.F }));
	}

	TEST_F(FlexPrefetch, MainAxisSumsCrossAxisTakesMaxPlusGapAndPadding) {
		addPrefetched({ 1.F, 1.F }, { 10.F, 5.F });
		addPrefetched({ 2.F, 2.F }, { 20.F, 15.F });

		// padding: x=left, y=top, z=right, w=bottom
		const algorithm::PrefetchBox box { ReflowAxis::eXAxis, { 0.F, 0.F }, { 1000.F, 1000.F }, { 3.F, 3.F }, { 1.F, 2.F, 3.F, 4.F } };
		const auto res = algorithm::prefetch(ReflowAxis::eXAxis, box, &children);

		// min.x = (1 + 2) + (1 + 3) + 3 * 1 gap, min.y = max(1, 2) + (2 + 4)
		EXPECT_EQ(res.minSizing, (math::fvec2 { 10.F, 8.F }));
		// size.x = (10 + 20) + (1 + 3) + 3, size.y = max(5, 15) + (2 + 4)
		EXPECT_EQ(res.sizing, (math::fvec2 { 37.F, 21.F }));
	}

	TEST_F(FlexPrefetch, VerticalAxisSwapsRoles) {
		addPrefetched({ 1.F, 1.F }, { 10.F, 5.F });
		addPrefetched({ 2.F, 2.F }, { 20.F, 15.F });

		const algorithm::PrefetchBox box { ReflowAxis::eYAxis, { 0.F, 0.F }, { 1000.F, 1000.F }, { 3.F, 3.F }, { 0.F, 0.F, 0.F, 0.F } };
		const auto res = algorithm::prefetch(ReflowAxis::eYAxis, box, &children);

		EXPECT_EQ(res.sizing, (math::fvec2 { 20.F, 23.F }));
		EXPECT_EQ(res.minSizing, (math::fvec2 { 2.F, 6.F }));
	}

	TEST_F(FlexPrefetch, ResultIsClampedToBoxBounds) {
		addPrefetched({ 1.F, 1.F }, { 500.F, 500.F });

		const algorithm::PrefetchBox box { ReflowAxis::eXAxis, { 0.F, 0.F }, { 100.F, 80.F }, { 0.F, 0.F }, { 0.F, 0.F, 0.F, 0.F } };
		const auto res = algorithm::prefetch(ReflowAxis::eXAxis, box, &children);

		EXPECT_EQ(res.sizing, (math::fvec2 { 100.F, 80.F }));
	}

	TEST_F(FlexPrefetch, NoChildrenYieldsPaddingOnly) {
		const algorithm::PrefetchBox box { ReflowAxis::eXAxis, { 0.F, 0.F }, { 1000.F, 1000.F }, { 9.F, 9.F }, { 1.F, 2.F, 3.F, 4.F } };
		const auto res = algorithm::prefetch(ReflowAxis::eXAxis, box, &children);

		EXPECT_EQ(res.sizing, (math::fvec2 { 4.F, 6.F }));
	}

	/**/

	TEST_F(FlexPrefetch, AllChildrenEmptyYieldsPaddingOnly) {
		for (auto i = 0; i < 3; ++i) {
			addPrefetched({ 0.F, 0.F }, { 0.F, 0.F });
		}

		const algorithm::PrefetchBox box { ReflowAxis::eXAxis, { 0.F, 0.F }, { 1000.F, 1000.F }, { 9.F, 9.F }, { 1.F, 2.F, 3.F, 4.F } };
		const auto res = algorithm::prefetch(ReflowAxis::eXAxis, box, &children);

		EXPECT_EQ(res.minSizing, (math::fvec2 { 4.F, 6.F }));
		EXPECT_EQ(res.sizing, (math::fvec2 { 4.F, 6.F }));
	}

	/**/

	using FlexLayout = FlexFixture;

	TEST_F(FlexLayout, StartPlacesWithGap) {
		add({ 10.F, 10.F });
		add({ 20.F, 20.F });
		add({ 30.F, 30.F });

		algorithm::layout(box(ReflowAxis::eXAxis, ReflowSpacing::eStart), &children);

		EXPECT_EQ(offsetOf(0).x, 0.F);
		EXPECT_EQ(offsetOf(1).x, 15.F);
		EXPECT_EQ(offsetOf(2).x, 40.F);
		EXPECT_EQ(sizeOf(1), (math::fvec2 { 20.F, 20.F }));
	}

	TEST_F(FlexLayout, EndPushesToTrailingEdge) {
		add({ 10.F, 10.F });
		add({ 20.F, 20.F });
		add({ 30.F, 30.F });

		algorithm::layout(box(ReflowAxis::eXAxis, ReflowSpacing::eEnd), &children);

		// unoccupied = (100 - 2 * 5) - 60 = 30
		EXPECT_EQ(offsetOf(0).x, 30.F);
		EXPECT_EQ(offsetOf(2).x, 70.F);
	}

	TEST_F(FlexLayout, SpaceAroundCentersGroup) {
		add({ 10.F, 10.F });
		add({ 20.F, 20.F });
		add({ 30.F, 30.F });

		algorithm::layout(box(ReflowAxis::eXAxis, ReflowSpacing::eSpaceAround), &children);

		EXPECT_EQ(offsetOf(0).x, 15.F);
		EXPECT_EQ(offsetOf(2).x, 55.F);
	}

	TEST_F(FlexLayout, SpaceBetweenDistributesGaps) {
		add({ 10.F, 10.F });
		add({ 20.F, 20.F });
		add({ 30.F, 30.F });

		algorithm::layout(box(ReflowAxis::eXAxis, ReflowSpacing::eSpaceBetween), &children);

		EXPECT_EQ(offsetOf(0).x, 0.F);
		EXPECT_EQ(offsetOf(1).x, 30.F);
		EXPECT_EQ(offsetOf(2).x, 70.F);
	}

	TEST_F(FlexLayout, SpaceEvenlyUsesGapsPlusTwoSlots) {
		add({ 10.F, 10.F });
		add({ 20.F, 20.F });
		add({ 30.F, 30.F });

		algorithm::layout(box(ReflowAxis::eXAxis, ReflowSpacing::eSpaceEvenly), &children);

		EXPECT_EQ(offsetOf(0).x, 7.5F);
		EXPECT_EQ(offsetOf(1).x, 30.F);
		EXPECT_EQ(offsetOf(2).x, 62.5F);
	}

	TEST_F(FlexLayout, CrossAxisAlignment) {
		add({ 10.F, 10.F });

		algorithm::layout(box(ReflowAxis::eXAxis, ReflowSpacing::eStart, ReflowAlignment::eCenter), &children);
		EXPECT_EQ(offsetOf(0).y, 20.F);

		algorithm::layout(box(ReflowAxis::eXAxis, ReflowSpacing::eStart, ReflowAlignment::eEnd), &children);
		EXPECT_EQ(offsetOf(0).y, 40.F);

		algorithm::layout(box(ReflowAxis::eXAxis, ReflowSpacing::eStart, ReflowAlignment::eStart), &children);
		EXPECT_EQ(offsetOf(0).y, 0.F);
	}

	TEST_F(FlexLayout, VerticalMainAxisStacksDownwards) {
		add({ 10.F, 10.F });
		add({ 10.F, 20.F });

		algorithm::layout(box(ReflowAxis::eYAxis, ReflowSpacing::eStart, ReflowAlignment::eCenter), &children);

		EXPECT_EQ(offsetOf(0).y, 0.F);
		EXPECT_EQ(offsetOf(1).y, 15.F);
		// across axis: (100 - 0) - 10, centered
		EXPECT_EQ(offsetOf(0).x, 45.F);
	}

	TEST_F(FlexLayout, PaddingShiftsStart) {
		add({ 10.F, 10.F });

		algorithm::layout(
			box(ReflowAxis::eXAxis, ReflowSpacing::eStart, ReflowAlignment::eStart, { 0.F, 0.F }, { 4.F, 6.F, 8.F, 2.F }),
			&children
		);

		EXPECT_EQ(offsetOf(0), (math::fvec2 { 4.F, 6.F }));
	}

	// SpaceBetween distributes free space over the gaps between children, which is 0 gaps for a single child.
	TEST_F(FlexLayout, SpaceBetweenSingleChildStaysFinite) {
		add({ 10.F, 10.F });

		algorithm::layout(box(ReflowAxis::eXAxis, ReflowSpacing::eSpaceBetween), &children);

		EXPECT_TRUE(std::isfinite(offsetOf(0).x));
	}

	TEST_F(FlexLayout, AllChildrenEmptyStayInsideTheBox) {
		for (auto i = 0; i < 3; ++i) {
			add({ 0.F, 0.F });
		}

		for (const auto justify : {
			ReflowSpacing::eStart, ReflowSpacing::eSpaceBetween, ReflowSpacing::eSpaceAround, ReflowSpacing::eSpaceEvenly
		}) {
			algorithm::layout(box(ReflowAxis::eXAxis, justify), &children);

			for (auto i = 0uz; i < children.size(); ++i) {
				EXPECT_EQ(offsetOf(i), offsetOf(0uz));
				EXPECT_GE(offsetOf(i).x, 0.F);
				EXPECT_LE(offsetOf(i).x, 100.F);
				EXPECT_EQ(sizeOf(i), (math::fvec2 { 0.F, 0.F }));
			}
		}
	}

	TEST_F(FlexLayout, EmptyChildDoesNotMoveSpacedNeighbours) {
		for (const auto justify : {
			ReflowSpacing::eSpaceEvenly, ReflowSpacing::eSpaceBetween, ReflowSpacing::eSpaceAround
		}) {
			children.clear();
			add({ 10.F, 10.F });
			add({ 20.F, 20.F });
			algorithm::layout(box(ReflowAxis::eXAxis, justify), &children);
			const auto left = offsetOf(0uz);
			const auto right = offsetOf(1uz);

			add({ 0.F, 0.F });
			std::swap(children[1], children[2]);
			algorithm::layout(box(ReflowAxis::eXAxis, justify), &children);

			EXPECT_EQ(offsetOf(0uz), left);
			EXPECT_EQ(offsetOf(2uz), right);
		}
	}

	TEST_F(FlexLayout, ChildShrunkToZeroKeepsItsGap) {
		addPrefetched({ 0.F, 0.F }, { 40.F, 20.F });
		children[0]->getLayoutState().computeSize.x = 0.F;
		add({ 10.F, 10.F });

		algorithm::layout(box(ReflowAxis::eXAxis, ReflowSpacing::eStart), &children);

		EXPECT_EQ(offsetOf(1uz).x, 5.F);
	}

	/**/

	using FlexCompute = FlexFixture;

	TEST_F(FlexCompute, GrowingChildOfSizeZeroKeepsItsGap) {
		addPrefetched({ 10.F, 10.F }, { 40.F, 20.F });
		addPrefetched({ 0.F, 0.F }, { 0.F, 0.F });
		children[1]->getLayoutState().prefetchMaxSize = { 100.F, 50.F };
		Cast<uikit::BoxLayout>(children[1])->set<attr::BoxLayout::widthGrow>(1.F);

		const algorithm::ComputeBox box { ReflowAxis::eXAxis, { 100.F, 50.F }, { 5.F, 5.F }, { 0.F, 0.F, 0.F, 0.F } };
		algorithm::compute(ReflowAxis::eXAxis, box, std::span<const SharedPtr<Widget>> { children.data(), children.size() });

		EXPECT_EQ(children[1]->getLayoutState().computeSize.x, 55.F);
	}

	TEST_F(FlexCompute, GrowingChildGetsTheRestWithoutAGapForTheEmptyOne) {
		addPrefetched({ 10.F, 10.F }, { 40.F, 20.F });
		addPrefetched({ 0.F, 0.F }, { 0.F, 0.F });
		addPrefetched({ 0.F, 0.F }, { 0.F, 0.F });
		children[2]->getLayoutState().prefetchMaxSize = { 100.F, 50.F };
		Cast<uikit::BoxLayout>(children[2])->set<attr::BoxLayout::widthGrow>(1.F);

		const algorithm::ComputeBox box { ReflowAxis::eXAxis, { 100.F, 50.F }, { 5.F, 5.F }, { 0.F, 0.F, 0.F, 0.F } };
		algorithm::compute(ReflowAxis::eXAxis, box, std::span<const SharedPtr<Widget>> { children.data(), children.size() });

		EXPECT_EQ(children[2]->getLayoutState().computeSize.x, 55.F);
	}

	TEST_F(FlexCompute, MainAxisKeepsPrefetchSizeWithoutFlexFactors) {
		addPrefetched({ 10.F, 10.F }, { 40.F, 20.F });
		addPrefetched({ 10.F, 10.F }, { 40.F, 30.F });

		const algorithm::ComputeBox box { ReflowAxis::eXAxis, { 200.F, 100.F }, { 0.F, 0.F }, { 0.F, 0.F, 0.F, 0.F } };
		algorithm::compute(ReflowAxis::eXAxis, box, std::span<const SharedPtr<Widget>> { children.data(), children.size() });

		EXPECT_EQ(children[0]->getLayoutState().computeSize.x, 40.F);
		EXPECT_EQ(children[1]->getLayoutState().computeSize.x, 40.F);
	}

	/**/

	class FlexReference :
		public TreeFixture {
	public:
		// A fixed child of 20, an empty child and a child of half the box with content of 10
		template <class Box_>
		[[nodiscard]] math::fvec2 relativeChildSize(ref<const sptr<Box_>> box_) {
			const auto half = ReflowUnit { ReflowUnitType::eRelative, 0.5F };

			const auto fixed = make_sptr<ProbePaint>();
			size(fixed, 20.F);
			const auto relative = make_sptr<uikit::BoxLayout>();
			size(relative, half);
			const auto content = make_sptr<ProbePaint>();
			size(content, 10.F);
			relative->setChild(content);

			size(box_, 100.F);
			box_->addChild(fixed);
			box_->addChild(make_sptr<uikit::BoxLayout>());
			box_->addChild(relative);
			// the root resolves against the window, so the box needs a parent
			const auto root = make_sptr<uikit::BoxLayout>();
			root->setChild(box_);
			tick(root);
			return relative->getLayoutState().layoutSize;
		}
	};

	TEST_F(FlexReference, RowGivesTheRelativeChildNoGapForTheEmptyOne) {
		const auto row = make_sptr<uikit::HorizontalLayout>();
		row->set<attr::FlexLayout::colGap>(10.F);
		EXPECT_EQ(relativeChildSize(row).x, 45.F);
	}

	TEST_F(FlexReference, ColumnGivesTheRelativeChildNoGapForTheEmptyOne) {
		const auto column = make_sptr<uikit::VerticalLayout>();
		column->set<attr::FlexLayout::rowGap>(10.F);
		EXPECT_EQ(relativeChildSize(column).y, 45.F);
	}
}
