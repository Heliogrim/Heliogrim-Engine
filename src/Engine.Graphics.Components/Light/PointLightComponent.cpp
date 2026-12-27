#include "PointLightComponent.hpp"

import Engine.Common;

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
	_luminance = luminance_;
}

ref<const math::fvec3> PointLightComponent::getLuminance() const noexcept {
	return _luminance;
}

void PointLightComponent::setDistanceLimit(f32 distanceLimit_) noexcept {
	_distanceLimit = distanceLimit_;
}

f32 PointLightComponent::getDistanceLimit() const noexcept {
	return _distanceLimit;
}
