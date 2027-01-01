module;

module Engine.ACS;

import Engine.Common;

using namespace hg;

// Members of declarations that stay attached to the global module.
extern "C++" {
	SceneComponent::SceneComponent(
		mref<ComponentGuid> guid_,
		mref<ComponentTypeId> typeId_,
		mref<CachedActorPointer> owner_,
		mref<ptr<HierarchyComponent>> parent_
	) :
		InheritMeta(::hg::move(guid_), ::hg::move(typeId_), ::hg::move(owner_), ::hg::move(parent_)) {}

	SceneComponent::~SceneComponent() = default;
}
