#include "Button.hpp"

#include "../Atom/Image.hpp"
#include "../Atom/Text.hpp"
#include "../Atom/Layout/BoxLayout.hpp"
#include "../Desc/Surface.hpp"

import Engine.Common;
import Engine.Reflow;

using namespace hg::engine::reflow;
using namespace hg;

namespace {
	void forwardStates(ref<const hg::engine::reflow::Widget> host_, ref<hg::engine::reflow::Widget> widget_);
}

uikit::Button::Button() = default;

uikit::Button::~Button() = default;

string uikit::Button::getTag() const noexcept {
	return std::format(R"(Button <{:#x}>)", reinterpret_cast<u64>(this));
}

bool uikit::Button::isFocusable() const noexcept {
	return isEnabled();
}

void uikit::Button::setEnabled(const bool enabled_) {
	setStyleState(InteractiveStateFlagBits::eDisable, not enabled_);
}

bool uikit::Button::isEnabled() const noexcept {
	return not (styleStates() & InteractiveStateFlagBits::eDisable);
}

void uikit::Button::onStyleStatesChanged() {
	Stack::onStyleStatesChanged();

	// Surfaces, texts and images which follow this host re-resolve against the changed states.
	forwardStates(*this, *this);
}

SharedPtr<uikit::Button> uikit::makeButton(
	mref<Variant<TextButtonCreateOptions, ImageButtonCreateOptions, ButtonCreateOptions>> options_
) {

	auto button = make_sptr<uikit::Button>();
	const auto addSurface = [&](const StringView component_) {
		if (not component_.empty()) {
			button->addChild(uikit::makeStateSurface(component_));
		}
	};

	::hg::move(options_).apply(
		Overloaded {
			[&](TextButtonCreateOptions& textOptions_) {
				addSurface(textOptions_.component);
				button->addChild(::hg::move(textOptions_.text));
			},
			[&](ImageButtonCreateOptions& imageOptions_) {
				addSurface(imageOptions_.component);
				button->addChild(::hg::move(imageOptions_.image));
			},
			[&](ButtonCreateOptions& customOptions_) {
				addSurface(customOptions_.component);
				button->addChild(::hg::move(customOptions_.children));
			}
		}
	);

	return button;
}

/**/

namespace {
	void forwardStates(ref<const hg::engine::reflow::Widget> host_, ref<hg::engine::reflow::Widget> widget_) {
		for (const auto& child : *widget_.children()) {
			if (const auto surface = std::dynamic_pointer_cast<uikit::Surface>(child); surface && surface->inheritStates) {
				surface->onStyleStatesChanged();
			} else if (const auto text = std::dynamic_pointer_cast<uikit::Text>(child); text && text->stateHost.lock().get() == &host_) {
				text->onStyleStatesChanged();
			} else if (const auto image = std::dynamic_pointer_cast<uikit::Image>(child);
				image && image->stateHost.lock().get() == &host_) {
				image->onStyleStatesChanged();
			}

			forwardStates(host_, *child);
		}
	}
}
