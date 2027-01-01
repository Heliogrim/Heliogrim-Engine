#include "DirectionalLightComponent.hpp"

import Engine.Common;
import Engine.Reflect;

using namespace hg;

DirectionalLightComponent::DirectionalLightComponent(
	mref<ComponentGuid> guid_,
	mref<CachedActorPointer> owner_,
	mref<ptr<HierarchyComponent>> parent_
) :
	InheritMeta(::hg::move(guid_), ComponentTypeId { typeId }, std::move(owner_), std::move(parent_)) {}

DirectionalLightComponent::~DirectionalLightComponent() = default;

void DirectionalLightComponent::setLuminance(ref<const math::fvec3> luminance_) noexcept {
	if (_luminance == luminance_) {
		return;
	}

	_luminance = luminance_;
	mark<engine::acs::ChangeKind::eValue>();
}

ref<const math::fvec3> DirectionalLightComponent::getLuminance() const noexcept {
	return _luminance;
}

void DirectionalLightComponent::setDirection(ref<const math::Rotator> direction_) noexcept {
	if (_direction == direction_) {
		return;
	}

	_direction = direction_;
	mark<engine::acs::ChangeKind::eValue>();
}

ref<const math::Rotator> DirectionalLightComponent::getDirection() const noexcept {
	return _direction;
}
