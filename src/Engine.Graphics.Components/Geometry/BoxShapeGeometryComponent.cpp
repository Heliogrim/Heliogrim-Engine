#include "BoxShapeGeometryComponent.hpp"

import Engine.Common;

using namespace hg;

BoxShapeGeometryComponent::BoxShapeGeometryComponent(
	mref<ComponentGuid> guid_,
	mref<CachedActorPointer> owner_,
	mref<ptr<HierarchyComponent>> parent_
) :
	InheritMeta(::hg::move(guid_), ComponentTypeId { typeId }, ::hg::move(owner_), ::hg::move(parent_)),
	_extent(math::vec3_one),
	_instanceMaterial() {}

ref<const math::Vector3f32> BoxShapeGeometryComponent::getExtent() const noexcept {
	return _extent;
}

void BoxShapeGeometryComponent::setExtent(mref<math::Vector3f32> extent_) noexcept {
	if (_extent == extent_) {
		return;
	}

	_extent = ::hg::move(extent_);
	mark<engine::acs::ChangeKind::eValue>();
}

Opt<GraphicsMaterialAssetHandle> BoxShapeGeometryComponent::getInstanceMaterial() const noexcept {
	return _instanceMaterial;
}

void BoxShapeGeometryComponent::setInstanceMaterial(ref<const GraphicsMaterialAssetHandle> material_) {
	if (_instanceMaterial.has_value() && *_instanceMaterial == material_) {
		return;
	}

	_instanceMaterial = Some(material_);
	mark<engine::acs::ChangeKind::eValue>();
}

void BoxShapeGeometryComponent::unsetInstanceMaterial() {
	if (not _instanceMaterial.has_value()) {
		return;
	}

	_instanceMaterial = None;
	mark<engine::acs::ChangeKind::eValue>();
}
