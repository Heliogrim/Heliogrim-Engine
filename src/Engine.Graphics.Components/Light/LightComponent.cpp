#include "LightComponent.hpp"

import Engine.Common;
import Engine.Reflect;

using namespace hg;

LightComponent::LightComponent(
	mref<ComponentGuid> guid_,
	mref<ComponentTypeId> typeId_,
	mref<CachedActorPointer> owner_,
	mref<ptr<HierarchyComponent>> parent_
) :
	InheritMeta(::hg::move(guid_), std::move(typeId_), std::move(owner_), std::move(parent_)) {}
