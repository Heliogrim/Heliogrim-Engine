#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::editor::ui::service {
	/* Rotator stores f32 radians; through f64 an unchanged angle comes back bitwise. */
	[[nodiscard]] inline math::dvec3 toDegrees(ref<const math::fvec3> radians_) {
		return math::dvec3 { radians_ } * (180. / std::numbers::pi_v<f64>);
	}

	[[nodiscard]] inline f32 toRadians(const f64 degrees_) {
		return static_cast<f32>(degrees_ * (std::numbers::pi_v<f64> / 180.));
	}

	/* Exactly three axes: a vector with a w component does not compile. */
	template <class Vector_>
	concept ThreeAxes = requires(ref<Vector_> vector_, f32 value_) {
		vector_.setX(value_);
		vector_.setY(value_);
		vector_.setZ(value_);
	} && not requires(ref<Vector_> vector_, f32 value_) { vector_.setW(value_); };

	template <ThreeAxes Vector_>
	void setAxis(ref<Vector_> vector_, const u32 axis_, const f64 value_) {
		const auto value = static_cast<f32>(value_);
		switch (axis_) {
			case 0u: vector_.setX(value); break;
			case 1u: vector_.setY(value); break;
			case 2u: vector_.setZ(value); break;
			default: ::hg::panic("setAxis: a vector of three axes has no such axis.");
		}
	}

	/* The axes of a rotator are pitch, yaw and roll. */
	inline void setAxis(ref<math::Rotator> rotator_, const u32 axis_, const f32 radians_) {
		switch (axis_) {
			case 0u: rotator_.setPitch(radians_); break;
			case 1u: rotator_.setYaw(radians_); break;
			case 2u: rotator_.setRoll(radians_); break;
			default: ::hg::panic("setAxis: a rotator has no such axis.");
		}
	}
}
