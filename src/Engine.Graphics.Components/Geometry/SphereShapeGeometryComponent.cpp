#include "SphereShapeGeometryComponent.hpp"

import Engine.Common;

using namespace hg;

SphereShapeGeometryComponent::SphereShapeGeometryComponent(
	mref<ComponentGuid> guid_,
	mref<CachedActorPointer> owner_,
	mref<ptr<HierarchyComponent>> parent_
) :
	InheritMeta(::hg::move(guid_), ComponentTypeId { typeId }, ::hg::move(owner_), ::hg::move(parent_)),
	_radius({ 1.f }),
	_instanceMaterial() {}

ref<const math::Vector1f32> SphereShapeGeometryComponent::getRadius() const noexcept {
	return _radius;
}

void SphereShapeGeometryComponent::setRadius(mref<math::Vector1f32> radius_) noexcept {
	if (_radius == radius_) {
		return;
	}

	_radius = ::hg::move(radius_);
	mark<engine::acs::ChangeKind::eValue>();
}

Opt<GraphicsMaterialAssetHandle> SphereShapeGeometryComponent::getInstanceMaterial() const noexcept {
	return _instanceMaterial;
}

void SphereShapeGeometryComponent::setInstanceMaterial(ref<const GraphicsMaterialAssetHandle> material_) {
	if (_instanceMaterial.has_value() && *_instanceMaterial == material_) {
		return;
	}

	_instanceMaterial = Some(material_);
	mark<engine::acs::ChangeKind::eValue>();
}

void SphereShapeGeometryComponent::unsetInstanceMaterial() {
	if (not _instanceMaterial.has_value()) {
		return;
	}

	_instanceMaterial = None;
	mark<engine::acs::ChangeKind::eValue>();
}
