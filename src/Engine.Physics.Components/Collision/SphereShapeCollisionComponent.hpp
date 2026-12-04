#pragma once

#include <Engine.Serialization/Access/__fwd.hpp>

#include "ShapeCollisionComponent.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common.Math;
import Engine.Reflect;
#endif

namespace hg {
	class SphereShapeCollisionComponent final :
		public InheritMeta<SphereShapeCollisionComponent, ShapeCollisionComponent> {
	public:
		ACCESS_LAYOUT
		ACCESS_STRUCTURE

	public:
		using this_type = SphereShapeCollisionComponent;
		using underlying_type = ShapeCollisionComponent;

		constexpr static ComponentTypeId typeId { "SphereShapeCollisionComponent"_typeId };

	public:
		SphereShapeCollisionComponent(
			mref<ComponentGuid> guid_,
			mref<CachedActorPointer> owner_,
			mref<ptr<HierarchyComponent>> parent_
		);

		SphereShapeCollisionComponent(mref<SphereShapeCollisionComponent> other_) noexcept = default;

		~SphereShapeCollisionComponent() override = default;

	private:
	public:
		struct Settings {
			bool isStatic : 1;
			bool isTrigger : 1;
		} settings;

		math::Vector1f32 radius;
	};
}
