#pragma once

#include <Engine.Serialization/Access/__fwd.hpp>

#include "LightComponent.hpp"

namespace hg {
	class PointLightComponent :
		public InheritMeta<PointLightComponent, LightComponent> {
	public:
		ACCESS_LAYOUT
		ACCESS_STRUCTURE

	public:
		using this_type = PointLightComponent;

		constexpr static ComponentTypeId typeId { "PointLightComponent"_typeId };

	public:
		PointLightComponent(mref<ComponentGuid> guid_, mref<CachedActorPointer> owner_, mref<ptr<HierarchyComponent>> parent_);

		PointLightComponent(mref<PointLightComponent> other_) noexcept = default;

		~PointLightComponent() override;

	private:
	public:
		f32 _distanceLimit;
		math::fvec3 _luminance;

	public:
		[[nodiscard]] f32 getDistanceLimit() const noexcept;
		void setDistanceLimit(f32 distanceLimit_) noexcept;

		[[nodiscard]] ref<const math::fvec3> getLuminance() const noexcept;
		void setLuminance(ref<const math::fvec3> luminance_) noexcept;
	};
}