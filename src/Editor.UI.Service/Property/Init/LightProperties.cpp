#include "LightProperties.hpp"

/**/

#include "AxisValues.hpp"
#include "../PropertyFields.hpp"
#include "../PropertyRows.hpp"
#include "../PropertyService.hpp"

import Editor.UI;
import Engine.ACS;
import Engine.Common;
import Engine.Graphics.Components;
import Engine.Reflect;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import Heliogrim;
import std;

using namespace hg::editor::ui::service;
using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg::engine;
using namespace hg;

namespace {
	[[nodiscard]] sptr<uikit::InputVec> makeLuminance(const f64 max_);

	template <class Light_>
	[[nodiscard]] math::dvec3 luminanceOf(ref<const Light_> light_);

	template <class Light_>
	void setLuminanceAxis(ref<Light_> light_, const u32 axis_, const f64 value_);

	template <class Light_>
	[[nodiscard]] sptr<Widget> makeDistanceRow(ref<const PropertyContext> context_);

	[[nodiscard]] sptr<Widget> makeDirectionalLightRows(ref<const PropertyContext> context_);

	[[nodiscard]] sptr<Widget> makePointLightRows(ref<const PropertyContext> context_);

	[[nodiscard]] sptr<Widget> makeSpotLightRows(ref<const PropertyContext> context_);
}

namespace hg::editor::ui::service {
	void registerLightProperties(ref<PropertyService> service_) {
		service_.registerProperty(
			{
				.debugName = "Directional Light Component",
				.section = "Directional Light",
				.selector = ComponentTypeId { DirectionalLightComponent::typeId },
				.view = &makeDirectionalLightRows
			}
		);

		service_.registerProperty(
			{
				.debugName = "Point Light Component",
				.section = "Point Light",
				.selector = ComponentTypeId { PointLightComponent::typeId },
				.view = &makePointLightRows
			}
		);

		service_.registerProperty(
			{
				.debugName = "Spot Light Component",
				.section = "Spot Light",
				.selector = ComponentTypeId { SpotLightComponent::typeId },
				.view = &makeSpotLightRows
			}
		);
	}
}

/**/

namespace {
	sptr<uikit::InputVec> makeLuminance(const f64 max_) {
		const auto luminance = uikit::makeInputVec(3u, {}, nullptr, "RGB");
		luminance->setLimits(0., max_);
		return luminance;
	}

	template <class Light_>
	math::dvec3 luminanceOf(ref<const Light_> light_) {
		return math::dvec3 { light_.getLuminance() };
	}

	template <class Light_>
	void setLuminanceAxis(ref<Light_> light_, const u32 axis_, const f64 value_) {
		auto next = light_.getLuminance();
		setAxis(next, axis_, value_);
		light_.setLuminance(next);
	}

	template <class Light_>
	sptr<Widget> makeDistanceRow(ref<const PropertyContext> context_) {
		const auto distance = uikit::makeSliderField("m", uikit::SliderScale::eLog);
		distance->setSpan(math::dvec2 { 0.1, 320. });
		/* The light grid skips a point or spot light whose distance is not above 0 */
		distance->setLimits(0.1, static_cast<f64>(std::numeric_limits<f32>::max()));
		bindField<Light_>(
			*distance,
			context_.target,
			[](ref<const Light_> light_) { return static_cast<f64>(light_.getDistanceLimit()); },
			[](ref<Light_> light_, const f64 value_) { light_.setDistanceLimit(static_cast<f32>(value_)); }
		);
		distance->setDefaultValue(None);
		return uikit::makeFieldRow("Distance", distance);
	}

	sptr<Widget> makeDirectionalLightRows(ref<const PropertyContext> context_) {
		auto rows = makeRows();

		const auto luminance = makeLuminance(1.);
		bindVector<DirectionalLightComponent>(
			*luminance,
			context_.target,
			&luminanceOf<DirectionalLightComponent>,
			&setLuminanceAxis<DirectionalLightComponent>
		);
		rows->addChild(makeVectorRow(context_, "Luminance", luminance));

		/**/

		const auto direction = uikit::makeInputVec(3u, "°");
		bindVector<DirectionalLightComponent>(
			*direction,
			context_.target,
			[](ref<const DirectionalLightComponent> light_) { return toDegrees(light_.getDirection().euler()); },
			[](ref<DirectionalLightComponent> light_, const u32 axis_, const f64 value_) {
				auto next = light_.getDirection();
				setAxis(next, axis_, toRadians(value_));
				light_.setDirection(next);
			}
		);
		rows->addChild(makeVectorRow(context_, "Direction", direction));

		return rows;
	}

	sptr<Widget> makePointLightRows(ref<const PropertyContext> context_) {
		auto rows = makeRows();

		const auto luminance = makeLuminance(255.);
		bindVector<PointLightComponent>(
			*luminance,
			context_.target,
			&luminanceOf<PointLightComponent>,
			&setLuminanceAxis<PointLightComponent>
		);
		rows->addChild(makeVectorRow(context_, "Luminance", luminance));

		/**/

		rows->addChild(makeDistanceRow<PointLightComponent>(context_));

		return rows;
	}

	sptr<Widget> makeSpotLightRows(ref<const PropertyContext> context_) {
		auto rows = makeRows();

		const auto luminance = makeLuminance(255.);
		bindVector<SpotLightComponent>(
			*luminance,
			context_.target,
			&luminanceOf<SpotLightComponent>,
			&setLuminanceAxis<SpotLightComponent>
		);
		rows->addChild(makeVectorRow(context_, "Luminance", luminance));

		/**/

		rows->addChild(makeDistanceRow<SpotLightComponent>(context_));

		/**/

		/* Half angles; the renderer keeps the inner cone within the outer one. */
		const auto addCone = [&](const StringView label_, auto read_, auto write_) {
			const auto cone = uikit::makeInputFloat("°");
			cone->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { 0., 90. });
			bindField<SpotLightComponent>(*cone, context_.target, read_, write_);
			rows->addChild(uikit::makeFieldRow(label_, cone));
		};
		addCone(
			"Inner Cone",
			[](ref<const SpotLightComponent> light_) { return static_cast<f64>(light_.getInnerCone()); },
			[](ref<SpotLightComponent> light_, const f64 value_) { light_.setInnerCone(static_cast<f32>(value_)); }
		);
		addCone(
			"Outer Cone",
			[](ref<const SpotLightComponent> light_) { return static_cast<f64>(light_.getOuterCone()); },
			[](ref<SpotLightComponent> light_, const f64 value_) { light_.setOuterCone(static_cast<f32>(value_)); }
		);

		return rows;
	}
}
