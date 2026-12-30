/**/

#include "PropertyServiceInit.hpp"

/**/

#include <Editor.UI.Theme/EditorTokens.hpp>
#include <Engine.Common/__macro.hpp>
#include <Engine.Common/String/Utf8String.hpp>

#include "PropertyFields.hpp"
#include "PropertyService.hpp"

import Editor.UI;
import Engine.ACS;
import Engine.Assets;
import Engine.Assets.Database;
import Engine.Assets.System;
import Engine.Assets.Type;
import Engine.Common;
import Engine.Core;
import Engine.Graphics.Components;
import Engine.Logging;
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
	/** Field read of the root the actor has now; no value without one. */
	template <class Read_>
	[[nodiscard]] auto readRoot(Read_ read_) {
		return [read_](ref<const Actor> actor_) -> Opt<f64> {
			const auto root = actor_.getRootComponent();
			if (not root.has_value()) {
				return None;
			}

			return SomeVal<f64>(read_(*root));
		};
	}

	template <class Write_>
	[[nodiscard]] auto writeRoot(Write_ write_) {
		return [write_](ref<Actor> actor_, const f64 value_, const bool jump_) {
			auto root = actor_.getRootComponent();
			if (root.has_value()) {
				write_(*root, value_, jump_);
			}
		};
	}

	void writeTransform(ref<HierarchyComponent> component_, ref<const Transform> next_, const bool jump_);

	/**/

	/* What an asset text depends on; a rename of a loaded asset shows only once one of these changes. */
	struct AssetState {
		[[nodiscard]] bool operator==(ref<const AssetState>) const = default;

		AssetGuid guid {};
		bool valid = false;
		bool loaded = false;
	};

	[[nodiscard]] AssetState stateOf(ref<const AssetHandle> handle_);

	[[nodiscard]] String guidOrEmpty(ref<const AssetState> state_);

	template <class Handle_>
	[[nodiscard]] String nameOrGuid(ref<const AssetState> state_);

	/**/

	[[nodiscard]] u16 materialSlotCount(ref<const StaticGeometryComponent> component_);

	[[nodiscard]] sptr<Widget> makeMaterialSlot(ref<const sptr<PropertyTarget>> target_, const u16 index_);

	/**/

	/** Item title: the asset name, else its storage url; falls back to the guid when the url is not valid UTF-8. */
	[[nodiscard]] String assetTitle(const StringView name_, ref<const assets::AssetReferenceUrl> url_, ref<const AssetGuid> guid_);

	/** Lists the assets of Asset_ and writes the picked one to the subject the menu was opened for. */
	template <class Asset_, class Write_>
	void bindAssetMenu(ref<InputSelect> input_, ref<const sptr<PropertyTarget>> target_, Write_ write_);
}

