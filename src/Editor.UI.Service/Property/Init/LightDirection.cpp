#include "LightDirection.hpp"

/**/

#include "LightAngles.hpp"
#include "../PropertyFields.hpp"
#include "../PropertySubject.hpp"

import Engine.ACS;
import Engine.Common;
import Engine.Graphics.Components;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import Heliogrim;
import std;

using namespace hg::editor::ui::service;
using namespace hg::engine::reflow;
using namespace hg::engine;
using namespace hg;

namespace {
	/* The light holds f32, which would show 142 as 142.00001 */
	[[nodiscard]] f64 roundedAngle(const f64 degrees_);
}

namespace hg::editor::ui::service {
	math::dvec2 lightAnglesOf(ref<const math::Rotator> rotator_) {
		const auto pitch = static_cast<f64>(rotator_.pitch());
		const auto yaw = static_cast<f64>(rotator_.yaw());
		const auto roll = static_cast<f64>(rotator_.roll());

		/* Rx(pitch) * Ry(yaw) * Rz(roll) * up */
		const auto sun = math::dvec3 {
			-std::cos(yaw) * std::sin(roll),
			std::cos(pitch) * std::cos(roll) - std::sin(pitch) * std::sin(yaw) * std::sin(roll),
			std::sin(pitch) * std::cos(roll) + std::cos(pitch) * std::sin(yaw) * std::sin(roll)
		};

		const auto angles = uikit::anglesOf(sun);
		const auto elevation = roundedAngle(angles.y);
		/* anglesOf knows a pole only exactly, a f32 rotator misses it by its rounding */
		const auto azimuth = std::abs(elevation) == 90. ? 0. : uikit::wrappedAzimuth(roundedAngle(angles.x));

		return math::dvec2 { azimuth, elevation };
	}

	math::Rotator lightRotatorOf(ref<const math::dvec2> angles_) {
		/* Exact at the poles, without a trace of the azimuth */
		if (angles_.y == 90.) {
			return math::Rotator { 0.F, 0.F, 0.F };
		}

		if (angles_.y == -90.) {
			return math::Rotator { math::pi_f, 0.F, 0.F };
		}

		const auto sun = uikit::directionOf(angles_);
		return math::Rotator {
			static_cast<f32>(std::atan2(sun.z, sun.y)),
			0.F,
			static_cast<f32>(-std::asin(std::clamp(sun.x, -1., 1.)))
		};
	}

	void bindLightDirection(ref<uikit::DirectionField> field_, ref<const sptr<PropertyTarget>> target_) {
		/* What the field shows, and what it showed when the edit began */
		auto shown = make_sptr<LightAngles>();
		auto start = make_sptr<LightAngles>();

		/* Both are stored by the target and the field, so neither is owned */
		auto* const target = target_.get();
		auto* const field = std::addressof(field_);

		bindField<DirectionalLightComponent>(
			field_,
			target_,
			[shown, start, target, field](ref<const DirectionalLightComponent> light_) {
				const auto key = target->key();
				const auto rotator = light_.getDirection();
				const auto angles = sameSubject(key, shown->key) && rotator == shown->rotator ?
					shown->angles :
					lightAnglesOf(rotator);

				if (not field->isEditing()) {
					*shown = LightAngles { key, rotator, angles };
					*start = *shown;
				}
				return angles;
			},
			[shown, start, target](ref<DirectionalLightComponent> light_, ref<const math::dvec2> angles_) {
				const auto key = target->key();
				/* Back at the start, as by Esc, the light gets its own rotator again */
				const auto rotator = sameSubject(start->key, key) && angles_ == start->angles ?
					start->rotator :
					lightRotatorOf(angles_);

				*shown = LightAngles { key, rotator, angles_ };
				light_.setDirection(rotator);
			},
			&uikit::sameDirection
		);

		const auto fresh = DirectionalLightComponent { ComponentGuid {}, CachedActorPointer {}, nullptr };
		field_.setDefaultValue(lightAnglesOf(fresh.getDirection()));

		/* Runs after the reset of the field: the light decides what is shown again */
		target_->addReset(
			[shown](ref<const PropertyTarget>) {
				*shown = {};
				return false;
			}
		);
	}
}

/**/

namespace {
	f64 roundedAngle(const f64 degrees_) {
		// No negative zero
		return std::round(degrees_ * 1000.) / 1000. + 0.;
	}
}
