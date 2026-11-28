#pragma once

#include <Engine.Serialization/Access/__fwd.hpp>

#include "ShapeGeometryComponent.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Assets.Database;
import Engine.Common;
import Engine.Common.Math;
import Engine.Reflect;
#endif

namespace hg {
	class SphereShapeGeometryComponent final :
		public InheritMeta<SphereShapeGeometryComponent, ShapeGeometryComponent> {
	public:
		ACCESS_LAYOUT
		ACCESS_STRUCTURE

	public:
		using this_type = SphereShapeGeometryComponent;
		using underlying_type = ShapeGeometryComponent;

		constexpr static ComponentTypeId typeId { "SphereShapeGeometryComponent"_typeId };

	public:
		SphereShapeGeometryComponent(
			mref<ComponentGuid> guid_,
			mref<CachedActorPointer> owner_,
			mref<ptr<HierarchyComponent>> parent_
		);

		SphereShapeGeometryComponent(mref<SphereShapeGeometryComponent> other_) noexcept = default;

		~SphereShapeGeometryComponent() override = default;

	private:
		math::Vector1f32 _radius;
		Opt<GraphicsMaterialAssetHandle> _instanceMaterial;

	public:
		[[nodiscard]] ref<const math::Vector1f32> getRadius() const noexcept;

		void setRadius(mref<math::Vector1f32> radius_) noexcept;

		[[nodiscard]] Opt<GraphicsMaterialAssetHandle> getInstanceMaterial() const noexcept;

		void setInstanceMaterial(ref<const GraphicsMaterialAssetHandle> material_);

		void unsetInstanceMaterial();
	};
}
