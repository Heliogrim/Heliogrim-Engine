#include "pch.h"

/**/

import Engine.Common;
import Engine.Reflow.Uikit;
import std;

using namespace hg::engine::reflow::uikit;
using namespace hg;

namespace hg::test {
	namespace {

		void expectNear(ref<const math::dvec3> color_, const f64 r_, const f64 g_, const f64 b_) {
			EXPECT_NEAR(color_.x, r_, 1e-6);
			EXPECT_NEAR(color_.y, g_, 1e-6);
			EXPECT_NEAR(color_.z, b_, 1e-6);
		}

		void expectSame(ref<const PickedColor> color_, ref<const PickedColor> expected_) {
			EXPECT_EQ(color_.linear(), expected_.linear());
			EXPECT_EQ(color_.hsv(), expected_.hsv());
			EXPECT_EQ(color_.tint(), expected_.tint());
		}

		[[nodiscard]] PickedColor byHsv(const f64 value_) {
			auto color = PickedColor { math::dvec3 { 1., 1., 1. } };
			color.setHsv(math::dvec3 { 0., 0.5, value_ });
			return color;
		}
	}

	TEST(PickedColor, KeepsWhatWasSet) {
		const auto set = math::dvec3 { 0.123456789, 0.7, 1. };

		auto color = PickedColor { set };
		EXPECT_EQ(color.linear(), set);

		color.setValue(0.5);
		color.setLinear(set);
		EXPECT_EQ(color.linear(), set);
	}

	TEST(PickedColor, TintKeepsTheValue) {
		auto color = PickedColor { math::dvec3 { 1., 1., 1. } };
		color.setValue(0.5);

		color.pickTint(math::kelvinToLinear(5600.));

		expectNear(color.linear(), 0.214041, 0.183590, 0.166735);
		EXPECT_NEAR(color.hsv().z, 0.5, 1e-12);
	}

	TEST(PickedColor, HueSurvivesGreyAndBlack) {
		auto color = PickedColor { math::dvec3 { 1., 0., 0. } };

		color.setHsv(math::dvec3 { 200., 1., 1. });
		color.setHsv(math::dvec3 { color.hsv().x, 0., 1. });
		color.setLinear(color.linear());
		EXPECT_EQ(color.hsv().x, 200.);
		color.setHsv(math::dvec3 { color.hsv().x, 1., 1. });
		EXPECT_EQ(color.hsv().x, 200.);

		const auto hsv = color.hsv();
		const auto tint = color.tint();

		color.setValue(0.);
		color.setValue(1.);
		EXPECT_EQ(color.hsv(), hsv);
		EXPECT_EQ(color.tint(), tint);

		color.setLinear(math::dvec3 { 0., 0., 0. });
		EXPECT_EQ(color.hsv(), (math::dvec3 { 200., 1., 0. }));
		EXPECT_EQ(color.tint(), tint);

		// Black by HSV has the tint of its hue and saturation
		color.setLinear(math::dvec3 { 1., 0., 0. });
		color.setHsv(math::dvec3 { 200., 1., 0. });
		EXPECT_EQ(color.linear(), (math::dvec3 { 0., 0., 0. }));
		EXPECT_EQ(color.tint(), tint);
	}

	TEST(PickedColor, ValueKeepsTheTint) {
		auto color = PickedColor { math::kelvinToLinear(5600.) };
		const auto tint = color.tint();
		const auto saturation = color.hsv().y;

		color.setValue(0.25);

		EXPECT_EQ(color.tint(), tint);
		EXPECT_EQ(color.hsv().y, saturation);
		EXPECT_EQ(color.hsv().z, 0.25);
		EXPECT_NEAR(math::strengthOf(color.linear()), 0.050876, 1e-6);
		EXPECT_EQ(math::shownKelvin(color.linear()).value_or(0.), 5600.);

		color.setHsv(color.hsv());
		EXPECT_EQ(math::shownKelvin(color.linear()).value_or(0.), 5730.);
	}

