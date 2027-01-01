#include "PointLightComponent.hpp"

import Engine.Common;
import Engine.Reflect;

using namespace hg;

PointLightComponent::PointLightComponent(
	mref<ComponentGuid> guid_,
	mref<CachedActorPointer> owner_,
	mref<ptr<HierarchyComponent>> parent_
) :
	InheritMeta(::hg::move(guid_), ComponentTypeId { typeId }, std::move(owner_), std::move(parent_)),
	_luminance(),
	_distanceLimit(0.F) {}

PointLightComponent::~PointLightComponent() = default;

void PointLightComponent::setLuminance(ref<const math::fvec3> luminance_) noexcept {
	if (_luminance == luminance_) {
		return;
	}

	_luminance = luminance_;
	mark<engine::acs::ChangeKind::eValue>();
}

ref<const math::fvec3> PointLightComponent::getLuminance() const noexcept {
	return _luminance;
}

void PointLightComponent::setDistanceLimit(f32 distanceLimit_) noexcept {
	if (_distanceLimit == distanceLimit_) {
		return;
	}

	_distanceLimit = distanceLimit_;
	mark<engine::acs::ChangeKind::eValue>();
}

f32 PointLightComponent::getDistanceLimit() const noexcept {
	return _distanceLimit;
}
