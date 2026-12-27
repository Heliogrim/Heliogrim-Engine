#include "InputSwitch.hpp"

import Engine.Common;
import Engine.Reflow;

using namespace hg::engine::reflow;
using namespace hg;

uikit::InputSwitch::InputSwitch(SharedPtr<Toggle> visual_) :
	InheritMeta(::hg::move(visual_)) {
	getContent()->onChange = [this](const bool on_) {
		pick(on_);
	};
}

uikit::InputSwitch::~InputSwitch() = default;

string uikit::InputSwitch::getTag() const noexcept {
	return std::format(R"(InputSwitch <{:#x}>)", reinterpret_cast<u64>(this));
}

void uikit::InputSwitch::onLabelClick() {
	if (isEditable()) {
		pick(_mixed || not value());
	}
}

void uikit::InputSwitch::present() {
	const auto toggle = getContent();
	toggle->setBlank(_missing);
	toggle->setMixed(_mixed);
	toggle->setOn(value());
}

SharedPtr<uikit::InputSwitch> uikit::makeInputSwitch() {
	auto visual = makeToggle();
	auto input = make_sptr<InputSwitch>(clone(visual));
	visual->setParent(input);
	return input;
}