	TEST(PickedColor, BlackHasNoTintOfItsOwn) {
		const auto black = math::dvec3 { 0., 0., 0. };

		auto color = PickedColor { black };
		EXPECT_EQ(color.tint(), (math::dvec3 { 1., 1., 1. }));
		EXPECT_EQ(color.hsv(), black);

		color.setValue(1.);
		EXPECT_EQ(color.linear(), (math::dvec3 { 1., 1., 1. }));

		// A tint picked on black shows once the value rises
		color.setValue(0.);
		color.pickTint(math::dvec3 { 0., 0., 1. });
		EXPECT_EQ(color.linear(), black);
		EXPECT_EQ(color.hsv(), (math::dvec3 { 240., 1., 0. }));
		color.setValue(1.);
		EXPECT_EQ(color.linear(), (math::dvec3 { 0., 0., 1. }));

		color.pickTint(black);
		EXPECT_EQ(color.linear(), (math::dvec3 { 0., 0., 1. }));
	}

	TEST(PickedColor, ValueAfterHsvIsTrueHsv) {
		auto up = byHsv(0.1);
		up.setValue(1.);
		expectSame(up, byHsv(1.));

		auto down = byHsv(1.);
		down.setValue(0.1);
		expectSame(down, byHsv(0.1));

		auto black = byHsv(0.1);
		black.setValue(0.);
		expectSame(black, byHsv(0.));
		black.setValue(1.);
		expectSame(black, byHsv(1.));

		// Black from outside leaves the HSV edit standing
		auto cleared = byHsv(0.1);
		cleared.setLinear(math::dvec3 { 0., 0., 0. });
		cleared.setValue(1.);
		expectSame(cleared, byHsv(1.));
	}

	TEST(PickedColor, PickAfterHsvKeepsTheTintAgain) {
		const auto picked = math::kelvinToLinear(5600.);

		auto color = byHsv(1.);
		color.pickTint(picked);
		color.setValue(0.25);

		EXPECT_EQ(color.tint(), picked);
		EXPECT_EQ(math::shownKelvin(color.linear()).value_or(0.), 5600.);
	}

	TEST(PickedColor, PickKeepsTheExactTint) {
		// Does not divide back exactly at V 0.1
		const auto picked = math::dvec3 { 1., 0.4, 0.1 };

		auto color = PickedColor { math::dvec3 { 1., 1., 1. } };
		color.setValue(0.1);
		color.pickTint(picked);

		EXPECT_EQ(color.tint(), picked);
	}

	TEST(PickedColor, OpensAnyColor) {
		struct Case {
			math::dvec3 opened;
			math::dvec3 tint;
			f64 saturation;
			// The largest channel a pick keeps
			f64 strength;
		};

		constexpr auto nan = std::numeric_limits<f64>::quiet_NaN();
		constexpr auto inf = std::numeric_limits<f64>::infinity();
		const auto cases = Array<Case, 5> {
			Case { { 2., 0., 0. }, { 1., 0., 0. }, 1., 2. },
			Case { { 1., -0.2, 0. }, { 1., 0., 0. }, 1., 1. },
			Case { { -0.1, -0.2, -0.3 }, { 1., 1., 1. }, 0., 0. },
			Case { { 0.5, nan, 0.2 }, { 1., 1., 1. }, 0., 0. },
			Case { { inf, 1., 1. }, { 1., 1., 1. }, 0., 0. }
		};

		for (ref<const Case> entry : cases) {
			SCOPED_TRACE(std::format("{} {} {}", entry.opened.x, entry.opened.y, entry.opened.z));
			auto color = PickedColor { entry.opened };

			EXPECT_EQ(std::bit_cast<u64>(color.linear().x), std::bit_cast<u64>(entry.opened.x));
			EXPECT_EQ(std::bit_cast<u64>(color.linear().y), std::bit_cast<u64>(entry.opened.y));
			EXPECT_EQ(std::bit_cast<u64>(color.linear().z), std::bit_cast<u64>(entry.opened.z));
			EXPECT_EQ(color.tint(), entry.tint);
			EXPECT_EQ(color.hsv().y, entry.saturation);

			color.pickTint(math::dvec3 { 0., 0., 1. });
			EXPECT_EQ(color.linear(), (math::dvec3 { 0., 0., entry.strength }));
		}
	}
}
