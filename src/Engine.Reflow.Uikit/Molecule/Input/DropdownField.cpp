#include "DropdownField.hpp"

#include "TextEditInternal.hpp"
#include "../../UikitComponentNames.hpp"

import Engine.Common;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow;
using namespace hg;

uikit::DropdownField::DropdownField() :
	InheritMeta(ReflowClassList { UikitComponentNames::fieldHost }) {}

uikit::DropdownField::~DropdownField() = default;

string uikit::DropdownField::getTag() const noexcept {
	return std::format(R"(DropdownField <{:#x}>)", reinterpret_cast<u64>(this));
}

sptr<uikit::Text> uikit::DropdownField::valueText() const noexcept {
	return _text;
}

sptr<uikit::Text> uikit::DropdownField::caretText() const noexcept {
	return _caret;
}

void uikit::DropdownField::setEnabled(const bool enabled_) {
	setStyleState(InteractiveStateFlagBits::eDisable, not enabled_);
}

void uikit::DropdownField::show(const StringView text_, const bool mixed_) {
	showMixedKey(*_text, mixed_, UikitComponentNames::fieldText);
	_text->setText(String { text_ });
}

void uikit::DropdownField::build(ref<InputBase> input_, const StringView text_) {
	_text = make_sptr<Text>(ReflowClassList { UikitComponentNames::fieldText }, nullptr);
	_caret = make_sptr<Text>(ReflowClassList { UikitComponentNames::dropdownCaret }, nullptr);
	_caret->setText(String { "▾" });
	_text->setText(String { text_ });

	buildFieldContent(
		input_, *this, clone(_text), clone(_caret), nullptr, false, UikitComponentNames::fieldPad
	);
}
