#include "InputAsset.hpp"

#include <Engine.Common/__macro.hpp>
#include <Engine.Common/String/Utf8String.hpp>

#include "../../Helper/AssetBrowserHelper.hpp"

import Engine.Asserts;
import Engine.Assets;
import Engine.Assets.Database;
import Engine.Assets.System;
import Engine.Common;
import Engine.Core;
import Engine.Filesystem;
import Engine.Graphics;
import Engine.Graphics.Loader;
import Engine.Logging;
import Engine.Reflow.Uikit;
import Engine.Resource;
import Heliogrim;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg::engine;
using namespace hg;

namespace {
	// The one-line box of the field text (20) plus the 2+2 padding of the field
	constexpr auto field_height = 24.F;
}

InputAsset::InputAsset() :
	Input(nullptr, ReflowClassList {}, nullptr),
	_value(invalid_asset_guid) {}

InputAsset::~InputAsset() = default;

void InputAsset::setup() {

	_content = make_sptr<uikit::VerticalLayout>();
	//_content->attr.minWidth.setValue({ ReflowUnitType::eAbsolute, 72.F + 4.F + 16.F });
	//_content->attr.width.setValue({ ReflowUnitType::eRelative, 1.F });
	//_content->attr.minHeight.setValue({ ReflowUnitType::eAbsolute, 72.F + 4.F + 20.F });
	//_content->attr.maxHeight.setValue({ ReflowUnitType::eAbsolute, 72.F + 4.F + 20.F });
	//_content->attr.colGap.setValue(4.F);

	_content->setParent(shared_from_this());
	_children.setChild(_content);

	/**/

	auto upper { make_sptr<uikit::HorizontalLayout>() }; {
		//attr.maxWidth.setValue({ ReflowUnitType::eAbsolute, 72.F + 4.F + 16.F });
		upper->set<attr::BoxLayout::minWidth>({ ReflowUnitType::eAbsolute, 72.F + 4.F + 16.F });
		upper->set<attr::BoxLayout::minHeight>({ ReflowUnitType::eAbsolute, 72.F });
		upper->set<attr::BoxLayout::minHeight>({ ReflowUnitType::eAbsolute, 72.F });
		upper->set<attr::BoxLayout::maxHeight>({ ReflowUnitType::eAbsolute, 72.F });
		upper->set<attr::FlexLayout::rowGap>(4.F);
		upper->set<attr::FlexLayout::justify>(ReflowSpacing::eSpaceAround);
		upper->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);
	}
	_content->addChild(upper);

	auto previewBox { make_sptr<uikit::BoxLayout>() };
	previewBox->getLayoutAttributes().update<attr::BoxLayout::minWidth>({ ReflowUnitType::eAbsolute, 72.F });
	previewBox->getLayoutAttributes().update<attr::BoxLayout::maxWidth>({ ReflowUnitType::eAbsolute, 72.F });
	previewBox->getLayoutAttributes().update<attr::BoxLayout::minHeight>({ ReflowUnitType::eAbsolute, 72.F });
	previewBox->getLayoutAttributes().update<attr::BoxLayout::maxHeight>({ ReflowUnitType::eAbsolute, 72.F });
	upper->addChild(previewBox);

	_preview = make_sptr<uikit::Image>();
	// TODO: theme->applyIcon72(_preview);

	auto* previewAsset = AssetBrowserHelper::get()->getItemIconByAssetType(AssetTypeId {});

	auto iconRes = ResourceManager::get()->loader().loadImmediately<assets::TextureAsset,
		graphics::TextureResource>(std::move(previewAsset));

	_preview->setResource(::hg::move(iconRes));
	previewBox->setChild(_preview);

	auto actions { make_sptr<uikit::VerticalLayout>() };
	//actions->attr.minWidth.setValue({ ReflowUnitType::eAbsolute, 16.F });
	//actions->attr.maxWidth.setValue({ ReflowUnitType::eRelative, 16.F });
	//actions->attr.minHeight.setValue({ ReflowUnitType::eAbsolute, 72.F });
	//actions->attr.maxHeight.setValue({ ReflowUnitType::eAbsolute, 72.F });
	//actions->attr.colGap.setValue(4.F);
	upper->addChild(actions);

	/**/

	auto txt { make_sptr<uikit::Text>() };
	txt->setText("S");
	_search = makeButton(uikit::TextButtonCreateOptions { .component = uikit::UikitComponentNames::ghostButton, .text = hg::move(txt) });
	actions->addChild(_search);

	txt = make_sptr<uikit::Text>();
	txt->setText("R");
	_reset = makeButton(uikit::TextButtonCreateOptions { .component = uikit::UikitComponentNames::ghostButton, .text = hg::move(txt) });
	actions->addChild(_reset);

	/**/

	auto lower { make_sptr<uikit::HorizontalLayout>() }; {
		lower->set<attr::BoxLayout::minWidth>({ ReflowUnitType::eAbsolute, 72.F + 4.F + 16.F });
		lower->set<attr::BoxLayout::maxWidth>({ ReflowUnitType::eRelative, 1.F });
		lower->set<attr::BoxLayout::minHeight>({ ReflowUnitType::eAbsolute, field_height });
		lower->set<attr::BoxLayout::maxHeight>({ ReflowUnitType::eAbsolute, field_height });
	}

	_content->addChild(lower);

	_input = makeField();
	lower->addChild(_input);
}