void service::initPropertyService(ref<PropertyService> service_) {

	service_.registerProperty(
		{
			.debugName = "Actor :: Transform",
			.section = "Global Transform",
			.selector = [](Property::selector_fn_arg data_) {
				return data_.is<nmpt<const Actor>>() && data_.as<nmpt<const Actor>>()->getRootComponent().has_value();
			},
			.view = [](ref<const PropertyContext> context_) -> sptr<Widget> {
				const auto& target_ = context_.target;
				auto grid = make_sptr<uikit::UniformGridLayout>();

				grid->set<attr::BoxLayout::widthGrow>(1.F);
				grid->set<attr::GridCell::cellMinHeight>(
					{ ReflowUnitType::eAbsolute, editorTokens.size.fieldHostHeight }
				);
				grid->set<attr::GridCell::cellMaxHeight>(
					{ ReflowUnitType::eAbsolute, editorTokens.size.fieldHostHeight }
				);
				grid->set<attr::GridCell::cellMinWidth>(
					{ ReflowUnitType::eRelative, 1.F / 4.F }
				);
				grid->set<attr::GridCell::cellMaxWidth>(
					{ ReflowUnitType::eRelative, 1.F / 4.F }
				);

				/**/

				auto posLabel = make_sptr<uikit::Text>();
				posLabel->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
				posLabel->setText("Position");

				auto inputPosX = uikit::makeInputFloat();
				inputPosX->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
				bindField<Actor>(
					*inputPosX,
					target_,
					readRoot([](ref<const HierarchyComponent> root_) { return root_.getUniverseLocation().into().x; }),
					writeRoot([](ref<HierarchyComponent> root_, const f64 value_, const bool jump_) {
						auto next = root_.getLocalTransform();
						next.location().setX(static_cast<f32>(value_));
						writeTransform(root_, next, jump_);
					})
				);

				auto inputPosY = uikit::makeInputFloat();
				inputPosY->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
				bindField<Actor>(
					*inputPosY,
					target_,
					readRoot([](ref<const HierarchyComponent> root_) { return root_.getUniverseLocation().into().y; }),
					writeRoot([](ref<HierarchyComponent> root_, const f64 value_, const bool jump_) {
						auto next = root_.getLocalTransform();
						next.location().setY(static_cast<f32>(value_));
						writeTransform(root_, next, jump_);
					})
				);

				auto inputPosZ = uikit::makeInputFloat();
				inputPosZ->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
				bindField<Actor>(
					*inputPosZ,
					target_,
					readRoot([](ref<const HierarchyComponent> root_) { return root_.getUniverseLocation().into().z; }),
					writeRoot([](ref<HierarchyComponent> root_, const f64 value_, const bool jump_) {
						auto next = root_.getLocalTransform();
						next.location().setZ(static_cast<f32>(value_));
						writeTransform(root_, next, jump_);
					})
				);

				grid->addChild(hg::move(posLabel));
				for (auto&& item : { inputPosX, inputPosY, inputPosZ }) {
					grid->addChild(hg::move(item));
				}

				/**/

				auto rotLabel = make_sptr<uikit::Text>();
				rotLabel->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
				rotLabel->setText("Rotation");

				auto inputRotX = uikit::makeInputFloat();
				inputRotX->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
				bindField<Actor>(
					*inputRotX,
					target_,
					readRoot([](ref<const HierarchyComponent> root_) { return root_.getUniverseRotator().euler().x; })
				);

				auto inputRotY = uikit::makeInputFloat();
				inputRotY->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
				bindField<Actor>(
					*inputRotY,
					target_,
					readRoot([](ref<const HierarchyComponent> root_) { return root_.getUniverseRotator().euler().y; })
				);

				auto inputRotZ = uikit::makeInputFloat();
				inputRotZ->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
				bindField<Actor>(
					*inputRotZ,
					target_,
					readRoot([](ref<const HierarchyComponent> root_) { return root_.getUniverseRotator().euler().z; })
				);

				grid->addChild(hg::move(rotLabel));
				for (auto&& item : { inputRotX, inputRotY, inputRotZ }) {
					grid->addChild(hg::move(item));
				}

				/**/

				return grid;
			}
		}
	);

	service_.registerProperty(
		{
			.debugName = "Component :: Transform",
			.section = "Local Transform",
			.selector = [](Property::selector_fn_arg data_) {
				return data_.is<nmpt<const HierarchyComponent>>() && data_.as<nmpt<const HierarchyComponent>>() != nullptr;
			},
			.view = [](ref<const PropertyContext> context_) -> sptr<Widget> {
				const auto& target_ = context_.target;
				auto grid = make_sptr<uikit::UniformGridLayout>();

				grid->set<attr::BoxLayout::widthGrow>(1.F);
				grid->set<attr::GridCell::cellMinHeight>(
					{ ReflowUnitType::eAbsolute, editorTokens.size.fieldHostHeight }
				);
				grid->set<attr::GridCell::cellMaxHeight>(
					{ ReflowUnitType::eAbsolute, editorTokens.size.fieldHostHeight }
				);
				grid->set<attr::GridCell::cellMinWidth>(
					{ ReflowUnitType::eRelative, 1.F / 4.F }
				);
				grid->set<attr::GridCell::cellMaxWidth>(
					{ ReflowUnitType::eRelative, 1.F / 4.F }
				);

				auto posLabel = make_sptr<uikit::Text>();
				posLabel->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
				posLabel->setText("Position");

				auto inputPosX = uikit::makeInputFloat();
				inputPosX->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
				bindField<HierarchyComponent>(
					*inputPosX,
					target_,
					[](ref<const HierarchyComponent> component_) -> f64 { return static_cast<f64>(component_.getLocalTransform().location().into().x); },
					[](ref<HierarchyComponent> component_, const f64 value_, const bool jump_) {
						auto next = component_.getLocalTransform();
						next.location().setX(static_cast<f32>(value_));
						writeTransform(component_, next, jump_);
					}
				);

				auto inputPosY = uikit::makeInputFloat();
				inputPosY->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
				bindField<HierarchyComponent>(
					*inputPosY,
					target_,
					[](ref<const HierarchyComponent> component_) -> f64 { return static_cast<f64>(component_.getLocalTransform().location().into().y); },
					[](ref<HierarchyComponent> component_, const f64 value_, const bool jump_) {
						auto next = component_.getLocalTransform();
						next.location().setY(static_cast<f32>(value_));
						writeTransform(component_, next, jump_);
					}
				);

				auto inputPosZ = uikit::makeInputFloat();
				inputPosZ->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
				bindField<HierarchyComponent>(
					*inputPosZ,
					target_,
					[](ref<const HierarchyComponent> component_) -> f64 { return static_cast<f64>(component_.getLocalTransform().location().into().z); },
					[](ref<HierarchyComponent> component_, const f64 value_, const bool jump_) {
						auto next = component_.getLocalTransform();
						next.location().setZ(static_cast<f32>(value_));
						writeTransform(component_, next, jump_);
					}
				);

				grid->addChild(hg::move(posLabel));
				for (auto&& item : { inputPosX, inputPosY, inputPosZ }) {
					grid->addChild(hg::move(item));
				}

				/**/

				auto rotLabel = make_sptr<uikit::Text>();
				rotLabel->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
				rotLabel->setText("Rotation");

				auto inputRotX = uikit::makeInputFloat();
				inputRotX->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
				bindField<HierarchyComponent>(
					*inputRotX,
					target_,
					[](ref<const HierarchyComponent> component_) -> f64 { return static_cast<f64>(component_.getLocalTransform().rotator().euler().x); },
					[](ref<HierarchyComponent> component_, const f64 value_, const bool jump_) {
						auto next = component_.getLocalTransform();
						next.rotator().setPitch(static_cast<f32>(value_));
						writeTransform(component_, next, jump_);
					}
				);

				auto inputRotY = uikit::makeInputFloat();
				inputRotY->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
				bindField<HierarchyComponent>(
					*inputRotY,
					target_,
					[](ref<const HierarchyComponent> component_) -> f64 { return static_cast<f64>(component_.getLocalTransform().rotator().euler().y); },
					[](ref<HierarchyComponent> component_, const f64 value_, const bool jump_) {
						auto next = component_.getLocalTransform();
						next.rotator().setYaw(static_cast<f32>(value_));
						writeTransform(component_, next, jump_);
					}
				);

				auto inputRotZ = uikit::makeInputFloat();
				inputRotZ->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
				bindField<HierarchyComponent>(
					*inputRotZ,
					target_,
					[](ref<const HierarchyComponent> component_) -> f64 { return static_cast<f64>(component_.getLocalTransform().rotator().euler().z); },
					[](ref<HierarchyComponent> component_, const f64 value_, const bool jump_) {
						auto next = component_.getLocalTransform();
						next.rotator().setRoll(static_cast<f32>(value_));
						writeTransform(component_, next, jump_);
					}
				);

				grid->addChild(hg::move(rotLabel));
				for (auto&& item : { inputRotX, inputRotY, inputRotZ }) {
					grid->addChild(hg::move(item));
				}

				/**/

				auto scaleLabel = make_sptr<uikit::Text>();
				scaleLabel->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
				scaleLabel->setText("Scale");

				auto inputScaleX = uikit::makeInputFloat();
				inputScaleX->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
				bindField<HierarchyComponent>(
					*inputScaleX,
					target_,
					[](ref<const HierarchyComponent> component_) -> f64 { return static_cast<f64>(component_.getLocalTransform().scale().x); },
					[](ref<HierarchyComponent> component_, const f64 value_, const bool jump_) {
						auto next = component_.getLocalTransform();
						next.scale().setX(static_cast<f32>(value_));
						writeTransform(component_, next, jump_);
					}
				);

				auto inputScaleY = uikit::makeInputFloat();
				inputScaleY->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
				bindField<HierarchyComponent>(
					*inputScaleY,
					target_,
					[](ref<const HierarchyComponent> component_) -> f64 { return static_cast<f64>(component_.getLocalTransform().scale().y); },
					[](ref<HierarchyComponent> component_, const f64 value_, const bool jump_) {
						auto next = component_.getLocalTransform();
						next.scale().setY(static_cast<f32>(value_));
						writeTransform(component_, next, jump_);
					}
				);

				auto inputScaleZ = uikit::makeInputFloat();
				inputScaleZ->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
				bindField<HierarchyComponent>(
					*inputScaleZ,
					target_,
					[](ref<const HierarchyComponent> component_) -> f64 { return static_cast<f64>(component_.getLocalTransform().scale().z); },
					[](ref<HierarchyComponent> component_, const f64 value_, const bool jump_) {
						auto next = component_.getLocalTransform();
						next.scale().setZ(static_cast<f32>(value_));
						writeTransform(component_, next, jump_);
					}
				);

				grid->addChild(hg::move(scaleLabel));
				for (auto&& item : { inputScaleX, inputScaleY, inputScaleZ }) {
					grid->addChild(hg::move(item));
				}

				/**/

				return grid;
			}
		}
	);

	service_.registerProperty(
		{
			.debugName = "Camera Component",
			.section = "Camera",
			.selector = [](Property::selector_fn_arg data_) {
				return data_.is<nmpt<const HierarchyComponent>>() && data_.as<nmpt<const HierarchyComponent>>() != nullptr &&
					IsType<CameraComponent>(*data_.as<nmpt<const HierarchyComponent>>());
			},
			.view = [](ref<const PropertyContext> context_) -> sptr<Widget> {
				const auto& target_ = context_.target;
				auto list = make_sptr<uikit::VerticalLayout>();
				list->set<attr::BoxLayout::widthGrow>(1.F);

				/**/

				{
					auto row = make_sptr<uikit::HorizontalLayout>();
					row->set<attr::BoxLayout::widthGrow>(1.F);
					row->set<attr::FlexLayout::justify>(
						ReflowSpacing::eSpaceBetween
					);

					auto label = make_sptr<uikit::Text>();
					label->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
					label->setText("Aspect");

					auto input = uikit::makeInputFloat();
					input->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					bindField<CameraComponent>(
						*input,
						target_,
						[](ref<const CameraComponent> subject_) { return static_cast<f64>(subject_.getAspectRatio()); }
					);

					row->addChild(hg::move(label));
					row->addChild(hg::move(input));

					list->addChild(hg::move(row));
				}

				/**/

				{
					auto row = make_sptr<uikit::HorizontalLayout>();
					row->set<attr::BoxLayout::widthGrow>(1.F);
					row->set<attr::FlexLayout::justify>(
						ReflowSpacing::eSpaceBetween
					);

					auto label = make_sptr<uikit::Text>();
					label->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
					label->setText("Ratio Lock");

					auto active = make_sptr<uikit::Text>();
					active->setText("Locked");

					auto inactive = make_sptr<uikit::Text>();
					inactive->setText("Free");

					auto input = uikit::makeInputToggle(::hg::move(active), ::hg::move(inactive), false);
					bindField<CameraComponent>(
						*input,
						target_,
						[](ref<const CameraComponent> subject_) { return subject_.isAspectLocked(); },
						[](ref<CameraComponent> subject_, const bool value_) {
							subject_.lockAspectRatio(value_);
						}
					);

					auto box = make_sptr<uikit::BoxLayout>();
					box->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					box->setChild(::hg::move(input));

					row->addChild(hg::move(label));
					row->addChild(hg::move(box));

					list->addChild(hg::move(row));
				}

				/**/

				{
					auto grid = make_sptr<uikit::UniformGridLayout>();

					grid->set<attr::BoxLayout::widthGrow>(1.F);
					grid->set<attr::GridCell::cellMinHeight>(
						{ ReflowUnitType::eAbsolute, editorTokens.size.fieldHostHeight }
					);
					grid->set<attr::GridCell::cellMaxHeight>(
						{ ReflowUnitType::eAbsolute, editorTokens.size.fieldHostHeight }
					);
					grid->set<attr::GridCell::cellMinWidth>(
						{ ReflowUnitType::eRelative, 1.F / 4.F }
					);
					grid->set<attr::GridCell::cellMaxWidth>(
						{ ReflowUnitType::eRelative, 1.F / 4.F }
					);

					auto label = make_sptr<uikit::Text>();
					label->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
					label->setText("Offset");

					auto inputX = uikit::makeInputFloat();
					inputX->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					bindField<CameraComponent>(
						*inputX,
						target_,
						[](ref<const CameraComponent> subject_) { return static_cast<f64>(subject_.offset().x); }
					);

					auto inputY = uikit::makeInputFloat();
					inputY->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					bindField<CameraComponent>(
						*inputY,
						target_,
						[](ref<const CameraComponent> subject_) { return static_cast<f64>(subject_.offset().y); }
					);

					auto inputZ = uikit::makeInputFloat();
					inputZ->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					bindField<CameraComponent>(
						*inputZ,
						target_,
						[](ref<const CameraComponent> subject_) { return static_cast<f64>(subject_.offset().z); }
					);

					grid->addChild(hg::move(label));
					for (auto&& item : { inputX, inputY, inputZ }) {
						grid->addChild(hg::move(item));
					}

					list->addChild(hg::move(grid));
				}

				/**/

				{
					auto row = make_sptr<uikit::HorizontalLayout>();
					row->set<attr::BoxLayout::widthGrow>(1.F);
					row->set<attr::FlexLayout::justify>(
						ReflowSpacing::eSpaceBetween
					);

					auto label = make_sptr<uikit::Text>();
					label->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
					label->setText("Projection");

					auto active = make_sptr<uikit::Text>();
					active->setText("Orthographic");

					auto inactive = make_sptr<uikit::Text>();
					inactive->setText("Perspective");

					auto input = uikit::makeInputToggle(::hg::move(active), ::hg::move(inactive), false);
					bindField<CameraComponent>(
						*input,
						target_,
						[](ref<const CameraComponent> subject_) { return subject_.getProjectMode() == graphics::CameraProjectionMode::eOrthographic; },
						[](ref<CameraComponent> subject_, const bool value_) {
							subject_.setProjectMode(
								value_ ?
								graphics::CameraProjectionMode::eOrthographic :
								graphics::CameraProjectionMode::ePerspective
							);
						}
					);

					auto box = make_sptr<uikit::BoxLayout>();
					box->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					box->setChild(::hg::move(input));

					row->addChild(hg::move(label));
					row->addChild(hg::move(box));

					list->addChild(hg::move(row));
				}

				/**/

				{
					auto row = make_sptr<uikit::HorizontalLayout>();
					row->set<attr::BoxLayout::widthGrow>(1.F);
					row->set<attr::FlexLayout::justify>(
						ReflowSpacing::eSpaceBetween
					);

					auto label = make_sptr<uikit::Text>();
					label->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
					label->setText("View Mode");

					auto active = make_sptr<uikit::Text>();
					active->setText("Look At");

					auto inactive = make_sptr<uikit::Text>();
					inactive->setText("First Person");

					auto input = uikit::makeInputToggle(::hg::move(active), ::hg::move(inactive), false);
					bindField<CameraComponent>(
						*input,
						target_,
						[](ref<const CameraComponent> subject_) { return subject_.getViewMode() == graphics::CameraViewMode::eLookAt; },
						[](ref<CameraComponent> subject_, const bool value_) {
							subject_.setViewMode(
								value_ ? graphics::CameraViewMode::eLookAt : graphics::CameraViewMode::eFirstPerson
							);
						}
					);

					auto box = make_sptr<uikit::BoxLayout>();
					box->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					box->setChild(::hg::move(input));

					row->addChild(hg::move(label));
					row->addChild(hg::move(box));

					list->addChild(hg::move(row));
				}

				/**/

				return list;
			}
		}
	);

	service_.registerProperty(
		{
			.debugName = "Directional Light Component :: Lighting",
			.section = "Lighting",
			.selector = [](Property::selector_fn_arg data_) {
				return data_.is<nmpt<const HierarchyComponent>>() && data_.as<nmpt<const HierarchyComponent>>() != nullptr &&
					IsType<DirectionalLightComponent>(*data_.as<nmpt<const HierarchyComponent>>());
			},
			.view = [](ref<const PropertyContext> context_) -> sptr<Widget> {
				const auto& target_ = context_.target;
				auto list = make_sptr<uikit::VerticalLayout>();
				list->set<attr::BoxLayout::widthGrow>(1.F);

				/**/

				{
					auto grid = make_sptr<uikit::UniformGridLayout>();

					grid->set<attr::BoxLayout::widthGrow>(1.F);
					grid->set<attr::GridCell::cellMinHeight>(
						{ ReflowUnitType::eAbsolute, editorTokens.size.fieldHostHeight }
					);
					grid->set<attr::GridCell::cellMaxHeight>(
						{ ReflowUnitType::eAbsolute, editorTokens.size.fieldHostHeight }
					);
					grid->set<attr::GridCell::cellMinWidth>(
						{ ReflowUnitType::eRelative, 1.F / 4.F }
					);
					grid->set<attr::GridCell::cellMaxWidth>(
						{ ReflowUnitType::eRelative, 1.F / 4.F }
					);

					auto label = make_sptr<uikit::Text>();
					label->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
					label->setText("Luminance");

					auto inputR = uikit::makeInputFloat();
					inputR->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					inputR->getDataAttributes().update<attr::InputData::limits>(math::fvec2 { 0.F, 1.F });
					bindField<DirectionalLightComponent>(
						*inputR,
						target_,
						[](ref<const DirectionalLightComponent> subject_) { return static_cast<f64>(subject_.getLuminance().r); },
						[](ref<DirectionalLightComponent> subject_, const f64 value_) {
							auto next = subject_.getLuminance();
							next.setX(static_cast<f32>(value_));
							subject_.setLuminance(next);
						}
					);

					auto inputG = uikit::makeInputFloat();
					inputG->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					inputG->getDataAttributes().update<attr::InputData::limits>(math::fvec2 { 0.F, 1.F });
					bindField<DirectionalLightComponent>(
						*inputG,
						target_,
						[](ref<const DirectionalLightComponent> subject_) { return static_cast<f64>(subject_.getLuminance().g); },
						[](ref<DirectionalLightComponent> subject_, const f64 value_) {
							auto next = subject_.getLuminance();
							next.setY(static_cast<f32>(value_));
							subject_.setLuminance(next);
						}
					);

					auto inputB = uikit::makeInputFloat();
					inputB->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					inputB->getDataAttributes().update<attr::InputData::limits>(math::fvec2 { 0.F, 1.F });
					bindField<DirectionalLightComponent>(
						*inputB,
						target_,
						[](ref<const DirectionalLightComponent> subject_) { return static_cast<f64>(subject_.getLuminance().b); },
						[](ref<DirectionalLightComponent> subject_, const f64 value_) {
							auto next = subject_.getLuminance();
							next.setZ(static_cast<f32>(value_));
							subject_.setLuminance(next);
						}
					);

					grid->addChild(hg::move(label));
					for (auto&& item : { inputR, inputG, inputB }) {
						grid->addChild(hg::move(item));
					}

					list->addChild(hg::move(grid));
				}

				/**/

				{
					auto grid = make_sptr<uikit::UniformGridLayout>();

					grid->set<attr::BoxLayout::widthGrow>(1.F);
					grid->set<attr::GridCell::cellMinHeight>(
						{ ReflowUnitType::eAbsolute, editorTokens.size.fieldHostHeight }
					);
					grid->set<attr::GridCell::cellMaxHeight>(
						{ ReflowUnitType::eAbsolute, editorTokens.size.fieldHostHeight }
					);
					grid->set<attr::GridCell::cellMinWidth>(
						{ ReflowUnitType::eRelative, 1.F / 4.F }
					);
					grid->set<attr::GridCell::cellMaxWidth>(
						{ ReflowUnitType::eRelative, 1.F / 4.F }
					);

					auto label = make_sptr<uikit::Text>();
					label->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
					label->setText("Direction");

					auto inputX = uikit::makeInputFloat();
					inputX->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					bindField<DirectionalLightComponent>(
						*inputX,
						target_,
						[](ref<const DirectionalLightComponent> subject_) { return static_cast<f64>(subject_.getDirection().pitch()); },
						[](ref<DirectionalLightComponent> subject_, const f64 value_) {
							auto next = subject_.getDirection();
							next.setPitch(static_cast<f32>(value_));
							subject_.setDirection(next);
						}
					);

					auto inputY = uikit::makeInputFloat();
					inputY->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					bindField<DirectionalLightComponent>(
						*inputY,
						target_,
						[](ref<const DirectionalLightComponent> subject_) { return static_cast<f64>(subject_.getDirection().yaw()); },
						[](ref<DirectionalLightComponent> subject_, const f64 value_) {
							auto next = subject_.getDirection();
							next.setYaw(static_cast<f32>(value_));
							subject_.setDirection(next);
						}
					);

					auto inputZ = uikit::makeInputFloat();
					inputZ->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					bindField<DirectionalLightComponent>(
						*inputZ,
						target_,
						[](ref<const DirectionalLightComponent> subject_) { return static_cast<f64>(subject_.getDirection().roll()); },
						[](ref<DirectionalLightComponent> subject_, const f64 value_) {
							auto next = subject_.getDirection();
							next.setRoll(static_cast<f32>(value_));
							subject_.setDirection(next);
						}
					);

					grid->addChild(hg::move(label));
					for (auto&& item : { inputX, inputY, inputZ }) {
						grid->addChild(hg::move(item));
					}

					list->addChild(hg::move(grid));
				}

				/**/

				return list;
			}
		}
	);

	service_.registerProperty(
		{
			.debugName = "Point Light Component :: Lighting",
			.section = "Lighting",
			.selector = [](Property::selector_fn_arg data_) {
				return data_.is<nmpt<const HierarchyComponent>>() && data_.as<nmpt<const HierarchyComponent>>() != nullptr &&
					IsType<PointLightComponent>(*data_.as<nmpt<const HierarchyComponent>>());
			},
			.view = [](ref<const PropertyContext> context_) -> sptr<Widget> {
				const auto& target_ = context_.target;
				auto list = make_sptr<uikit::VerticalLayout>();
				list->set<attr::BoxLayout::widthGrow>(1.F);

				/**/

				{
					auto grid = make_sptr<uikit::UniformGridLayout>();

					grid->set<attr::BoxLayout::widthGrow>(1.F);
					grid->set<attr::GridCell::cellMinHeight>(
						{ ReflowUnitType::eAbsolute, editorTokens.size.fieldHostHeight }
					);
					grid->set<attr::GridCell::cellMaxHeight>(
						{ ReflowUnitType::eAbsolute, editorTokens.size.fieldHostHeight }
					);
					grid->set<attr::GridCell::cellMinWidth>(
						{ ReflowUnitType::eRelative, 1.F / 4.F }
					);
					grid->set<attr::GridCell::cellMaxWidth>(
						{ ReflowUnitType::eRelative, 1.F / 4.F }
					);

					auto label = make_sptr<uikit::Text>();
					label->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
					label->setText("Luminance");

					auto inputR = uikit::makeInputFloat();
					inputR->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					inputR->getDataAttributes().update<attr::InputData::limits>(math::fvec2 { 0.F, 255.F });
					bindField<PointLightComponent>(
						*inputR,
						target_,
						[](ref<const PointLightComponent> subject_) { return static_cast<f64>(subject_.getLuminance().r); }
					);

					auto inputG = uikit::makeInputFloat();
					inputG->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					inputG->getDataAttributes().update<attr::InputData::limits>(math::fvec2 { 0.F, 255.F });
					bindField<PointLightComponent>(
						*inputG,
						target_,
						[](ref<const PointLightComponent> subject_) { return static_cast<f64>(subject_.getLuminance().g); }
					);

					auto inputB = uikit::makeInputFloat();
					inputB->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					inputB->getDataAttributes().update<attr::InputData::limits>(math::fvec2 { 0.F, 255.F });
					bindField<PointLightComponent>(
						*inputB,
						target_,
						[](ref<const PointLightComponent> subject_) { return static_cast<f64>(subject_.getLuminance().b); }
					);

					grid->addChild(hg::move(label));
					for (auto&& item : { inputR, inputG, inputB }) {
						grid->addChild(hg::move(item));
					}

					list->addChild(hg::move(grid));
				}

				/**/

				{
					auto row = make_sptr<uikit::HorizontalLayout>();
					row->set<attr::BoxLayout::widthGrow>(1.F);
					row->set<attr::FlexLayout::justify>(
						ReflowSpacing::eSpaceBetween
					);

					auto label = make_sptr<uikit::Text>();
					label->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
					label->setText("Distance");

					auto input = uikit::makeInputFloat();
					input->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					bindField<PointLightComponent>(
						*input,
						target_,
						[](ref<const PointLightComponent> subject_) { return static_cast<f64>(subject_.getDistanceLimit()); }
					);

					row->addChild(hg::move(label));
					row->addChild(hg::move(input));

					list->addChild(hg::move(row));
				}

				/**/

				return list;
			}
		}
	);

	service_.registerProperty(
		{
			.debugName = "Skybox Component :: Geometry",
			.section = "Geometry",
			.selector = [](Property::selector_fn_arg data_) {
				return data_.is<nmpt<const HierarchyComponent>>() && data_.as<nmpt<const HierarchyComponent>>() != nullptr &&
					IsType<SkyboxComponent>(*data_.as<nmpt<const HierarchyComponent>>());
			},
			.view = [](ref<const PropertyContext> context_) -> sptr<Widget> {
				const auto& target_ = context_.target;
				auto list = make_sptr<uikit::VerticalLayout>();
				list->set<attr::BoxLayout::widthGrow>(1.F);

				{
					auto row = make_sptr<uikit::HorizontalLayout>();
					row->set<attr::BoxLayout::widthGrow>(1.F);
					row->set<attr::FlexLayout::justify>(ReflowSpacing::eSpaceBetween);

					auto label = make_sptr<uikit::Text>();
					label->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
					label->setText("Geometry Asset");

					auto input = uikit::makeInputText();
					bindSlot<attr::InputData::value>(
						*input,
						target_->read<SkyboxComponent>(
							[](ref<const SkyboxComponent> subject_) { return stateOf(subject_.getSkyboxGeometry()); }
						) | map(guidOrEmpty)
					);
					input->disable();

					row->addChild(hg::move(label));
					row->addChild(hg::move(input));
					list->addChild(hg::move(row));
				}

				{
					auto grid = make_sptr<uikit::UniformGridLayout>();
					grid->set<attr::BoxLayout::widthGrow>(1.F);
					grid->set<attr::GridCell::cellMinHeight>({ ReflowUnitType::eAbsolute, 40.F });
					grid->set<attr::GridCell::cellMaxHeight>({ ReflowUnitType::eAbsolute, 40.F });
					grid->set<attr::GridCell::cellMinWidth>({ ReflowUnitType::eRelative, 1.F / 3.F });
					grid->set<attr::GridCell::cellMaxWidth>({ ReflowUnitType::eRelative, 1.F / 3.F });

					auto materials = make_sptr<uikit::Text>();
					materials->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
					materials->setText("Materials");

					auto slot = make_sptr<uikit::Text>();
					slot->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
					slot->setText("Slot #1");

					auto input = uikit::makeInputText();
					bindSlot<attr::InputData::value>(
						*input,
						target_->read<SkyboxComponent>(
							[](ref<const SkyboxComponent> subject_) { return stateOf(subject_.getSkyboxMaterial()); }
						) | map(guidOrEmpty)
					);
					input->disable();

					grid->addChild(hg::move(materials));
					grid->addChild(hg::move(slot));
					grid->addChild(hg::move(input));
					list->addChild(hg::move(grid));
				}

				return list;
			}
		}
	);

	service_.registerProperty(
		{
			.debugName = "Spot Light Component :: Lighting",
			.section = "Lighting",
			.selector = [](Property::selector_fn_arg data_) {
				return data_.is<nmpt<const HierarchyComponent>>() && data_.as<nmpt<const HierarchyComponent>>() != nullptr &&
					IsType<SpotLightComponent>(*data_.as<nmpt<const HierarchyComponent>>());
			},
			.view = [](ref<const PropertyContext> context_) -> sptr<Widget> {
				const auto& target_ = context_.target;
				auto list = make_sptr<uikit::VerticalLayout>();
				list->set<attr::BoxLayout::widthGrow>(1.F);

				/**/

				{
					auto grid = make_sptr<uikit::UniformGridLayout>();

					grid->set<attr::BoxLayout::widthGrow>(1.F);
					grid->set<attr::GridCell::cellMinHeight>(
						{ ReflowUnitType::eAbsolute, editorTokens.size.fieldHostHeight }
					);
					grid->set<attr::GridCell::cellMaxHeight>(
						{ ReflowUnitType::eAbsolute, editorTokens.size.fieldHostHeight }
					);
					grid->set<attr::GridCell::cellMinWidth>(
						{ ReflowUnitType::eRelative, 1.F / 4.F }
					);
					grid->set<attr::GridCell::cellMaxWidth>(
						{ ReflowUnitType::eRelative, 1.F / 4.F }
					);

					auto label = make_sptr<uikit::Text>();
					label->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
					label->setText("Luminance");

					auto inputR = uikit::makeInputFloat();
					inputR->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					inputR->getDataAttributes().update<attr::InputData::limits>(math::fvec2 { 0.F, 255.F });
					bindField<SpotLightComponent>(
						*inputR,
						target_,
						[](ref<const SpotLightComponent> subject_) { return static_cast<f64>(subject_.getLuminance().r); }
					);

					auto inputG = uikit::makeInputFloat();
					inputG->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					inputG->getDataAttributes().update<attr::InputData::limits>(math::fvec2 { 0.F, 255.F });
					bindField<SpotLightComponent>(
						*inputG,
						target_,
						[](ref<const SpotLightComponent> subject_) { return static_cast<f64>(subject_.getLuminance().g); }
					);

					auto inputB = uikit::makeInputFloat();
					inputB->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					inputB->getDataAttributes().update<attr::InputData::limits>(math::fvec2 { 0.F, 255.F });
					bindField<SpotLightComponent>(
						*inputB,
						target_,
						[](ref<const SpotLightComponent> subject_) { return static_cast<f64>(subject_.getLuminance().b); }
					);

					grid->addChild(hg::move(label));
					for (auto&& item : { inputR, inputG, inputB }) {
						grid->addChild(hg::move(item));
					}

					list->addChild(hg::move(grid));
				}

				/**/

				{
					auto row = make_sptr<uikit::HorizontalLayout>();
					row->set<attr::BoxLayout::widthGrow>(1.F);
					row->set<attr::FlexLayout::justify>(
						ReflowSpacing::eSpaceBetween
					);

					auto label = make_sptr<uikit::Text>();
					label->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
					label->setText("Distance");

					auto input = uikit::makeInputFloat();
					input->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					bindField<SpotLightComponent>(
						*input,
						target_,
						[](ref<const SpotLightComponent> subject_) { return static_cast<f64>(subject_.getDistanceLimit()); }
					);

					row->addChild(hg::move(label));
					row->addChild(hg::move(input));

					list->addChild(hg::move(row));
				}

				/**/

				{
					auto row = make_sptr<uikit::HorizontalLayout>();
					row->set<attr::BoxLayout::widthGrow>(1.F);
					row->set<attr::FlexLayout::justify>(
						ReflowSpacing::eSpaceBetween
					);

					auto label = make_sptr<uikit::Text>();
					label->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
					label->setText("Inner Cone");

					auto input = uikit::makeInputFloat();
					input->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					bindField<SpotLightComponent>(
						*input,
						target_,
						[](ref<const SpotLightComponent> subject_) { return static_cast<f64>(subject_.getInnerCone()); }
					);

					row->addChild(hg::move(label));
					row->addChild(hg::move(input));

					list->addChild(hg::move(row));
				}

				/**/

				{
					auto row = make_sptr<uikit::HorizontalLayout>();
					row->set<attr::BoxLayout::widthGrow>(1.F);
					row->set<attr::FlexLayout::justify>(
						ReflowSpacing::eSpaceBetween
					);

					auto label = make_sptr<uikit::Text>();
					label->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
					label->setText("Outer Cone");

					auto input = uikit::makeInputFloat();
					input->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					bindField<SpotLightComponent>(
						*input,
						target_,
						[](ref<const SpotLightComponent> subject_) { return static_cast<f64>(subject_.getOuterCone()); }
					);

					row->addChild(hg::move(label));
					row->addChild(hg::move(input));

					list->addChild(hg::move(row));
				}

				/**/

				return list;
			}
		}
	);

	service_.registerProperty(
		{
			.debugName = "Static Geometry Component",
			.section = "Geometry",
			.selector = [](Property::selector_fn_arg data_) {
				return data_.is<nmpt<const HierarchyComponent>>() && data_.as<nmpt<const HierarchyComponent>>() != nullptr &&
					IsType<StaticGeometryComponent>(*data_.as<nmpt<const HierarchyComponent>>());
			},
			.view = [](ref<const PropertyContext> context_) -> sptr<Widget> {
				const auto& target_ = context_.target;
				auto list = make_sptr<uikit::VerticalLayout>();
				list->set<attr::BoxLayout::widthGrow>(1.F);

				{
					auto row = make_sptr<uikit::HorizontalLayout>();
					row->set<attr::BoxLayout::widthGrow>(1.F);
					row->set<attr::FlexLayout::justify>(ReflowSpacing::eSpaceBetween);

					auto label = make_sptr<uikit::Text>();
					label->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
					label->setText("Geometry Asset");

					auto input = makeInputSelect();
					bindSlot<attr::InputData::value>(
						*input,
						target_->read<StaticGeometryComponent>(
							[](ref<const StaticGeometryComponent> subject_) { return stateOf(subject_.getStaticGeometry()); }
						) | map(nameOrGuid<StaticGeometryAssetHandle>)
					);
					bindAssetMenu<assets::StaticGeometry>(
						*input,
						target_,
						[](ref<StaticGeometryComponent> subject_, ref<const AssetGuid> guid_) {
							const auto result = Heliogrim::assets().find<StaticGeometryAssetHandle>(guid_);
							::hg::discard = subject_.setStaticGeometry(result.value);
						}
					);

					row->addChild(hg::move(label));
					row->addChild(hg::move(input));
					list->addChild(hg::move(row));
				}

				{
					auto row = make_sptr<uikit::HorizontalLayout>();
					row->set<attr::BoxLayout::widthGrow>(1.F);
					row->set<attr::BoxLayout::padding>(Padding { 4.F });

					auto materials = make_sptr<uikit::Text>();
					materials->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
					materials->setText("Materials");

					auto left = make_sptr<uikit::BoxLayout>();
					left->set<attr::BoxLayout::minWidth>({ ReflowUnitType::eRelative, 1.F / 3.F });
					left->set<attr::BoxLayout::maxWidth>({ ReflowUnitType::eRelative, 1.F / 3.F });
					left->set<attr::BoxLayout::minHeight>({ ReflowUnitType::eAbsolute, 40.F });
					left->set<attr::BoxLayout::maxHeight>({ ReflowUnitType::eAbsolute, 40.F });
					left->set<attr::BoxLayout::placement>(ReflowPlacement::eMiddleLeft);
					left->setChild(hg::move(materials));

					auto slots = make_sptr<uikit::VerticalLayout>();
					slots->set<attr::BoxLayout::widthGrow>(1.F);
					bindChildren(
						*slots,
						listOf(
							target_->read<StaticGeometryComponent>(materialSlotCount) | map(
								[](const u16 count_) {
									auto indices = Vector<u16> {};
									for (auto idx = u16 { 0u }; idx < count_; ++idx) {
										indices.push_back(idx);
									}
									return indices;
								}
							),
							[](ref<const u16> index_) { return index_; }
						),
						[target = target_](ref<const u16> index_, ref<const sptr<::hg::engine::reflow::Signal<u16>>>) {
							return makeMaterialSlot(target, index_);
						}
					);

					row->addChild(hg::move(left));
					row->addChild(hg::move(slots));
					list->addChild(hg::move(row));
				}

				return list;
			}
		}
	);

	/**
	 * Physics
	 */

	service_.registerProperty(
		{
			.debugName = "Box Shape Collision :: Physics",
			.section = "Physics",
			.selector = [](Property::selector_fn_arg data_) {
				return data_.is<nmpt<const HierarchyComponent>>() && data_.as<nmpt<const HierarchyComponent>>() != nullptr &&
					IsType<BoxShapeCollisionComponent>(*data_.as<nmpt<const HierarchyComponent>>());
			},
			.view = [](ref<const PropertyContext> context_) -> sptr<Widget> {
				const auto& target_ = context_.target;
				auto list = make_sptr<uikit::VerticalLayout>();
				list->set<attr::BoxLayout::widthGrow>(1.F);

				/**/

				{
					auto grid = make_sptr<uikit::UniformGridLayout>();

					grid->set<attr::BoxLayout::widthGrow>(1.F);
					grid->set<attr::GridCell::cellMinHeight>(
						{ ReflowUnitType::eAbsolute, editorTokens.size.fieldHostHeight }
					);
					grid->set<attr::GridCell::cellMaxHeight>(
						{ ReflowUnitType::eAbsolute, editorTokens.size.fieldHostHeight }
					);
					grid->set<attr::GridCell::cellMinWidth>(
						{ ReflowUnitType::eRelative, 1.F / 4.F }
					);
					grid->set<attr::GridCell::cellMaxWidth>(
						{ ReflowUnitType::eRelative, 1.F / 4.F }
					);

					auto label = make_sptr<uikit::Text>();
					label->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
					label->setText("Extent");

					auto inputX = uikit::makeInputFloat();
					inputX->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					inputX->getDataAttributes().update<attr::InputData::limits>(math::fvec2 { 0.F, 255.F });
					bindField<BoxShapeCollisionComponent>(
						*inputX,
						target_,
						[](ref<const BoxShapeCollisionComponent> subject_) { return static_cast<f64>(subject_.extent.x); }
					);

					auto inputY = uikit::makeInputFloat();
					inputY->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					inputY->getDataAttributes().update<attr::InputData::limits>(math::fvec2 { 0.F, 255.F });
					bindField<BoxShapeCollisionComponent>(
						*inputY,
						target_,
						[](ref<const BoxShapeCollisionComponent> subject_) { return static_cast<f64>(subject_.extent.y); }
					);

					auto inputZ = uikit::makeInputFloat();
					inputZ->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					inputZ->getDataAttributes().update<attr::InputData::limits>(math::fvec2 { 0.F, 255.F });
					bindField<BoxShapeCollisionComponent>(
						*inputZ,
						target_,
						[](ref<const BoxShapeCollisionComponent> subject_) { return static_cast<f64>(subject_.extent.z); }
					);

					grid->addChild(hg::move(label));
					for (auto&& item : { inputX, inputY, inputZ }) {
						grid->addChild(hg::move(item));
					}

					list->addChild(hg::move(grid));
				}

				/**/

				{
					auto row = make_sptr<uikit::HorizontalLayout>();
					row->set<attr::BoxLayout::widthGrow>(1.F);
					row->set<attr::FlexLayout::justify>(
						ReflowSpacing::eSpaceBetween
					);

					auto label = make_sptr<uikit::Text>();
					label->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
					label->setText("Simulation Mode");

					auto active = make_sptr<uikit::Text>();
					active->setText("Static");

					auto inactive = make_sptr<uikit::Text>();
					inactive->setText("Dynamic");

					auto input = uikit::makeInputToggle(::hg::move(active), ::hg::move(inactive));
					bindField<BoxShapeCollisionComponent>(
						*input,
						target_,
						[](ref<const BoxShapeCollisionComponent> subject_) { return subject_.settings.isStatic; },
						[](ref<BoxShapeCollisionComponent> subject_, const bool value_) {
							subject_.settings.isStatic = value_;
						}
					);

					auto box = make_sptr<uikit::BoxLayout>();
					box->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					box->setChild(::hg::move(input));

					row->addChild(hg::move(label));
					row->addChild(hg::move(box));

					list->addChild(hg::move(row));
				}

				/**/

				{
					auto row = make_sptr<uikit::HorizontalLayout>();
					row->set<attr::BoxLayout::widthGrow>(1.F);
					row->set<attr::FlexLayout::justify>(
						ReflowSpacing::eSpaceBetween
					);

					auto label = make_sptr<uikit::Text>();
					label->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
					label->setText("Trigger Mode");

					auto active = make_sptr<uikit::Text>();
					active->setText("Active");

					auto inactive = make_sptr<uikit::Text>();
					inactive->setText("Inactive");

					auto input = uikit::makeInputToggle(::hg::move(active), ::hg::move(inactive));
					bindField<BoxShapeCollisionComponent>(
						*input,
						target_,
						[](ref<const BoxShapeCollisionComponent> subject_) { return subject_.settings.isTrigger; },
						[](ref<BoxShapeCollisionComponent> subject_, const bool value_) {
							subject_.settings.isTrigger = value_;
						}
					);

					auto box = make_sptr<uikit::BoxLayout>();
					box->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					box->setChild(::hg::move(input));

					row->addChild(hg::move(label));
					row->addChild(hg::move(box));

					list->addChild(hg::move(row));
				}

				/**/

				return list;
			}
		}
	);
}

