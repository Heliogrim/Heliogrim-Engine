#include "ClickChip.hpp"

#include "EditorIcon.hpp"
#include "../EditorUiComponentNames.hpp"

import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

ClickChip::ClickChip() = default;

ClickChip::~ClickChip() = default;

string ClickChip::getTag() const noexcept {
	return std::format(R"(ClickChip <{:#x}>)", reinterpret_cast<u64>(this));
}

void ClickChip::build(String label_, const StringView icon_, const bool fill_) {

	set<attr::BoxLayout::widthShrink>(0.F);
	set<attr::BoxLayout::heightShrink>(0.F);
	set<attr::BoxLayout::placement>(ReflowPlacement::eTopLeft);
	addChild(
		uikit::makeStateSurface(fill_ ? EditorUiComponentNames::clickChipMore : EditorUiComponentNames::clickChip)
	);

	const auto textClass = fill_ ? EditorUiComponentNames::clickChipMoreText : EditorUiComponentNames::clickChipText;
	_label = make_sptr<uikit::Text>(ReflowClassList { textClass }, nullptr);
	_label->setText(::hg::move(label_));
	_label->stateHost = weak_from_this();
	_label->set<attr::BoxLayout::widthShrink>(1.F);
	_label->set<attr::BoxLayout::minWidth>({ ReflowUnitType::eAbsolute, 0.F });

	auto row = make_sptr<uikit::HorizontalLayout>();
	if (fill_) {
		row->set<attr::BoxLayout::widthGrow>(1.F);
		_label->set<attr::BoxLayout::widthGrow>(1.F);
	}
	row->set<attr::BoxLayout::widthShrink>(1.F);
	row->set<attr::BoxLayout::minWidth>({ ReflowUnitType::eAbsolute, 0.F });
	row->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);
	row->set<attr::FlexLayout::colGap>(0.F);
	row->addChild(uikit::makeSpacer(EditorUiComponentNames::clickChipPad));

	if (not icon_.empty()) {
		row->addChild(makeIcon(icon_, EditorUiComponentNames::clickChipIcon, *this));
		row->addChild(uikit::makeSpacer(EditorUiComponentNames::clickChipGap));
	}

	row->addChild(_label);
	row->addChild(uikit::makeSpacer(EditorUiComponentNames::clickChipPad));
	addChild(::hg::move(row));
}

void ClickChip::setLabel(String label_) {
	if (_label != nullptr) {
		_label->setText(::hg::move(label_));
	}
}

void ClickChip::setOn(const bool on_) {
	setStyleState(InteractiveStateFlagBits::eSelected, on_);
}

String ClickChip::label() const {
	return _label != nullptr ? _label->getText() : String {};
}

sptr<ClickChip> editor::ui::makeClickChip(String label_, std::function<void()> onClick_, const StringView icon_) {
	auto chip = make_sptr<ClickChip>();
	chip->onClick = ::hg::move(onClick_);
	chip->build(::hg::move(label_), icon_);
	return chip;
}

sptr<ClickChip> editor::ui::makeMoreChip(std::function<void()> onClick_) {
	auto chip = make_sptr<ClickChip>();
	chip->onClick = ::hg::move(onClick_);
	chip->build({}, {}, true);
	chip->addChild(uikit::makeSpacer(EditorUiComponentNames::clickChipMoreWidth));
	return chip;
}
