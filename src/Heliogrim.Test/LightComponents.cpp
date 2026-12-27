#include "pch.h"

/**/

#include "TestSupport.hpp"

import Engine.Common;
import Engine.Graphics.Components;

using namespace hg;

namespace hg::test {
	TEST(LightComponents, DirectionalKeepsValues) {
		const auto source = make<DirectionalLightComponent>();
		source->setLuminance({ 0.1F, 0.2F, 0.3F });
		source->setDirection({ 0.26F, 0.5236F, 0.F });

		const auto target = make<DirectionalLightComponent>();
		target->setLuminance({ 1.F, 1.F, 1.F });
		target->setDirection({ 1.F, 1.F, 1.F });

		structuredRoundTrip(*source, *target);

		EXPECT_EQ(target->getLuminance(), (math::fvec3 { 0.1F, 0.2F, 0.3F }));
		EXPECT_EQ(target->getDirection(), (math::Rotator { 0.26F, 0.5236F, 0.F }));
	}

	TEST(LightComponents, PointKeepsValues) {
		const auto source = make<PointLightComponent>();
		source->setLuminance({ 0.1F, 0.2F, 0.3F });
		source->setDistanceLimit(12.F);

		const auto target = make<PointLightComponent>();
		target->setLuminance({ 1.F, 1.F, 1.F });
		target->setDistanceLimit(1.F);

		structuredRoundTrip(*source, *target);

		EXPECT_EQ(target->getLuminance(), (math::fvec3 { 0.1F, 0.2F, 0.3F }));
		EXPECT_EQ(target->getDistanceLimit(), 12.F);
	}

	TEST(LightComponents, SpotKeepsValues) {
		const auto source = make<SpotLightComponent>();
		source->setLuminance({ 0.1F, 0.2F, 0.3F });
		source->setDistanceLimit(12.F);
		source->setInnerCone(0.5F);
		source->setOuterCone(0.75F);

		const auto target = make<SpotLightComponent>();
		target->setLuminance({ 1.F, 1.F, 1.F });
		target->setDistanceLimit(1.F);
		target->setInnerCone(1.F);
		target->setOuterCone(1.F);

		structuredRoundTrip(*source, *target);

		EXPECT_EQ(target->getLuminance(), (math::fvec3 { 0.1F, 0.2F, 0.3F }));
		EXPECT_EQ(target->getDistanceLimit(), 12.F);
		EXPECT_EQ(target->getInnerCone(), 0.5F);
		EXPECT_EQ(target->getOuterCone(), 0.75F);
	}
}
