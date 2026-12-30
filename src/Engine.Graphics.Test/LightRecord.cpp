#include "pch.h"

/**/

import Engine.Common;
import Engine.Graphics;
import std;

using namespace hg::engine::graphics;
using namespace hg;

namespace hg::test {
	TEST(LightRecord, SharesTheLayoutOfTheShader) {
		EXPECT_EQ(offsetof(GlslLight, limit), 48uz);
		EXPECT_EQ(offsetof(GlslLight, type), 52uz);
		EXPECT_EQ(offsetof(GlslLight, cosInner), 56uz);
		EXPECT_EQ(offsetof(GlslLight, cosOuter), 60uz);
	}

	TEST(LightRecord, ReleasedSlotIsNoLight) {
		EXPECT_EQ(GlslLight {}.type, LightType::eNone);
	}

	TEST(LightRecord, SpotStoresHalfAngleCosines) {
		const auto light = makeSpotLight({ 1.F, 2.F, 3.F }, { 4.F, 5.F, 6.F }, math::vec3_down, 7.F, 45.F, 60.F);

		EXPECT_EQ(light.type, LightType::eSpot);
		EXPECT_EQ(light.limit, 7.F);
		EXPECT_EQ(light.position.y, 5.F);
		EXPECT_NEAR(light.cosInner, .7071F, 1e-4F);
		EXPECT_NEAR(light.cosOuter, .5F, 1e-4F);
	}

	TEST(LightRecord, InnerConeStaysInsideTheOuter) {
		const auto light = makeSpotLight({}, {}, math::vec3_down, 1.F, 80.F, 30.F);
		EXPECT_EQ(light.cosInner, light.cosOuter);
	}

	TEST(LightRecord, OtherTypesNameThemselves) {
		const auto point = makePointLight({ 1.F, 2.F, 3.F }, { 4.F, 5.F, 6.F }, 7.F);
		EXPECT_EQ(point.type, LightType::ePoint);
		EXPECT_EQ(point.luminance.y, 2.F);
		EXPECT_EQ(point.position.y, 5.F);
		EXPECT_EQ(point.limit, 7.F);

		const auto sun = makeDirectionalLight({ 1.F, 2.F, 3.F }, math::vec3_down);
		EXPECT_EQ(sun.type, LightType::eDirectional);
		EXPECT_EQ(sun.luminance.y, 2.F);
		EXPECT_EQ(sun.direction.y, math::vec3_down.y);
	}
}
