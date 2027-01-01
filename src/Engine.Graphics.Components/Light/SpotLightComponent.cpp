#include "SpotLightComponent.hpp"

import Engine.Common;
import Engine.Reflect;

using namespace hg;

SpotLightComponent::SpotLightComponent(
	mref<ComponentGuid> guid_,
	mref<CachedActorPointer> owner_,
	mref<ptr<HierarchyComponent>> parent_
) :
	InheritMeta(::hg::move(guid_), ComponentTypeId { typeId }, std::move(owner_), std::move(parent_)),
	_luminance(),
	_distanceLimit(0.F),
	_innerCone(45.F),
	_outerCone(60.F) {}

SpotLightComponent::~SpotLightComponent() = default;

void SpotLightComponent::setLuminance(ref<const math::fvec3> luminance_) noexcept {
	if (_luminance == luminance_) {
		return;
	}

	_luminance = luminance_;
	mark<engine::acs::ChangeKind::eValue>();
}

ref<const math::fvec3> SpotLightComponent::getLuminance() const noexcept {
	return _luminance;
}

void SpotLightComponent::setDistanceLimit(f32 distanceLimit_) noexcept {
	if (_distanceLimit == distanceLimit_) {
		return;
	}

	_distanceLimit = distanceLimit_;
	mark<engine::acs::ChangeKind::eValue>();
}

f32 SpotLightComponent::getDistanceLimit() const noexcept {
	return _distanceLimit;
}

void SpotLightComponent::setInnerCone(f32 innerCone_) noexcept {
	if (_innerCone == innerCone_) {
		return;
	}

	_innerCone = innerCone_;
	mark<engine::acs::ChangeKind::eValue>();
}

f32 SpotLightComponent::getInnerCone() const noexcept {
	return _innerCone;
}

void SpotLightComponent::setOuterCone(f32 outerCone_) noexcept {
	if (_outerCone == outerCone_) {
		return;
	}

	_outerCone = outerCone_;
	mark<engine::acs::ChangeKind::eValue>();
}

f32 SpotLightComponent::getOuterCone() const noexcept {
	return _outerCone;
}
