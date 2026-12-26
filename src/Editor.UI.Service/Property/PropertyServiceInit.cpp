/**/

#include "PropertyServiceInit.hpp"

/**/

#include <Editor.UI.Theme/EditorTokens.hpp>
#include <Engine.Common/__macro.hpp>
#include <Engine.Common/String/Utf8String.hpp>

#include "PropertyService.hpp"

import Editor.UI;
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

using namespace hg::editor::ui::service;
using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg::engine;
using namespace hg;

namespace {
	/** Item title: the asset name, else its storage url; falls back to the guid when the url is not valid UTF-8. */
	[[nodiscard]] String assetTitle(const StringView name_, ref<const assets::AssetReferenceUrl> url_, ref<const AssetGuid> guid_);
}

void service::initPropertyService(ref<PropertyService> service_) {

	service_.registerProperty(
		{
			.debugName = "Actor :: Transform",
			.section = "Global Transform",
			.selector = [](Property::selector_fn_arg data_) {
				return data_.is<nmpt<const Actor>>() && data_.as<nmpt<const Actor>>()->getRootComponent().has_value();
			},
			.view = [](ref<const sptr<PropertyTarget>> target_) -> sptr<Widget> {
				const auto actor = target_->resolve<Actor>();
				if (actor == nullptr) {
					return make_sptr<uikit::VerticalLayout>();
				}

				auto root = actor->getRootComponent();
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
				bindSlot<attr::InputData::value>(
					*inputPosX,
					poll<f64>(
						[root]() { return root->getUniverseLocation().into().x; }
					)
				);
				discard = inputPosX->onInputChange(
					[root](ref<const InputChangeEvent> event_) mutable {
						const auto& target = *static_cast<const ptr<const uikit::InputFloat>>(event_.target.get());

						auto next = root->getLocalTransform();
						next.location().setX(target.value());
						root->setLocalTransform(next);

						return EventResponse::eConsumed;
					}
				);

				auto inputPosY = uikit::makeInputFloat();
				inputPosY->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
				bindSlot<attr::InputData::value>(
					*inputPosY,
					poll<f64>(
						[root]() { return root->getUniverseLocation().into().y; }
					)
				);
				discard = inputPosY->onInputChange(
					[root](ref<const InputChangeEvent> event_) mutable {
						const auto& target = *static_cast<const ptr<const uikit::InputFloat>>(event_.target.get());

						auto next = root->getLocalTransform();
						next.location().setY(target.value());
						root->setLocalTransform(next);

						return EventResponse::eConsumed;
					}
				);

				auto inputPosZ = uikit::makeInputFloat();
				inputPosZ->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
				bindSlot<attr::InputData::value>(
					*inputPosZ,
					poll<f64>(
						[root]() { return root->getUniverseLocation().into().z; }
					)
				);
				discard = inputPosZ->onInputChange(
					[root](ref<const InputChangeEvent> event_) mutable {
						const auto& target = *static_cast<const ptr<const uikit::InputFloat>>(event_.target.get());

						auto next = root->getLocalTransform();
						next.location().setZ(target.value());
						root->setLocalTransform(next);

						return EventResponse::eConsumed;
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
				inputRotX->setValue(root->getUniverseRotator().euler().x);

				auto inputRotY = uikit::makeInputFloat();
				inputRotY->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
				inputRotY->setValue(root->getUniverseRotator().euler().y);

				auto inputRotZ = uikit::makeInputFloat();
				inputRotZ->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
				inputRotZ->setValue(root->getUniverseRotator().euler().z);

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
			.view = [](ref<const sptr<PropertyTarget>> target_) -> sptr<Widget> {
				const auto component = target_->resolve<HierarchyComponent>();
				if (component == nullptr) {
					return make_sptr<uikit::VerticalLayout>();
				}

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
				bindSlot<attr::InputData::value>(
					*inputPosX,
					poll<f64>(
						[component]() { return component->getLocalTransform().location().into().x; }
					)
				);
				discard = inputPosX->onInputChange(
					[component](ref<const InputChangeEvent> event_) {
						const auto& target = *static_cast<const ptr<const uikit::InputFloat>>(event_.target.get());

						auto next = component->getLocalTransform();
						next.location().setX(target.value());
						component->setLocalTransform(next);

						return EventResponse::eConsumed;
					}
				);

				auto inputPosY = uikit::makeInputFloat();
				inputPosY->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
				bindSlot<attr::InputData::value>(
					*inputPosY,
					poll<f64>(
						[component]() { return component->getLocalTransform().location().into().y; }
					)
				);
				discard = inputPosY->onInputChange(
					[component](ref<const InputChangeEvent> event_) {
						const auto& target = *static_cast<const ptr<const uikit::InputFloat>>(event_.target.get());

						auto next = component->getLocalTransform();
						next.location().setY(target.value());
						component->setLocalTransform(next);

						return EventResponse::eConsumed;
					}
				);

				auto inputPosZ = uikit::makeInputFloat();
				inputPosZ->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
				bindSlot<attr::InputData::value>(
					*inputPosZ,
					poll<f64>(
						[component]() { return component->getLocalTransform().location().into().z; }
					)
				);
				discard = inputPosZ->onInputChange(
					[component](ref<const InputChangeEvent> event_) {
						const auto& target = *static_cast<const ptr<const uikit::InputFloat>>(event_.target.get());

						auto next = component->getLocalTransform();
						next.location().setZ(target.value());
						component->setLocalTransform(next);

						return EventResponse::eConsumed;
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
				bindSlot<attr::InputData::value>(
					*inputRotX,
					poll<f64>(
						[component]() { return component->getLocalTransform().rotator().euler().x; }
					)
				);
				discard = inputRotX->onInputChange(
					[component](ref<const InputChangeEvent> event_) {
						const auto& target = *static_cast<const ptr<const uikit::InputFloat>>(event_.target.get());

						auto next = component->getLocalTransform();
						next.rotator().setPitch(target.value());
						component->setLocalTransform(next);

						return EventResponse::eConsumed;
					}
				);

				auto inputRotY = uikit::makeInputFloat();
				inputRotY->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
				bindSlot<attr::InputData::value>(
					*inputRotY,
					poll<f64>(
						[component]() { return component->getLocalTransform().rotator().euler().y; }
					)
				);
				discard = inputRotY->onInputChange(
					[component](ref<const InputChangeEvent> event_) {
						const auto target = std::static_pointer_cast<uikit::InputFloat>(event_.target);

						auto next = component->getLocalTransform();
						next.rotator().setYaw(target->value());
						component->setLocalTransform(next);

						return EventResponse::eConsumed;
					}
				);

				auto inputRotZ = uikit::makeInputFloat();
				inputRotZ->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
				bindSlot<attr::InputData::value>(
					*inputRotZ,
					poll<f64>(
						[component]() { return component->getLocalTransform().rotator().euler().z; }
					)
				);
				discard = inputRotZ->onInputChange(
					[component](ref<const InputChangeEvent> event_) {
						const auto& target = *static_cast<const ptr<const uikit::InputFloat>>(event_.target.get());

						auto next = component->getLocalTransform();
						next.rotator().setRoll(target.value());
						component->setLocalTransform(next);

						return EventResponse::eConsumed;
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
				bindSlot<attr::InputData::value>(
					*inputScaleX,
					poll<f64>(
						[component]() { return component->getLocalTransform().scale().x; }
					)
				);
				discard = inputScaleX->onInputChange(
					[component](ref<const InputChangeEvent> event_) {
						const auto& target = *static_cast<const ptr<const uikit::InputFloat>>(event_.target.get());

						auto next = component->getLocalTransform();
						next.scale().setX(target.value());
						component->setLocalTransform(next);

						return EventResponse::eConsumed;
					}
				);

				auto inputScaleY = uikit::makeInputFloat();
				inputScaleY->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
				bindSlot<attr::InputData::value>(
					*inputScaleY,
					poll<f64>(
						[component]() { return component->getLocalTransform().scale().y; }
					)
				);
				discard = inputScaleY->onInputChange(
					[component](ref<const InputChangeEvent> event_) {
						const auto& target = *static_cast<const ptr<const uikit::InputFloat>>(event_.target.get());

						auto next = component->getLocalTransform();
						next.scale().setY(target.value());
						component->setLocalTransform(next);

						return EventResponse::eConsumed;
					}
				);

				auto inputScaleZ = uikit::makeInputFloat();
				inputScaleZ->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
				bindSlot<attr::InputData::value>(
					*inputScaleZ,
					poll<f64>(
						[component]() { return component->getLocalTransform().scale().z; }
					)
				);
				discard = inputScaleZ->onInputChange(
					[component](ref<const InputChangeEvent> event_) {
						const auto& target = *static_cast<const ptr<const uikit::InputFloat>>(event_.target.get());

						auto next = component->getLocalTransform();
						next.scale().setZ(target.value());
						component->setLocalTransform(next);

						return EventResponse::eConsumed;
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
			.view = [](ref<const sptr<PropertyTarget>> target_) -> sptr<Widget> {
				const auto component = target_->resolve<CameraComponent>();
				if (component == nullptr) {
					return make_sptr<uikit::VerticalLayout>();
				}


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
					input->setValue(component->getAspectRatio());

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
					bindSlot<attr::InputData::value>(
						*input,
						poll<bool>(
							[component]() { return component->isAspectLocked(); }
						)
					);
					discard = input->onInputChange(
						[component](ref<const InputChangeEvent> event_) {
							const auto& target = *static_cast<const ptr<const uikit::InputToggle>>(event_.target.get());
							component->lockAspectRatio(target.value());
							return EventResponse::eConsumed;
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
					inputX->setValue(component->offset().x);

					auto inputY = uikit::makeInputFloat();
					inputY->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					inputY->setValue(component->offset().y);

					auto inputZ = uikit::makeInputFloat();
					inputZ->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					inputZ->setValue(component->offset().z);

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
					bindSlot<attr::InputData::value>(
						*input,
						poll<bool>(
							[component]() { return component->getProjectMode() == graphics::CameraProjectionMode::eOrthographic; }
						)
					);
					discard = input->onInputChange(
						[component](ref<const InputChangeEvent> event_) {
							const auto& target = *static_cast<const ptr<const uikit::InputToggle>>(event_.target.get());
							component->setProjectMode(
								target.value() ?
								graphics::CameraProjectionMode::eOrthographic :
								graphics::CameraProjectionMode::ePerspective
							);
							return EventResponse::eConsumed;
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
					bindSlot<attr::InputData::value>(
						*input,
						poll<bool>(
							[component]() { return component->getViewMode() == graphics::CameraViewMode::eLookAt; }
						)
					);
					discard = input->onInputChange(
						[component](ref<const InputChangeEvent> event_) {
							const auto& target = *static_cast<const ptr<const uikit::InputToggle>>(event_.target.get());
							component->setViewMode(
								target.value() ? graphics::CameraViewMode::eLookAt : graphics::CameraViewMode::eFirstPerson
							);
							return EventResponse::eConsumed;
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
			.view = [](ref<const sptr<PropertyTarget>> target_) -> sptr<Widget> {
				const auto component = target_->resolve<DirectionalLightComponent>();
				if (component == nullptr) {
					return make_sptr<uikit::VerticalLayout>();
				}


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
					bindSlot<attr::InputData::value>(
						*inputR,
						poll<f64>(
							[component]() { return component->getLuminance().r; }
						)
					);
					::hg::discard = inputR->onInputChange(
						[component](ref<const InputChangeEvent> event_) {
							const auto& target = *static_cast<const ptr<const uikit::InputFloat>>(event_.target.get());

							auto next = component->getLuminance();
							next.setX(target.value());
							component->setLuminance(next);

							return EventResponse::eConsumed;
						}
					);

					auto inputG = uikit::makeInputFloat();
					inputG->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					inputG->getDataAttributes().update<attr::InputData::limits>(math::fvec2 { 0.F, 1.F });
					bindSlot<attr::InputData::value>(
						*inputG,
						poll<f64>(
							[component]() { return component->getLuminance().g; }
						)
					);
					::hg::discard = inputG->onInputChange(
						[component](ref<const InputChangeEvent> event_) {
							const auto& target = *static_cast<const ptr<const uikit::InputFloat>>(event_.target.get());

							auto next = component->getLuminance();
							next.setY(target.value());
							component->setLuminance(next);

							return EventResponse::eConsumed;
						}
					);

					auto inputB = uikit::makeInputFloat();
					inputB->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					inputB->getDataAttributes().update<attr::InputData::limits>(math::fvec2 { 0.F, 1.F });
					bindSlot<attr::InputData::value>(
						*inputB,
						poll<f64>(
							[component]() { return component->getLuminance().b; }
						)
					);
					::hg::discard = inputB->onInputChange(
						[component](ref<const InputChangeEvent> event_) {
							const auto& target = *static_cast<const ptr<const uikit::InputFloat>>(event_.target.get());

							auto next = component->getLuminance();
							next.setZ(target.value());
							component->setLuminance(next);

							return EventResponse::eConsumed;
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
					bindSlot<attr::InputData::value>(
						*inputX,
						poll<f64>(
							[component]() { return component->getDirection().pitch(); }
						)
					);
					::hg::discard = inputX->onInputChange(
						[component](ref<const InputChangeEvent> event_) {
							const auto& target = *static_cast<const ptr<const uikit::InputFloat>>(event_.target.get());

							auto next = component->getDirection();
							next.setPitch(target.value());
							component->setDirection(next);

							return EventResponse::eConsumed;
						}
					);

					auto inputY = uikit::makeInputFloat();
					inputY->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					bindSlot<attr::InputData::value>(
						*inputY,
						poll<f64>(
							[component]() { return component->getDirection().yaw(); }
						)
					);
					::hg::discard = inputY->onInputChange(
						[component](ref<const InputChangeEvent> event_) {
							const auto& target = *static_cast<const ptr<const uikit::InputFloat>>(event_.target.get());

							auto next = component->getDirection();
							next.setYaw(target.value());
							component->setDirection(next);

							return EventResponse::eConsumed;
						}
					);

					auto inputZ = uikit::makeInputFloat();
					inputZ->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					bindSlot<attr::InputData::value>(
						*inputZ,
						poll<f64>(
							[component]() { return component->getDirection().roll(); }
						)
					);
					::hg::discard = inputZ->onInputChange(
						[component](ref<const InputChangeEvent> event_) {
							const auto& target = *static_cast<const ptr<const uikit::InputFloat>>(event_.target.get());

							auto next = component->getDirection();
							next.setRoll(target.value());
							component->setDirection(next);

							return EventResponse::eConsumed;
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
			.view = [](ref<const sptr<PropertyTarget>> target_) -> sptr<Widget> {
				const auto component = target_->resolve<PointLightComponent>();
				if (component == nullptr) {
					return make_sptr<uikit::VerticalLayout>();
				}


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
					bindSlot<attr::InputData::value>(
						*inputR,
						poll<f64>(
							[component]() { return component->getLuminance().r; }
						)
					);

					auto inputG = uikit::makeInputFloat();
					inputG->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					inputG->getDataAttributes().update<attr::InputData::limits>(math::fvec2 { 0.F, 255.F });
					bindSlot<attr::InputData::value>(
						*inputG,
						poll<f64>(
							[component]() { return component->getLuminance().g; }
						)
					);

					auto inputB = uikit::makeInputFloat();
					inputB->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					inputB->getDataAttributes().update<attr::InputData::limits>(math::fvec2 { 0.F, 255.F });
					bindSlot<attr::InputData::value>(
						*inputB,
						poll<f64>(
							[component]() { return component->getLuminance().b; }
						)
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
					bindSlot<attr::InputData::value>(
						*input,
						poll<f64>(
							[component]() { return component->getDistanceLimit(); }
						)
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
			.view = [](ref<const sptr<PropertyTarget>> target_) -> sptr<Widget> {
				const auto component = target_->resolve<SkyboxComponent>();
				if (component == nullptr) {
					return make_sptr<uikit::VerticalLayout>();
				}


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
					label->setText("Geometry Asset");

					auto input = uikit::makeInputText();
					bindSlot<attr::InputData::value>(
						*input,
						poll<String>(
							[component]() {
								const auto& asset = component->getSkyboxGeometry();
								return asset.isValid() ? encodeGuid4228(asset.getAssetGuid()) : "";
							}
						)
					);

					row->addChild(hg::move(label));
					row->addChild(hg::move(input));

					list->addChild(hg::move(row));
				}

				/**/

				{
					auto grid = make_sptr<uikit::UniformGridLayout>();

					grid->set<attr::BoxLayout::widthGrow>(1.F);
					grid->set<attr::GridCell::cellMinHeight>(
						{ ReflowUnitType::eAbsolute, 40.F }
					);
					grid->set<attr::GridCell::cellMaxHeight>(
						{ ReflowUnitType::eAbsolute, 40.F }
					);
					grid->set<attr::GridCell::cellMinWidth>(
						{ ReflowUnitType::eRelative, 1.F / 3.F }
					);
					grid->set<attr::GridCell::cellMaxWidth>(
						{ ReflowUnitType::eRelative, 1.F / 3.F }
					);

					auto label = make_sptr<uikit::Text>();
					label->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
					label->setText("Materials");

					auto slotLabel = make_sptr<uikit::Text>();
					slotLabel->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
					slotLabel->setText("Slot #1");

					auto input = uikit::makeInputText();
					bindSlot<attr::InputData::value>(
						*input,
						poll<String>(
							[component]() {
								const auto& asset = component->getSkyboxMaterial();
								return asset.isValid() ? encodeGuid4228(asset.getAssetGuid()) : "";
							}
						)
					);

					grid->addChild(hg::move(label));
					grid->addChild(hg::move(slotLabel));
					grid->addChild(hg::move(input));

					list->addChild(hg::move(grid));
				}

				/**/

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
			.view = [](ref<const sptr<PropertyTarget>> target_) -> sptr<Widget> {
				const auto component = target_->resolve<SpotLightComponent>();
				if (component == nullptr) {
					return make_sptr<uikit::VerticalLayout>();
				}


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
					bindSlot<attr::InputData::value>(
						*inputR,
						poll<f64>(
							[component]() { return component->getLuminance().r; }
						)
					);

					auto inputG = uikit::makeInputFloat();
					inputG->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					inputG->getDataAttributes().update<attr::InputData::limits>(math::fvec2 { 0.F, 255.F });
					bindSlot<attr::InputData::value>(
						*inputG,
						poll<f64>(
							[component]() { return component->getLuminance().g; }
						)
					);

					auto inputB = uikit::makeInputFloat();
					inputB->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					inputB->getDataAttributes().update<attr::InputData::limits>(math::fvec2 { 0.F, 255.F });
					bindSlot<attr::InputData::value>(
						*inputB,
						poll<f64>(
							[component]() { return component->getLuminance().b; }
						)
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
					bindSlot<attr::InputData::value>(
						*input,
						poll<f64>(
							[component]() { return component->getDistanceLimit(); }
						)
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
					bindSlot<attr::InputData::value>(
						*input,
						poll<f64>(
							[component]() { return component->getInnerCone(); }
						)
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
					bindSlot<attr::InputData::value>(
						*input,
						poll<f64>(
							[component]() { return component->getOuterCone(); }
						)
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
			.view = [](ref<const sptr<PropertyTarget>> target_) -> sptr<Widget> {
				const auto component = target_->resolve<StaticGeometryComponent>();
				if (component == nullptr) {
					return make_sptr<uikit::VerticalLayout>();
				}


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
					label->setText("Geometry Asset");

					/*
					auto input = make_sptr<uikit::Text>();
					input->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
					input->setText(
						component->getStaticGeometry().getAssetRef<>().map_or(
							[](const auto& asset_) {
								return asset_.getAssetName();
							},
							encodeGuid4228(component->getStaticGeometry().getAssetGuid())
						)
					);
					*/

					auto input = makeInputSelect();
					bindSlot<attr::InputData::value>(
						*input,
						poll<String>(
							[component]() {
								return component->getStaticGeometry().getAssetRef<>().map_or_else(
									[](const auto& asset_) {
										return asset_.getAssetName();
									},
									[component]() {
										return encodeGuid4228(component->getStaticGeometry().getAssetGuid());
									}
								);
							}
						)
					);
					::hg::discard = input->onSelectMenu(
						[component, index = 0uL](ref<const SelectMenuEvent> event_) {

							auto& builder = event_.builder;
							const auto& assetRegistry = static_cast<ref<const assets::AssetRegistry>>(
								*Assets::get()->getRegistry()
							);

							auto geometryAssets = Vector<nmpt<assets::Asset>> {};
							assetRegistry.findAssetsByType(::hg::refl::TypeId<assets::StaticGeometry>(), geometryAssets);

							/**/

							for (const auto& geometry : geometryAssets) {

								const auto name = geometry->getAssetName();
								const auto& url = geometry->getAssetStorageUrl();

								auto item = builder.addItem(encodeGuid4228(geometry->getAssetGuid()));
								item.setTitle(assetTitle(name, url, geometry->getAssetGuid()));

								item.setAction(
									[component, geometryGuid = geometry->getAssetGuid()] {

										const auto result = Heliogrim::assets().find<StaticGeometryAssetHandle>(geometryGuid);
										component->setStaticGeometry(result.value);
										return true;
									}
								);

							}

							return EventResponse::eHandled;
						}
					);

					row->addChild(hg::move(label));
					row->addChild(hg::move(input));

					list->addChild(hg::move(row));
				}

				/**/

				{
					auto grid = make_sptr<uikit::UniformGridLayout>();

					grid->set<attr::BoxLayout::widthGrow>(1.F);
					grid->set<attr::GridCell::cellMinHeight>(
						{ ReflowUnitType::eAbsolute, 40.F }
					);
					grid->set<attr::GridCell::cellMaxHeight>(
						{ ReflowUnitType::eAbsolute, 40.F }
					);
					grid->set<attr::GridCell::cellMinWidth>(
						{ ReflowUnitType::eRelative, 1.F / 3.F }
					);
					grid->set<attr::GridCell::cellMaxWidth>(
						{ ReflowUnitType::eRelative, 1.F / 3.F }
					);

					auto label = make_sptr<uikit::Text>();
					label->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
					label->setText("Materials");

					grid->addChild(hg::move(label));

					const auto& asset = component->getStaticGeometry();
					const auto& materials = component->getInstanceMaterials();

					if (asset.isValid() && asset.getAssetRef()->getMeshMaterialCount() > 0uL) {

						auto slotLabel = make_sptr<uikit::Text>();
						slotLabel->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
						slotLabel->setText("Slot #1");

						auto input = makeInputSelect();
						bindSlot<attr::InputData::value>(
							*input,
							poll<String>(
								[component, index = 0uL]() {

									const auto& materials = component->getInstanceMaterials();
									if (materials.size() < index || materials[index] == None || not materials[index]->isValid()) {
										return String { "Unset" };
									}

									const auto& material = materials[index].value();
									return material.getAssetRef<>().map_or_else(
										[](const auto& asset_) {
											return asset_.getAssetName();
										},
										[&material]() {
											return encodeGuid4228(material.getAssetGuid());
										}
									);
								}
							)
						);
						::hg::discard = input->onSelectMenu(
							[component, index = 0uL](ref<const SelectMenuEvent> event_) {

								auto& builder = event_.builder;
								const auto& assetRegistry = static_cast<ref<const assets::AssetRegistry>>(
									*Assets::get()->getRegistry()
								);

								auto materialAssets = Vector<nmpt<assets::Asset>> {};
								assetRegistry.findAssetsByType(::hg::refl::TypeId<assets::GraphicsMaterial>(), materialAssets);

								auto prototypeAssets = Vector<nmpt<assets::Asset>> {};
								assetRegistry.findAssetsByType(::hg::refl::TypeId<assets::GraphicsMaterialPrototype>(), prototypeAssets);

								/**/

								for (const auto& material : materialAssets) {

									const auto name = material->getAssetName();
									const auto& url = material->getAssetStorageUrl();

									auto item = builder.addItem(encodeGuid4228(material->getAssetGuid()));
									item.setTitle(assetTitle(name, url, material->getAssetGuid()));

									item.setAction(
										[component, materialGuid = material->getAssetGuid(), index = 0uL] {

											const auto result = Heliogrim::assets().find<GraphicsMaterialAssetHandle>(materialGuid);
											component->setInstanceMaterial(index, result.value);
											return true;
										}
									);

								}

								return EventResponse::eHandled;
							}
						);

						//auto input = make_sptr<uikit::Text>();
						//input->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
						//input->setText(materials.size() > 0uL ? encodeGuid4228(materials.at(0uL)) : "");

						grid->addChild(hg::move(slotLabel));
						grid->addChild(hg::move(input));

						/**/

						for (u32 i = 1uL; i < asset.getAssetRef()->getMeshMaterialCount(); ++i) {

							slotLabel = make_sptr<uikit::Text>();
							slotLabel->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);
							slotLabel->setText(std::format(R"(Slot #{})", i));

							auto input = make_sptr<uikit::Text>();
							input->getStyleAttributes().update<attr::TextStyle::textAlign>(TextAlign::eMiddleLeft);

							const Opt<GraphicsMaterialAssetHandle>& material = materials.size() > i ? materials.at(i) : None;
							if (material != None && material->isValid()) {
								auto assetName = material->getAssetRef()->getAssetName();
								// TODO: input->setText(assetName.empty() ? encodeGuid4228(material->getAssetGuid()) : assetName);
								input->setText(assetName.empty() ? encodeGuid4228(material->getAssetGuid()) : "");
							}

							grid->addChild(NullWidget::instance());
							grid->addChild(hg::move(slotLabel));
							grid->addChild(hg::move(input));
						}
					}

					list->addChild(hg::move(grid));
				}

				/**/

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
			.view = [](ref<const sptr<PropertyTarget>> target_) -> sptr<Widget> {
				const auto component = target_->resolve<BoxShapeCollisionComponent>();
				if (component == nullptr) {
					return make_sptr<uikit::VerticalLayout>();
				}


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
					bindSlot<attr::InputData::value>(
						*inputX,
						poll<f64>(
							[component]() { return component->extent.x; }
						)
					);

					auto inputY = uikit::makeInputFloat();
					inputY->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					inputY->getDataAttributes().update<attr::InputData::limits>(math::fvec2 { 0.F, 255.F });
					bindSlot<attr::InputData::value>(
						*inputY,
						poll<f64>(
							[component]() { return component->extent.y; }
						)
					);

					auto inputZ = uikit::makeInputFloat();
					inputZ->getContent()->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
					inputZ->getDataAttributes().update<attr::InputData::limits>(math::fvec2 { 0.F, 255.F });
					bindSlot<attr::InputData::value>(
						*inputZ,
						poll<f64>(
							[component]() { return component->extent.z; }
						)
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

					auto input = uikit::makeInputToggle(::hg::move(active), ::hg::move(inactive), component->settings.isStatic);
					bindSlot<attr::InputData::value>(
						*input,
						poll<bool>(
							[component]() { return component->settings.isStatic; }
						)
					);
					discard = input->onInputChange(
						[component](ref<const InputChangeEvent> event_) {
							const auto& target = *static_cast<const ptr<const uikit::InputToggle>>(event_.target.get());
							component->settings.isStatic = target.value();
							return EventResponse::eConsumed;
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

					auto input = uikit::makeInputToggle(::hg::move(active), ::hg::move(inactive), component->settings.isTrigger);
					bindSlot<attr::InputData::value>(
						*input,
						poll<bool>(
							[component]() { return component->settings.isTrigger; }
						)
					);
					discard = input->onInputChange(
						[component](ref<const InputChangeEvent> event_) {
							const auto& target = *static_cast<const ptr<const uikit::InputToggle>>(event_.target.get());
							component->settings.isTrigger = target.value();
							return EventResponse::eConsumed;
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
}
