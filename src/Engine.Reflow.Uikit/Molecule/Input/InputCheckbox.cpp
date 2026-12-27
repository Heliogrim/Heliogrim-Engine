#include "InputCheckbox.hpp"

import Engine.Common;
import Engine.Reflow;

using namespace hg::engine::reflow;
using namespace hg;

uikit::InputCheckbox::InputCheckbox(SharedPtr<Checkbox> visual_) :
	InheritMeta(::hg::move(visual_)) {
	getContent()->onChange = [this](const CheckState state_) {
		pick(state_ == CheckState::eOn);
	};
}

uikit::InputCheckbox::~InputCheckbox() = default;

string uikit::InputCheckbox::getTag() const noexcept {
	return std::format(R"(InputCheckbox <{:#x}>)", reinterpret_cast<u64>(this));
}

void uikit::InputCheckbox::onLabelClick() {
	if (isEditable()) {
		pick(_mixed || not value());
	}
}

void uikit::InputCheckbox::present() {
	const auto state = _missing ? CheckState::eOff :
		_mixed ? CheckState::eMixed :
		value() ? CheckState::eOn : CheckState::eOff;

	if (const auto& box = getContent(); box->state() != state) {
		box->setState(state);
	}
}

SharedPtr<uikit::InputCheckbox> uikit::makeInputCheckbox(const CheckboxStyle style_, String label_) {
	auto visual = makeCheckbox(style_, ::hg::move(label_));
	auto input = make_sptr<InputCheckbox>(clone(visual));
	visual->setParent(input);
	return input;
}
