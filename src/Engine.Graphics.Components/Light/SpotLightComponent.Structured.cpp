#include "SpotLightComponent.hpp"

import Engine.Common;
import Engine.Serialization;
import Engine.Serialization.Structures;

using namespace hg::engine::serialization;
using namespace hg;

template <>
void access::Structure<SpotLightComponent>::serialize(
	cref<SpotLightComponent> self_,
	mref<StructScopedSlot> record_
) {
	record_.insertSlot<f32>("innerCone") << self_.getInnerCone();
	record_.insertSlot<f32>("outerCone") << self_.getOuterCone();
	record_.insertSlot<f32>("distanceLimit") << self_.getDistanceLimit();
	Structure<math::fvec3>::serialize(self_.getLuminance(), record_.insertStructSlot("luminance"));

	/**/

	return Structure<HierarchyComponent>::serialize(self_, ::hg::move(record_));
}

template <>
void access::Structure<SpotLightComponent>::hydrate(
	cref<StructScopedSlot> record_,
	SpotLightComponent& target_
) {
	Structure<HierarchyComponent>::hydrate(record_, target_);

	/**/

	auto innerCone = target_.getInnerCone();
	record_.getSlot<f32>("innerCone") >> innerCone;
	target_.setInnerCone(innerCone);

	auto outerCone = target_.getOuterCone();
	record_.getSlot<f32>("outerCone") >> outerCone;
	target_.setOuterCone(outerCone);

	auto distanceLimit = target_.getDistanceLimit();
	record_.getSlot<f32>("distanceLimit") >> distanceLimit;
	target_.setDistanceLimit(distanceLimit);

	auto luminance = target_.getLuminance();
	Structure<math::fvec3>::hydrate(record_.getStructSlot("luminance"), luminance);
	target_.setLuminance(luminance);
}
