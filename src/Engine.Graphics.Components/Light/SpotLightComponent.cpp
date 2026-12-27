#include "SpotLightComponent.hpp"

import Engine.Common;

using namespace hg;

SpotLightComponent::SpotLightComponent(
	mref<ComponentGuid> guid_,
	mref<CachedActorPointer> owner_,
	mref<ptr<HierarchyComponent>> parent_
) :
	InheritMeta(::hg::move(guid_), ComponentTypeId { typeId }, std::move(owner_), std::move(parent_)),
	_innerCone(45.F),
	_outerCone(60.F),
	_distanceLimit(0.F) {}

SpotLightComponent::~SpotLightComponent() = default;

f32 SpotLightComponent::getInnerCone() const noexcept {
	return _innerCone;
}

void SpotLightComponent::setInnerCone(f32 innerCone_) noexcept {
	_innerCone = innerCone_;
}

f32 SpotLightComponent::getOuterCone() const noexcept {
	return _outerCone;
}

void SpotLightComponent::setOuterCone(f32 outerCone_) noexcept {
	_outerCone = outerCone_;
}

f32 SpotLightComponent::getDistanceLimit() const noexcept {
	return _distanceLimit;
}

void SpotLightComponent::setDistanceLimit(f32 distanceLimit_) noexcept {
	_distanceLimit = distanceLimit_;
}

ref<const math::fvec3> SpotLightComponent::getLuminance() const noexcept {
	return _luminance;
}

void SpotLightComponent::setLuminance(ref<const math::fvec3> luminance_) noexcept {
	_luminance = luminance_;
}