string InputAsset::getTag() const noexcept {
	return std::format(R"(InputAsset <{:#x}>)", reinterpret_cast<u64>(this));
}

EventReply InputAsset::invokeOnDrop(ref<const DragDropEvent> event_) {

	if (not event_._payload.is<engine::input::event::DragDropEventTextPayload>()) {
		return Input<AssetGuid>::invokeOnDrop(event_);
	}

	/**/

	const auto& payload = event_._payload.as<engine::input::event::DragDropEventTextPayload>();
	const auto& text = payload.data;

	if (not text.starts_with("asset://")) {
		return Input<AssetGuid>::invokeOnDrop(event_);
	}

	static constexpr auto pathIdx = sizeof("asset://") - 1;

	const auto pathText = fromByteString(text.substr(pathIdx));
	auto pathValue = pathText.has_value() ? fs::Path::fromUtf8(*pathText) : None;
	if (not pathValue.has_value()) {
		IM_CORE_WARN("Invalid encoded asset url.");
		return EventResponse::eConsumed;
	}

	fs::Url parsed {
		"asset"sv,
		::hg::move(pathValue).value()
	};

	if (parsed.path().empty() || parsed.path().hasParent()) {
		IM_CORE_WARN("Invalid encoded asset url.");
		return EventResponse::eConsumed;
	}

	// Note: Asset guids are ASCII; a path that is not UTF-8 cannot name one.
	const auto guidText = parsed.path().toUtf8();
	if (not guidText.has_value()) {
		IM_CORE_WARN("Invalid asset guid.");
		return EventResponse::eConsumed;
	}

	const auto guidBytes = toByteString(*guidText);

	const AssetGuid guid = decodeGuid4228(guidBytes);
	if (guid == invalid_asset_guid) {
		IM_CORE_WARN("Invalid asset guid.");
		return EventResponse::eConsumed;
	}

	/**/

	const auto asset = Assets::get()->getRegistry()->findAssetByGuid(guid);

	if (asset == None) {
		IM_CORE_WARNF("Unknown asset guid `{}`.", guidBytes);
		return EventResponse::eConsumed;
	}

	if (not std::ranges::contains(_acceptedTypes, (*asset)->getTypeId())) {
		IM_CORE_WARN("Invalid asset type.");
		return EventResponse::eConsumed;
	}

	/**/

	setValue(guid);
	markAsDirty();

	/* Warning: Temporary */
	if (_callback) {
		_callback(guid);
	}
	/* !Warning: Temporary */

	return EventResponse::eConsumed;
}

EventReply InputAsset::invokeOnDragOver(ref<const DragDropEvent> event_) {
	return Input<AssetGuid>::invokeOnDragOver(event_);
}

