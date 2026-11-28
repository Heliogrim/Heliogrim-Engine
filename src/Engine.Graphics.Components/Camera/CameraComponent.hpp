#pragma once

#include <Engine.Serialization/Access/__fwd.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Common.Math;
import Engine.Graphics;
#endif

namespace hg {
	class CameraComponent :
		public InheritMeta<CameraComponent, SceneComponent> {
	public:
		ACCESS_LAYOUT
		ACCESS_STRUCTURE

	public:
		using this_type = CameraComponent;
		using underlying_type = SceneComponent;

		using CameraProjectMode = ::hg::engine::graphics::CameraProjectionMode;
		using CameraViewMode = ::hg::engine::graphics::CameraViewMode;

		constexpr static ComponentTypeId typeId { "CameraComponent"_typeId };

	public:
		CameraComponent(
			mref<ComponentGuid> guid_,
			mref<CachedActorPointer> owner_,
			mref<ptr<HierarchyComponent>> parent_
		);

		CameraComponent(mref<CameraComponent> other_) noexcept = default;

		~CameraComponent() override;

	private:
		float _fov;

	public:
		[[nodiscard]] float getFov() const noexcept;

		void setFov(float fov_);

	private:
		float _aspectRation;
		bool _lockedAspect;

	public:
		[[nodiscard]] float getAspectRatio() const noexcept;

		void setAspectRatio(float aspectRatio_);

		[[nodiscard]] bool isAspectLocked() const noexcept;

		void lockAspectRatio(bool lock_ = true);

	private:
		bool _visibleFrustum;

	public:
		[[nodiscard]] bool isFrustumVisible() const noexcept;

		void setFrustumVisible(bool visible_);

	private:
		math::vec3 _offset;

	public:
		[[nodiscard]] cref<math::vec3> offset() const noexcept;

		void setOffset(cref<math::vec3> offset_);

	private:
		CameraProjectMode _projectMode;
		CameraViewMode _viewMode;

	public:
		[[nodiscard]] CameraProjectMode getProjectMode() const noexcept;

		void setProjectMode(CameraProjectMode mode_);

		[[nodiscard]] CameraViewMode getViewMode() const noexcept;

		void setViewMode(CameraViewMode mode_);
	};
}