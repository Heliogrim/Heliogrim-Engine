#include "PhysicsProperties.hpp"

/**/

#include "../PropertyFields.hpp"
#include "../PropertyRows.hpp"
#include "../PropertyService.hpp"

import Editor.UI;
import Engine.ACS;
import Engine.Common;
import Engine.Physics.Components;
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
	[[nodiscard]] sptr<Widget> makeBoxRows(ref<const PropertyContext> context_);
}

namespace hg::editor::ui::service {
	void registerPhysicsProperties(ref<PropertyService> service_) {
		service_.registerProperty(
			{
				.debugName = "Box Shape Collision :: Physics",
				.section = "Box Collision",
				.selector = ComponentTypeId { BoxShapeCollisionComponent::typeId },
				.view = &makeBoxRows
			}
		);
	}
}

/**/

namespace {
	sptr<Widget> makeBoxRows(ref<const PropertyContext> context_) {
		auto rows = makeRows();

		const auto extent = uikit::makeInputVec(3u);
		bindField<BoxShapeCollisionComponent>(
			*extent,
			context_.target,
			[](ref<const BoxShapeCollisionComponent> subject_) {
				return math::dvec3 {
					static_cast<f64>(subject_.extent.x),
					static_cast<f64>(subject_.extent.y),
					static_cast<f64>(subject_.extent.z)
				};
			}
		);
		const auto extentRow = uikit::makeFieldRow("Extent", extent);
		explain(context_, extentRow, "The collision shape keeps the size it was created with.");
		rows->addChild(extentRow);

		const auto simulation = uikit::makeInputSegment(Vector<String> { "Static", "Dynamic" });
		bindField<BoxShapeCollisionComponent>(
			*simulation,
			context_.target,
			[](ref<const BoxShapeCollisionComponent> subject_) { return subject_.settings.isStatic ? 0u : 1u; },
			[](ref<BoxShapeCollisionComponent> subject_, const u32 value_) {
				subject_.settings.isStatic = value_ == 0u;
			}
		);
		const auto simulationRow = uikit::makeFieldRow("Simulation", simulation);
		explain(context_, simulationRow, "Has no effect yet.");
		rows->addChild(simulationRow);

		const auto trigger = uikit::makeInputCheckbox(uikit::CheckboxStyle::eLamp);
		bindField<BoxShapeCollisionComponent>(
			*trigger,
			context_.target,
			[](ref<const BoxShapeCollisionComponent> subject_) { return subject_.settings.isTrigger; },
			[](ref<BoxShapeCollisionComponent> subject_, const bool value_) { subject_.settings.isTrigger = value_; }
		);
		const auto triggerRow = uikit::makeFieldRow("Trigger", trigger);
		explain(context_, triggerRow, "Has no effect yet.");
		rows->addChild(triggerRow);

		return rows;
	}
}
