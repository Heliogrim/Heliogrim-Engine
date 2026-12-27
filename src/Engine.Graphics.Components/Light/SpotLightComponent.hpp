#pragma once

#include <Engine.Serialization/Access/__fwd.hpp>

#include "LightComponent.hpp"

namespace hg {
	class SpotLightComponent :
		public InheritMeta<SpotLightComponent, LightComponent> {
	public:
		ACCESS_LAYOUT
		ACCESS_STRUCTURE

	public:
		using this_type = SpotLightComponent;

		constexpr static ComponentTypeId typeId { "SpotLightComponent"_typeId };

	public:
		SpotLightComponent(mref<ComponentGuid> guid_, mref<CachedActorPointer> owner_, mref<ptr<HierarchyComponent>> parent_);

		SpotLightComponent(mref<SpotLightComponent> other_) noexcept = default;

		~SpotLightComponent() override;

	private:
		math::fvec3 _luminance;

	public:
		void setLuminance(ref<const math::fvec3> luminance_) noexcept;

		[[nodiscard]] ref<const math::fvec3> getLuminance() const noexcept;

	private:
		f32 _distanceLimit;

	public:
		void setDistanceLimit(f32 distanceLimit_) noexcept;

		[[nodiscard]] f32 getDistanceLimit() const noexcept;

	private:
		f32 _innerCone;
		f32 _outerCone;

	public:
		void setInnerCone(f32 innerCone_) noexcept;

		[[nodiscard]] f32 getInnerCone() const noexcept;

		void setOuterCone(f32 outerCone_) noexcept;

		[[nodiscard]] f32 getOuterCone() const noexcept;
	};
}