/**/

namespace {
	void writeTransform(ref<HierarchyComponent> component_, ref<const Transform> next_, const bool jump_) {
		if (jump_) {
			component_.teleportTo(next_);

		} else {
			component_.setLocalTransform(next_);
		}
	}

	AssetState stateOf(ref<const AssetHandle> handle_) {
		return AssetState {
			.guid = handle_.getAssetGuid(),
			.valid = handle_.isValid(),
			.loaded = handle_.getAssetRef<>().has_value()
		};
	}

	String guidOrEmpty(ref<const AssetState> state_) {
		return state_.valid ? encodeGuid4228(state_.guid) : String {};
	}

	template <class Handle_>
	[[nodiscard]] String nameOrGuid(ref<const AssetState> state_) {
		if (state_.loaded && IsAssetsAvailable()) {
			const auto handle = Heliogrim::assets().find<Handle_>(state_.guid).value;
			const auto asset = handle.getAssetRef();
			if (asset.has_value() && not asset->getAssetName().empty()) {
				return String { asset->getAssetName() };
			}
		}

		return encodeGuid4228(state_.guid);
	}

	/**/

	u16 materialSlotCount(ref<const StaticGeometryComponent> component_) {
		const auto& handle = component_.getStaticGeometry();
		if (not handle.isValid()) {
			return 0u;
		}

		const auto asset = handle.getAssetRef();
		return asset.has_value() ? asset->getMeshMaterialCount() : u16 { 0u };
	}

