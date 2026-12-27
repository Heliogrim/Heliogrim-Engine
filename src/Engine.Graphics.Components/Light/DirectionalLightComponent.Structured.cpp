#include "DirectionalLightComponent.hpp"

import Engine.Common;
import Engine.Serialization;
import Engine.Serialization.Structures;

using namespace hg::engine::serialization;
using namespace hg;

template <>
void access::Structure<DirectionalLightComponent>::serialize(
	const DirectionalLightComponent& self_,
	mref<StructScopedSlot> record_
) {

	Structure<math::fvec3>::serialize(
		self_.getLuminance(),
		record_.insertStructSlot("luminance")
	);
	Structure<math::fvec3>::serialize(
		reinterpret_cast<cref<math::fvec3>>(self_.getDirection()),
		record_.insertStructSlot("direction")
	);

	/**/

	return access::Structure<HierarchyComponent>::serialize(self_, ::hg::move(record_));
}

template <>
void access::Structure<DirectionalLightComponent>::hydrate(
	cref<StructScopedSlot> record_,
	DirectionalLightComponent& target_
) {
	access::Structure<HierarchyComponent>::hydrate(record_, target_);

	/**/

	auto luminance = target_.getLuminance();
	Structure<math::fvec3>::hydrate(
		record_.getStructSlot("luminance"),
		luminance
	);
	target_.setLuminance(luminance);

	auto direction = target_.getDirection();
	Structure<math::fvec3>::hydrate(
		record_.getStructSlot("direction"),
		reinterpret_cast<ref<math::fvec3>>(direction)
	);
	target_.setDirection(direction);
}
