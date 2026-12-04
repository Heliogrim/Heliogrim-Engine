#pragma once

#include <Engine.Serialization/Access/__fwd.hpp>

#include "ShapeGeometryComponent.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Assets.Database;
import Engine.Common;
import Engine.Common.Math;
#endif

namespace hg {
	class BoxShapeGeometryComponent final :
		public InheritMeta<BoxShapeGeometryComponent, ShapeGeometryComponent> {
	public:
		ACCESS_LAYOUT
		ACCESS_STRUCTURE

	public:
		using this_type = BoxShapeGeometryComponent;
		using underlying_type = ShapeGeometryComponent;

		constexpr static ComponentTypeId typeId { "BoxShapeGeometryComponent"_typeId };

	public:
		BoxShapeGeometryComponent(
			mref<ComponentGuid> guid_,
			mref<CachedActorPointer> owner_,
			mref<ptr<HierarchyComponent>> parent_
		);

		BoxShapeGeometryComponent(mref<BoxShapeGeometryComponent> other_) noexcept = default;

		~BoxShapeGeometryComponent() override = default;

	private:
		math::Vector3f32 _extent;
		Opt<GraphicsMaterialAssetHandle> _instanceMaterial;

	public:
		[[nodiscard]] ref<const math::Vector3f32> getExtent() const noexcept;

		void setExtent(mref<math::Vector3f32> extent_) noexcept;

		[[nodiscard]] Opt<GraphicsMaterialAssetHandle> getInstanceMaterial() const noexcept;

		void setInstanceMaterial(ref<const GraphicsMaterialAssetHandle> material_);

		void unsetInstanceMaterial();
	};
}
