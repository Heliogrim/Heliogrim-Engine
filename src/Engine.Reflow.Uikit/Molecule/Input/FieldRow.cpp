#include "FieldRow.hpp"

#include "FieldLabel.hpp"
#include "../../UikitComponentNames.hpp"
#include "../../Atom/Text.hpp"
#include "../../Desc/Surface.hpp"
#include "../Layout/Stack.hpp"

import Engine.Common;
import Engine.Reflow;

using namespace hg::engine::reflow;
using namespace hg;

uikit::FieldRow::FieldRow(Vector<wptr<InputBase>> inputs_) :
	InheritMeta(),
	_inputs(::hg::move(inputs_)) {}

uikit::FieldRow::~FieldRow() = default;

string uikit::FieldRow::getTag() const noexcept {
	return std::format(R"(FieldRow <{:#x}>)", reinterpret_cast<u64>(this));
}

sptr<uikit::FieldLabel> uikit::FieldRow::label() const noexcept {
	return _label;
}

sptr<uikit::VerticalLayout> uikit::FieldRow::controlColumn() const noexcept {
	return _controlColumn;
}

sptr<uikit::Text> uikit::FieldRow::messageText() const noexcept {
	return _message;
}

bool uikit::FieldRow::shouldTick() const noexcept {
	const auto wanted = wantedMessage();
	return wanted.empty() == showsMessage() || (not wanted.empty() && wanted != _message->getText());
}

void uikit::FieldRow::tick() {
	HorizontalLayout::tick();
	refresh();
}

void uikit::FieldRow::build(
	const StringView label_,
	ref<const Vector<SharedPtr<InputBase>>> inputs_,
	mref<SharedPtr<Widget>> control_
) {
	set<attr::BoxLayout::widthGrow>(1.F);
	set<attr::BoxLayout::heightShrink>(0.F);
	set<attr::FlexLayout::colGap>(0.F);
	// Label and control stay where they are while the message grows the row
	set<attr::FlexLayout::align>(ReflowAlignment::eStart);

	auto labelCell = make_sptr<HorizontalLayout>();
	labelCell->set<attr::FlexLayout::colGap>(0.F);
	labelCell->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);
	labelCell->set<attr::BoxLayout::widthGrow>(1.F);

	if (not inputs_.empty()) {
		_label = makeFieldLabel(label_, inputs_, shared_from_this());
		_label->set<attr::BoxLayout::widthGrow>(1.F);
		labelCell->addChild(_label);

	} else {
		auto text = make_sptr<Text>(ReflowClassList { UikitComponentNames::fieldLabelText }, nullptr);
		text->setText(String { label_ });
		text->stateHost = text;
		text->set<attr::BoxLayout::widthGrow>(1.F);
		labelCell->addChild(::hg::move(text));
	}

	// The theme sizes a Stack by its component name, a layout not
	auto labelColumn = make_sptr<Stack>(ReflowClassList { UikitComponentNames::fieldRowLabel });
	labelColumn->addChild(::hg::move(labelCell));

	_controlColumn = make_sptr<VerticalLayout>();
	_controlColumn->set<attr::BoxLayout::widthGrow>(1.F);
	_controlColumn->set<attr::BoxLayout::minWidth>(ReflowUnit { ReflowUnitType::eAbsolute, 0.F });
	_controlColumn->set<attr::FlexLayout::rowGap>(0.F);
	if (control_ == nullptr && not inputs_.empty()) {
		control_ = inputs_.front();
	}
	_controlColumn->addChild(::hg::move(control_));

	_message = make_sptr<Text>(ReflowClassList { UikitComponentNames::fieldRowMessage }, nullptr);
	_message->stateHost = _message;

	addChild(makeSpacer(UikitComponentNames::fieldRowPad));
	addChild(::hg::move(labelColumn));
	addChild(makeSpacer(UikitComponentNames::fieldRowGap));
	addChild(_controlColumn);
	addChild(makeSpacer(UikitComponentNames::fieldRowPad));

	refresh();
}

void uikit::FieldRow::refresh() {
	const auto wanted = wantedMessage();

	// An empty message is no child, so it takes no space
	if (wanted.empty()) {
		if (showsMessage()) {
			_controlColumn->removeChild(_message);
		}
		return;
	}

	_message->setText(String { wanted });
	if (not showsMessage()) {
		_controlColumn->addChild(_message);
	}
}

StringView uikit::FieldRow::wantedMessage() const noexcept {
	for (const auto& entry : _inputs) {
		if (const auto input = entry.lock(); input != nullptr && not input->message().empty()) {
			return input->message();
		}
	}
	return {};
}

bool uikit::FieldRow::showsMessage() const noexcept {
	return _controlColumn->children()->size() > 1uz;
}

SharedPtr<uikit::FieldRow> uikit::makeFieldRow(
	const StringView label_,
	Vector<SharedPtr<InputBase>> inputs_,
	SharedPtr<Widget> control_
) {
	std::erase(inputs_, nullptr);

	auto row = make_sptr<FieldRow>(Vector<wptr<InputBase>> { inputs_.begin(), inputs_.end() });
	row->build(label_, inputs_, ::hg::move(control_));
	return row;
}

SharedPtr<uikit::FieldRow> uikit::makeFieldRow(
	const StringView label_,
	ref<const SharedPtr<InputBase>> input_,
	SharedPtr<Widget> control_
) {
	return makeFieldRow(label_, Vector<SharedPtr<InputBase>> { input_ }, ::hg::move(control_));
}