	sptr<Widget> makeMaterialSlot(ref<const sptr<PropertyTarget>> target_, const u16 index_) {
		auto row = make_sptr<uikit::UniformGridLayout>();
		row->set<attr::BoxLayout::widthGrow>(1.F);
		row->set<attr::BoxLayout::padding>(Padding { 0.F });
		row->set<attr::GridCell::cellMinHeight>({ ReflowUnitType::eAbsolute, 40.F });
		row->set<attr::GridCell::cellMaxHeight>({ ReflowUnitType::eAbsolute, 40.F });
		row->set<attr::GridCell::cellMinWidth>({ ReflowUnitType::eRelative, 0.5F });
		row->set<attr::GridCell::cellMaxWidth>({ ReflowUnitType::eRelative, 0.5F });

		auto label = make_sptr<uikit::Text>();
		label->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
		label->setText(std::format(R"(Slot #{})", index_ + 1));
		row->addChild(hg::move(label));

		auto text = target_->read<StaticGeometryComponent>(
			[index_](ref<const StaticGeometryComponent> subject_) {
				const auto& materials = subject_.getInstanceMaterials();
				if (index_ >= materials.size() || materials[index_] == None) {
					return AssetState {};
				}

				return stateOf(*materials[index_]);
			}
		) | map(
			[](ref<const AssetState> state_) {
				return state_.valid ? nameOrGuid<GraphicsMaterialAssetHandle>(state_) : String { "Unset" };
			}
		);

		if (index_ != 0u) {
			auto value = make_sptr<uikit::Text>();
			value->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
			bindSlot<attr::TextData::text>(*value, hg::move(text));
			row->addChild(hg::move(value));
			return row;
		}

		auto input = makeInputSelect();
		bindSlot<attr::InputData::value>(*input, hg::move(text));
		bindAssetMenu<assets::GraphicsMaterial>(
			*input,
			target_,
			[index_](ref<StaticGeometryComponent> subject_, ref<const AssetGuid> guid_) {
				// The geometry of the same subject may have changed since the menu opened
				if (index_ >= materialSlotCount(subject_)) {
					return;
				}

				const auto result = Heliogrim::assets().find<GraphicsMaterialAssetHandle>(guid_);
				subject_.setInstanceMaterial(index_, result.value);
			}
		);
		row->addChild(hg::move(input));
		return row;
	}

