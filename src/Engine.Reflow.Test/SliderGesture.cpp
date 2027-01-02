#include "pch.h"

/**/

import Engine.Common;
import Engine.Input;
import Engine.Reflow.Uikit;
import std;

using namespace hg::engine::reflow;
using namespace hg::engine::reflow::uikit;
using namespace hg;

namespace hg::test {
	TEST(SliderGesture, ThresholdOnEitherAxis) {
		auto gesture = uikit::SliderGesture {};
		gesture.press({ 10.F, 10.F });

		EXPECT_EQ(gesture.move({ 12.F, 12.F }, { 0., 0. }, { 100.F, 100.F }, 0u), None);
		EXPECT_FALSE(gesture.isActive());
		EXPECT_TRUE(gesture.move({ 10.F, 13.F }, { 0., 0. }, { 100.F, 100.F }, 0u).has_value());
		EXPECT_TRUE(gesture.isActive());
	}

	TEST(SliderGesture, AnAxisWithoutLimitsKeepsItsAnchor) {
		constexpr auto infinite = std::numeric_limits<f64>::infinity();
		auto gesture = uikit::SliderGesture { { -infinite, 0. }, { infinite, 1. } };
		gesture.press({ 0.F, 0.F });

		const auto at = [&gesture](const f32 pointer_, const u32 modifier_) {
			return gesture.move({ pointer_, pointer_ }, { 0., 0. }, { 1.F, 1.F }, modifier_).value();
		};

		const auto fast = at(10.F, ::hg::engine::input::mod::ctrl);
		EXPECT_DOUBLE_EQ(fast.x, 100.);
		EXPECT_DOUBLE_EQ(fast.y, 100.);

		const auto released = at(10.F, 0u);
		EXPECT_DOUBLE_EQ(released.x, 100.);
		EXPECT_DOUBLE_EQ(released.y, 1.);

		const auto further = at(11.F, 0u);
		EXPECT_DOUBLE_EQ(further.x, 101.);
		EXPECT_DOUBLE_EQ(further.y, 2.);
	}

	TEST(SliderGesture, JumpsOnBothAxesAndKeepsTheOneWithoutTravel) {
		auto gesture = uikit::SliderGesture {};
		gesture.press({ 0.F, 0.F });
		gesture.jump({ 0.1, 0.2 }, { 0.5, 0.6 }, 0u);

		EXPECT_TRUE(gesture.isActive());
		EXPECT_DOUBLE_EQ(gesture.start().x, 0.1);
		EXPECT_DOUBLE_EQ(gesture.start().y, 0.2);

		const auto flat = gesture.move({ 10.F, 10.F }, { 0.9, 0.3 }, { 100.F, 0.F }, 0u).value();
		EXPECT_DOUBLE_EQ(flat.x, 0.6);
		EXPECT_DOUBLE_EQ(flat.y, 0.3);

		const auto both = gesture.move({ 10.F, 10.F }, { 0.9, 0.3 }, { 100.F, 100.F }, 0u).value();
		EXPECT_DOUBLE_EQ(both.x, 0.6);
		EXPECT_DOUBLE_EQ(both.y, 0.7);
	}
}
