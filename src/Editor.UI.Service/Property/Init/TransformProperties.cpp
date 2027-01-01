#include "TransformProperties.hpp"

/**/

#include <Engine.Reflow.Uikit/UikitComponentNames.hpp>

#include "AxisValues.hpp"
#include "../PropertyFields.hpp"
#include "../PropertyRows.hpp"
#include "../PropertyService.hpp"

import Editor.UI;
import Engine.ACS;
import Engine.Common;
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
	template <class Read_>
	[[nodiscard]] auto readRoot(Read_ read_);

	void writeTransform(ref<HierarchyComponent> component_, ref<const Transform> next_, const bool jump_);

	[[nodiscard]] sptr<Widget> makeGlobalRows(ref<const PropertyContext> context_);

	[[nodiscard]] sptr<Widget> makeLocalRows(ref<const PropertyContext> context_);
}

namespace hg::editor::ui::service {
	bool isTransformSection(const StringView section_) {
		return section_ == globalTransformSection || section_ == localTransformSection;
	}

	void registerTransformProperties(ref<PropertyService> service_) {
		service_.registerProperty(
			{
				.debugName = "Actor :: Transform",
				.section = String { globalTransformSection },
				.selector = [](Property::selector_fn_arg data_) {
					return data_.is<nmpt<const Actor>>() &&
						data_.as<nmpt<const Actor>>()->getRootComponent().has_value();
				},
				.view = &makeGlobalRows
			}
		);

		service_.registerProperty(
			{
				.debugName = "Component :: Transform",
				.section = String { localTransformSection },
				.selector = [](Property::selector_fn_arg data_) {
					return data_.is<nmpt<const HierarchyComponent>>() &&
						data_.as<nmpt<const HierarchyComponent>>() != nullptr;
				},
				.view = &makeLocalRows
			}
		);
	}
}

/**/

namespace {
	template <class Read_>
	auto readRoot(Read_ read_) {
		return [read_](ref<const Actor> actor_) -> Opt<math::dvec3> {
			const auto root = actor_.getRootComponent();
			if (not root.has_value()) {
				return None;
			}

			return SomeVal<math::dvec3>(read_(*root));
		};
	}

	void writeTransform(ref<HierarchyComponent> component_, ref<const Transform> next_, const bool jump_) {
		if (jump_) {
			component_.teleportTo(next_);

		} else {
			component_.setLocalTransform(next_);
		}
	}

	sptr<Widget> makeGlobalRows(ref<const PropertyContext> context_) {
		auto rows = makeRows();

		const auto position = uikit::makeInputVec(3u);
		bindVector<Actor>(
			*position,
			context_.target,
			readRoot([](ref<const HierarchyComponent> root_) {
				return math::dvec3 { root_.getUniverseLocation().into() };
			}),
			[](ref<Actor> actor_, const u32 axis_, const f64 value_, const bool jump_) {
				auto root = actor_.getRootComponent();
				if (not root.has_value()) {
					return;
				}

				auto next = root->getLocalTransform();
				setAxis(next.location(), axis_, value_);
				writeTransform(*root, next, jump_);
			}
		);
		rows->addChild(makeVectorRow(context_, "Position", position));

		/**/

		const auto rotation = uikit::makeInputVec(3u, "°");
		bindField<Actor>(
			*rotation,
			context_.target,
			readRoot([](ref<const HierarchyComponent> root_) { return toDegrees(root_.getUniverseRotator().euler()); })
		);
		const auto rotationRow = makeVectorRow(context_, "Rotation", rotation);
		explain(context_, rotationRow, "The rotation in the world. Change it under Local Transform.");
		rows->addChild(rotationRow);

		return rows;
	}

	sptr<Widget> makeLocalRows(ref<const PropertyContext> context_) {
		auto rows = makeRows();

		const auto position = uikit::makeInputVec(3u);
		bindVector<HierarchyComponent>(
			*position,
			context_.target,
			[](ref<const HierarchyComponent> component_) {
				return math::dvec3 { component_.getLocalTransform().location().into() };
			},
			[](ref<HierarchyComponent> component_, const u32 axis_, const f64 value_, const bool jump_) {
				auto next = component_.getLocalTransform();
				setAxis(next.location(), axis_, value_);
				writeTransform(component_, next, jump_);
			}
		);
		rows->addChild(makeVectorRow(context_, "Position", position));

		/**/

		const auto rotation = uikit::makeInputVec(3u, "°");
		bindVector<HierarchyComponent>(
			*rotation,
			context_.target,
			[](ref<const HierarchyComponent> component_) {
				return toDegrees(component_.getLocalTransform().rotator().euler());
			},
			[](ref<HierarchyComponent> component_, const u32 axis_, const f64 value_, const bool jump_) {
				auto next = component_.getLocalTransform();
				setAxis(next.rotator(), axis_, toRadians(value_));
				writeTransform(component_, next, jump_);
			}
		);
		rows->addChild(makeVectorRow(context_, "Rotation", rotation));

		/**/

		const auto scale = uikit::makeInputVec(
			3u,
			{},
			makeIcon("kit.link", uikit::UikitComponentNames::vectorLinkIcon, *rows)
		);
		bindVector<HierarchyComponent>(
			*scale,
			context_.target,
			[](ref<const HierarchyComponent> component_) {
				return math::dvec3 { component_.getLocalTransform().scale() };
			},
			[](ref<HierarchyComponent> component_, const u32 axis_, const f64 value_, const bool jump_) {
				auto next = component_.getLocalTransform();
				setAxis(next.scale(), axis_, value_);
				writeTransform(component_, next, jump_);
			}
		);
		rows->addChild(makeVectorRow(context_, "Scale", scale));

		return rows;
	}
}