	/**/

	String assetTitle(const StringView name_, ref<const assets::AssetReferenceUrl> url_, ref<const AssetGuid> guid_) {
		if (not name_.empty()) {
			return String { name_ };
		}

		const auto encoded = url_.encode();
		if (not encoded.has_value()) {
			IM_CORE_WARN("Failed to encode an asset storage url as UTF-8; using the asset guid as title.");
			return encodeGuid4228(guid_);
		}

		return toByteString(*encoded);
	}

	template <class Asset_, class Write_>
	void bindAssetMenu(ref<InputSelect> input_, ref<const sptr<PropertyTarget>> target_, Write_ write_) {
		::hg::discard = input_.onSelectMenu(
			[target = target_, write_](ref<const SelectMenuEvent> event_) {
				auto& builder = event_.builder;
				const auto key = target->key();

				const auto& assetRegistry = static_cast<ref<const assets::AssetRegistry>>(*Assets::get()->getRegistry());
				auto found = Vector<nmpt<assets::Asset>> {};
				assetRegistry.findAssetsByType(::hg::refl::TypeId<Asset_>(), found);

				for (const auto& asset : found) {
					const auto name = asset->getAssetName();
					const auto& url = asset->getAssetStorageUrl();

					auto item = builder.addItem(encodeGuid4228(asset->getAssetGuid()));
					item.setTitle(assetTitle(name, url, asset->getAssetGuid()));
					item.setAction(
						[target, key, write_, guid = asset->getAssetGuid()] {
							::hg::discard = target->template edit<StaticGeometryComponent>(
								key,
								[&](ref<StaticGeometryComponent> subject_) { write_(subject_, guid); }
							);
							return true;
						}
					);
				}

				return EventResponse::eHandled;
			}
		);
	}
}
