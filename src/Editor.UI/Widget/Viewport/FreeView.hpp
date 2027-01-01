#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::graphics::scene {
	class SceneView;
}

namespace hg::engine::reflow {
	/** The view a viewport flies through the scene with. It belongs to the viewport, not to the level. */
	class FreeView {
	public:
		using this_type = FreeView;

		struct Controls {
			bool forward : 1 = false;
			bool left : 1 = false;
			bool backward : 1 = false;
			bool right : 1 = false;
			bool up : 1 = false;
			bool down : 1 = false;
			bool boost : 1 = false;
		};

	private:
		math::Location _location { 0.F, 0.F, -5.F };
		math::Rotator _rotator { 0.F, 0.F, 0.F };
		/* vertical, in degrees */
		float _fov = 70.F;
		float _nearPlane = 0.5F;
		float _farPlane = 48.F;

	public:
		void fly(const Controls controls_, const float seconds_);

		/** Turns by `yaw_` and `pitch_` radians. */
		void look(const float yaw_, const float pitch_);

		/** Shows what is between the distances; needs `0 < near_ < far_`, both finite. */
		void setClipPlanes(const float near_, const float far_);

	public:
		[[nodiscard]] ref<const math::Location> location() const noexcept;

		[[nodiscard]] ref<const math::Rotator> rotator() const noexcept;

		[[nodiscard]] float nearPlane() const noexcept;

		[[nodiscard]] float farPlane() const noexcept;

		void applyTo(ref<graphics::scene::SceneView> view_, const float aspectRatio_) const;
	};
}
