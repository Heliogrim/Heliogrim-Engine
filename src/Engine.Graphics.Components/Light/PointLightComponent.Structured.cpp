#include "PointLightComponent.hpp"

import Engine.Common;
import Engine.Serialization;
import Engine.Serialization.Structures;

using namespace hg::engine::serialization;
using namespace hg;

template <>
void access::Structure<PointLightComponent>::serialize(
	const PointLightComponent& self_,
	mref<StructScopedSlot> record_
) {
	record_.insertSlot<f32>("distanceLimit") << self_.getDistanceLimit();
	Structure<math::fvec3>::serialize(self_.getLuminance(), record_.insertStructSlot("luminance"));

	/**/

	return Structure<HierarchyComponent>::serialize(self_, ::hg::move(record_));
}

template <>
void access::Structure<PointLightComponent>::hydrate(
	cref<StructScopedSlot> record_,
	PointLightComponent& target_
) {
	Structure<HierarchyComponent>::hydrate(record_, target_);

	/**/

	auto distanceLimit = target_.getDistanceLimit();
	record_.getSlot<f32>("distanceLimit") >> distanceLimit;
	target_.setDistanceLimit(distanceLimit);

	auto luminance = target_.getLuminance();
	Structure<math::fvec3>::hydrate(record_.getStructSlot("luminance"), luminance);
	target_.setLuminance(luminance);
}
