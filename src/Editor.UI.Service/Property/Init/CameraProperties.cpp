#include "CameraProperties.hpp"

/**/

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
	[[nodiscard]] sptr<Widget> makeCameraRows(ref<const PropertyContext> context_);

	[[nodiscard]] sptr<Widget> makeAdvancedRows(ref<const PropertyContext> context_);
}

namespace hg::editor::ui::service {
	void registerCameraProperties(ref<PropertyService> service_) {
		service_.registerProperty(
			{
				.debugName = "Camera Component",
				.section = "Camera",
				.selector = ComponentTypeId { CameraComponent::typeId },
				.view = &makeCameraRows,
				.advanced = AdvancedProperty {
					.count = 3u,
					.hint = "Aspect, ratio lock, offset",
					.view = &makeAdvancedRows
				}
			}
		);
	}
}

/**/

namespace {
	sptr<Widget> makeCameraRows(ref<const PropertyContext> context_) {
		auto rows = makeRows();

		const auto projection = uikit::makeInputSegment(Vector<String> { "Perspective", "Orthographic" });
		bindField<CameraComponent>(
			*projection,
			context_.target,
			[](ref<const CameraComponent> subject_) { return static_cast<u32>(subject_.getProjectMode()); },
			[](ref<CameraComponent> subject_, const u32 value_) {
				subject_.setProjectMode(static_cast<graphics::CameraProjectionMode>(value_));
			}
		);
		rows->addChild(uikit::makeFieldRow("Projection", projection));

		const auto viewMode = uikit::makeInputSegment(Vector<String> { "First Person", "Look At" });
		bindField<CameraComponent>(
			*viewMode,
			context_.target,
			[](ref<const CameraComponent> subject_) { return static_cast<u32>(subject_.getViewMode()); },
			[](ref<CameraComponent> subject_, const u32 value_) {
				subject_.setViewMode(static_cast<graphics::CameraViewMode>(value_));
			}
		);
		rows->addChild(uikit::makeFieldRow("View Mode", viewMode));

		const auto fov = uikit::makeInputFloat("°");
		fov->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { 1., 179. });
		bindField<CameraComponent>(
			*fov,
			context_.target,
			[](ref<const CameraComponent> subject_) { return static_cast<f64>(subject_.getFov()); },
			[](ref<CameraComponent> subject_, const f64 value_) { subject_.setFov(static_cast<f32>(value_)); }
		);
		rows->addChild(uikit::makeFieldRow("Field of View", fov));

		return rows;
	}

	sptr<Widget> makeAdvancedRows(ref<const PropertyContext> context_) {
		auto rows = makeRows();

		const auto aspect = uikit::makeInputFloat();
		bindField<CameraComponent>(
			*aspect,
			context_.target,
			[](ref<const CameraComponent> subject_) { return static_cast<f64>(subject_.getAspectRatio()); }
		);
		/* The viewport sets it, so there is no default. */
		aspect->setDefaultValue(None);
		const auto aspectRow = uikit::makeFieldRow("Aspect", aspect);
		explain(context_, aspectRow, "Set by the viewport.");
		rows->addChild(aspectRow);

		const auto ratioLock = uikit::makeInputCheckbox(uikit::CheckboxStyle::eLamp);
		bindField<CameraComponent>(
			*ratioLock,
			context_.target,
			[](ref<const CameraComponent> subject_) { return subject_.isAspectLocked(); },
			[](ref<CameraComponent> subject_, const bool value_) { subject_.lockAspectRatio(value_); }
		);
		const auto ratioLockRow = uikit::makeFieldRow("Ratio Lock", ratioLock);
		explain(context_, ratioLockRow, "Has no effect yet.");
		rows->addChild(ratioLockRow);

		const auto offset = uikit::makeInputVec(3u);
		bindField<CameraComponent>(
			*offset,
			context_.target,
			[](ref<const CameraComponent> subject_) {
				return math::dvec3 { subject_.offset() };
			}
		);
		const auto offsetRow = makeVectorRow(context_, "Offset", offset);
		explain(context_, offsetRow, "The offset does not move the view yet.");
		rows->addChild(offsetRow);

		return rows;
	}
}
