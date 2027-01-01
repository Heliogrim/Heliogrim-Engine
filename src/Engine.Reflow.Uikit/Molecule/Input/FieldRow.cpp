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

bool uikit::FieldRow::highlight(const StringView part_) {
	auto found = _name->highlight(part_);
	for (const auto& entry : _inputs) {
		if (const auto input = entry.lock(); input != nullptr) {
			found = input->highlightValue(part_) || found;
		}
	}
	return found;
}

bool uikit::FieldRow::isInUse() const {
	return isFocusInside(*this) || std::ranges::any_of(_inputs, [](const auto& entry_) {
		const auto input = entry_.lock();
		return input != nullptr && input->isInUse();
	});
}

void uikit::FieldRow::build(
	const StringView label_,
	ref<const Vector<SharedPtr<InputBase>>> inputs_,
	mref<SharedPtr<Widget>> control_
) {
	set<attr::BoxLayout::widthGrow>(1.F);
	set<attr::BoxLayout::heightShrink>(0.F);
	set<attr::FlexLayout::colGap>(0.F);

	auto labelCell = make_sptr<HorizontalLayout>();
	labelCell->set<attr::FlexLayout::colGap>(0.F);
	labelCell->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);
	labelCell->set<attr::BoxLayout::widthGrow>(1.F);

	if (not inputs_.empty()) {
		_label = makeFieldLabel(label_, inputs_, shared_from_this());
		_label->set<attr::BoxLayout::widthGrow>(1.F);
		labelCell->addChild(_label);
		_name = _label->labelText();

	} else {
		_name = make_sptr<Text>(ReflowClassList { UikitComponentNames::fieldLabelText }, nullptr);
		_name->setText(String { label_ });
		_name->stateHost = _name;
		_name->set<attr::BoxLayout::widthGrow>(1.F);
		labelCell->addChild(_name);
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

	// Label and control share a line, so the message below it moves neither
	auto line = make_sptr<HorizontalLayout>();
	line->set<attr::BoxLayout::widthGrow>(1.F);
	line->set<attr::FlexLayout::colGap>(0.F);
	line->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);
	line->addChild(::hg::move(labelColumn));
	line->addChild(makeSpacer(UikitComponentNames::fieldRowGap));
	line->addChild(_controlColumn);
	// Gives the line its least height, a layout takes none from the theme
	line->addChild(makeSpacer(UikitComponentNames::fieldRowControl));

	_message = make_sptr<Text>(ReflowClassList { UikitComponentNames::fieldRowMessage }, nullptr);
	_message->stateHost = _message;

	auto messageColumn = make_sptr<VerticalLayout>();
	messageColumn->set<attr::BoxLayout::widthGrow>(1.F);
	messageColumn->set<attr::BoxLayout::minWidth>(ReflowUnit { ReflowUnitType::eAbsolute, 0.F });
	messageColumn->set<attr::FlexLayout::rowGap>(0.F);
	messageColumn->addChild(_message);

	_messageLine = make_sptr<HorizontalLayout>();
	_messageLine->set<attr::BoxLayout::widthGrow>(1.F);
	_messageLine->set<attr::FlexLayout::colGap>(0.F);
	_messageLine->addChild(makeSpacer(UikitComponentNames::fieldRowMessageIndent));
	_messageLine->addChild(::hg::move(messageColumn));

	_lines = make_sptr<VerticalLayout>();
	_lines->set<attr::BoxLayout::widthGrow>(1.F);
	_lines->set<attr::BoxLayout::minWidth>(ReflowUnit { ReflowUnitType::eAbsolute, 0.F });
	_lines->set<attr::FlexLayout::rowGap>(0.F);
	_lines->addChild(::hg::move(line));

	addChild(makeSpacer(UikitComponentNames::fieldRowPad));
	addChild(_lines);
	addChild(makeSpacer(UikitComponentNames::fieldRowPad));

	refresh();
}

void uikit::FieldRow::refresh() {
	const auto wanted = wantedMessage();

	// An empty message is no child, so it takes no space
	if (wanted.empty()) {
		if (showsMessage()) {
			_lines->removeChild(_messageLine);
		}
		return;
	}

	_message->setText(String { wanted });
	if (not showsMessage()) {
		_lines->addChild(_messageLine);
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
	return _lines->children()->size() > 1uz;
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
