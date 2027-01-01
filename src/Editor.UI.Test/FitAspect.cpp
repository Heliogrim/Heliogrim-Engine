#include "pch.h"

/**/

import Editor.UI;
import Engine.Common;
import std;

using namespace hg::engine::reflow;
using namespace hg;

namespace {
	void expectFit(const math::uivec2 box_, const float aspectRatio_, const math::uivec2 expected_);
}

namespace hg::test {
	TEST(FitAspect, LeavesBarsWhereTheBoxIsLarger) {
		expectFit({ 1600u, 1200u }, 16.F / 9.F, { 1600u, 900u });
		expectFit({ 2000u, 900u }, 16.F / 9.F, { 1600u, 900u });
		expectFit({ 1000u, 1000u }, 0.5F, { 500u, 1000u });
	}

	TEST(FitAspect, FillsABoxOfTheSameShape) {
		expectFit({ 1920u, 1080u }, 16.F / 9.F, { 1920u, 1080u });
	}

	TEST(FitAspect, KeepsAtLeastOnePixel) {
		expectFit({ 100u, 2u }, 0.1F, { 1u, 2u });
		expectFit({ 2u, 100u }, 10.F, { 2u, 1u });
	}

	TEST(FitAspect, FillsTheBoxWithoutAUsableRatio) {
		expectFit({ 800u, 600u }, 0.F, { 800u, 600u });
		expectFit({ 800u, 600u }, -1.F, { 800u, 600u });
		expectFit({ 800u, 600u }, std::numeric_limits<float>::quiet_NaN(), { 800u, 600u });
	}
}

/**/

namespace {
	void expectFit(const math::uivec2 box_, const float aspectRatio_, const math::uivec2 expected_) {
		const auto actual = fitAspect(box_, aspectRatio_);
		EXPECT_EQ(actual.x, expected_.x);
		EXPECT_EQ(actual.y, expected_.y);
	}
}
