#include "pch.h"

/**/

import Engine.Common;
import Engine.Reflow.Uikit;
import std;

using namespace hg::engine::reflow::uikit;
using namespace hg;

namespace hg::test {
	namespace {
		constexpr auto logSpan = math::dvec2 { 0.1, 320.0 };
		constexpr auto linearSpan = math::dvec2 { 1.0, 179.0 };
	}

	TEST(SliderScale, LogHalfIsTheGeometricMean) {
		EXPECT_NEAR(valueAt(0.5, logSpan, SliderScale::eLog), 5.65685, 1e-5);
		EXPECT_NEAR(positionOf(5.65685, logSpan, SliderScale::eLog), 0.5, 1e-5);
	}

	TEST(SliderScale, LinearHalfIsTheMiddle) {
		EXPECT_DOUBLE_EQ(valueAt(0.5, linearSpan, SliderScale::eLinear), 90.0);
		EXPECT_DOUBLE_EQ(positionOf(90.0, linearSpan, SliderScale::eLinear), 0.5);
	}

	TEST(SliderScale, EndsAreExact) {
		constexpr auto span = math::dvec2 { static_cast<f64>(0.1F), 320.0 };

		EXPECT_EQ(valueAt(0.0, span, SliderScale::eLog), span.x);
		EXPECT_EQ(valueAt(1.0, span, SliderScale::eLog), span.y);

		constexpr auto wide = math::dvec2 { 0.3, 7.0 };

		EXPECT_EQ(valueAt(0.0, wide, SliderScale::eLog), wide.x);
		EXPECT_EQ(valueAt(1.0, wide, SliderScale::eLog), wide.y);

		// Right below the end the product rounds past it
		constexpr auto narrow = math::dvec2 { 4.97, 5.4 };

		EXPECT_LE(valueAt(std::nextafter(1.0, 0.0), narrow, SliderScale::eLog), narrow.y);
	}

	TEST(SliderScale, ValueBelowTheLimitIsAtTheStart) {
		EXPECT_EQ(positionOf(0.0, logSpan, SliderScale::eLog), 0.0);
		EXPECT_EQ(positionOf(-1.0, logSpan, SliderScale::eLog), 0.0);
		EXPECT_EQ(positionOf(std::numeric_limits<f64>::quiet_NaN(), logSpan, SliderScale::eLog), 0.0);
		EXPECT_EQ(valueAt(-0.5, logSpan, SliderScale::eLog), logSpan.x);
		EXPECT_EQ(valueAt(std::numeric_limits<f64>::quiet_NaN(), logSpan, SliderScale::eLog), logSpan.x);
	}

	TEST(SliderScale, ValueAboveIsAtTheEnd) {
		EXPECT_EQ(positionOf(1000.0, logSpan, SliderScale::eLog), 1.0);
		EXPECT_EQ(positionOf(200.0, linearSpan, SliderScale::eLinear), 1.0);
		EXPECT_EQ(valueAt(1.5, linearSpan, SliderScale::eLinear), linearSpan.y);
	}

	TEST(SliderScale, StepIsInValues) {
		EXPECT_DOUBLE_EQ(steppedValue(10.0, 1.0, 5.0, logSpan, SliderScale::eLog), 15.0);
		EXPECT_DOUBLE_EQ(steppedValue(10.0, -1.0, 5.0, logSpan, SliderScale::eLog), 5.0);
	}

	TEST(SliderScale, NotANumberDoesNotStep) {
		constexpr auto nan = std::numeric_limits<f64>::quiet_NaN();

		EXPECT_TRUE(std::isnan(steppedValue(nan, 1.0, 0.0, logSpan, SliderScale::eLog)));
		EXPECT_TRUE(std::isnan(steppedValue(nan, -1.0, 0.0, logSpan, SliderScale::eLinear)));
	}

	TEST(SliderScale, LargestFloatIsEndless) {
		constexpr auto largest = static_cast<f64>(std::numeric_limits<f32>::max());

		EXPECT_TRUE(isEndless(largest));
		EXPECT_TRUE(isEndless(-largest));
		EXPECT_TRUE(isEndless(std::numeric_limits<f64>::infinity()));
		EXPECT_FALSE(isEndless(1e38));
	}

	TEST(SliderScale, EmptySpanIsFinite) {
		constexpr auto span = math::dvec2 { 5.0, 5.0 };

		for (const auto scale : { SliderScale::eLinear, SliderScale::eLog }) {
			EXPECT_EQ(positionOf(4.0, span, scale), 0.0);
			EXPECT_EQ(positionOf(5.0, span, scale), 0.0);
			EXPECT_EQ(positionOf(6.0, span, scale), 0.0);
			EXPECT_EQ(valueAt(0.5, span, scale), 5.0);
		}
	}
}
