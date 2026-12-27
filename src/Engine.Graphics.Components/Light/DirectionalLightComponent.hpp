#pragma once

#include <Engine.Serialization/Access/__fwd.hpp>

#include "LightComponent.hpp"

namespace hg {
	class DirectionalLightComponent :
		public InheritMeta<DirectionalLightComponent, LightComponent> {
	public:
		ACCESS_LAYOUT
		ACCESS_STRUCTURE

	public:
		using this_type = DirectionalLightComponent;

		constexpr static ComponentTypeId typeId { "DirectionalLightComponent"_typeId };

	public:
		DirectionalLightComponent(mref<ComponentGuid> guid_, mref<CachedActorPointer> owner_, mref<ptr<HierarchyComponent>> parent_);

		DirectionalLightComponent(mref<DirectionalLightComponent> other_) noexcept = default;

		~DirectionalLightComponent() override;

	private:
	public:
		math::fvec3 _luminance;
		math::Rotator _direction;

	public:
		[[nodiscard]] ref<const math::fvec3> getLuminance() const noexcept;
		void setLuminance(ref<const math::fvec3> luminance_) noexcept;

		[[nodiscard]] ref<const math::Rotator> getDirection() const noexcept;
		void setDirection(ref<const math::Rotator> direction_) noexcept;
	};
}