//const ptr<const Children> InputAsset::children() const {
//	return &_children;
//}

void InputAsset::render(const ptr<ReflowCommandBuffer> cmd_) {
	_content->render(cmd_);
}

PrefetchSizing InputAsset::prefetchSizing(ReflowAxis axis_, ref<const ReflowState> state_) const {
	::hg::todo_panic();
}

engine::reflow::PassPrefetchSizing InputAsset::passPrefetchSizing(
	engine::reflow::ReflowAxis axis_,
	ref<const engine::reflow::ReflowPassState> passState_
) const {
	::hg::todo_panic();
}

void InputAsset::computeSizing(ReflowAxis axis_, ref<const ReflowPassState> passState_) {
	::hg::todo_panic();
}

void InputAsset::applyLayout(ref<ReflowState> state_) {
	::hg::todo_panic();
}

math::fvec2 InputAsset::getShrinkFactor() const noexcept {
	return _content->getShrinkFactor();
}

math::fvec2 InputAsset::getGrowFactor() const noexcept {
	return _content->getGrowFactor();
}

void InputAsset::enable() {
	Input<AssetGuid>::enable();
	_input->enable();
}

void InputAsset::disable() {
	Input<AssetGuid>::disable();
	_input->disable();
}

void InputAsset::markAsDirty() {
	Input<AssetGuid>::markAsDirty();
	_input->markAsDirty();
}

void InputAsset::markAsPristine() {
	Input<AssetGuid>::markAsPristine();
	_input->markAsPristine();
}

void InputAsset::markAsTouched() {
	Input<AssetGuid>::markAsTouched();
	_input->markAsTouched();
}

void InputAsset::markAsUntouched() {
	Input<AssetGuid>::markAsUntouched();
	_input->markAsUntouched();
}

void InputAsset::reset() {
	Input<AssetGuid>::reset();
	_input->reset();
}

void InputAsset::updateValueAndValidity(const bool propagate_, const bool emit_) {
	Input::updateValueAndValidity(propagate_, emit_);
	_input->updateValueAndValidity(propagate_, emit_);
}

reflow::Input<AssetGuid>::input_type InputAsset::value() const noexcept {
	return _value;
}

void InputAsset::setValue(cref<AssetGuid> assetGuid_) {
	_value = assetGuid_;
	_input->setValue(std::format(R"(<<{}-{}-{}-{}>>)", _value.pre, _value.c0, _value.c1, _value.post));

	/**/

	const auto query = Heliogrim::assets()[assetGuid_];
	if (query.flags & AssetDatabaseResultType::eSuccess && query.value.isValid()) {

		const auto name = query.value.getAssetRef()->getAssetName();
		if (name.empty()) {
			return;
		}

		_input->setValue(string { name });
	}
}

cref<Vector<AssetTypeId>> InputAsset::acceptedTypes() const noexcept {
	return _acceptedTypes;
}

void InputAsset::addAcceptedType(AssetTypeId typeId_) {
	if (std::ranges::contains(_acceptedTypes, typeId_)) {
		return;
	}

	_acceptedTypes.push_back(typeId_);
}

void InputAsset::dropAcceptedType(AssetTypeId typeId_) {
	const auto sub = std::ranges::remove(_acceptedTypes, typeId_);
	_acceptedTypes.erase(sub.end(), _acceptedTypes.end());
}

sptr<uikit::InputText> InputAsset::makeField() {

	auto field = uikit::makeInputText();

	auto& attr = field->getContent()->getLayoutAttributes();
	attr.update<attr::BoxLayout::minWidth>({ ReflowUnitType::eRelative, 1.F });
	attr.update<attr::BoxLayout::maxWidth>({ ReflowUnitType::eRelative, 1.F });
	attr.update<attr::BoxLayout::minHeight>({ ReflowUnitType::eAbsolute, field_height });
	attr.update<attr::BoxLayout::maxHeight>({ ReflowUnitType::eAbsolute, field_height });
	attr.update<attr::BoxLayout::padding>(Padding { 4.F, 2.F });

	return field;
}
