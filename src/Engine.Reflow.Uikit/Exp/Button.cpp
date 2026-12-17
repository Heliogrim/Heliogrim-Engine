#include "Button.hpp"

#include "../Atom/Layout/BoxLayout.hpp"
#include "../Desc/Surface.hpp"

import Engine.Common;
import Engine.Reflow;

using namespace hg::engine::reflow;
using namespace hg;

uikit::Button::Button() = default;

uikit::Button::~Button() = default;

string uikit::Button::getTag() const noexcept {
	return std::format(R"(Button <{:#x}>)", reinterpret_cast<u64>(this));
}

bool uikit::Button::isFocusable() const noexcept {
	// Buttons keep no disabled state.
	return true;
}

Opt<ref<const theming::ThemeProvisioner>> uikit::Button::findParentProvisioner() const noexcept {
	return hasParent() ? parent()->cachedUpdateNearestProvisioner(false) : None;
}

Opt<ref<const theming::ThemeProvisioner>> uikit::Button::cachedUpdateNearestProvisioner(
	[[maybe_unused]] bool localInvalidate_
) noexcept {

	const auto parentProvisioner = findParentProvisioner();
	setLocalContextParent(parentProvisioner.has_value() ? Some(parentProvisioner->getContext()) : None);

	return Some(*this);
}

void uikit::Button::onStyleStatesChanged() {
	Stack::onStyleStatesChanged();

	// Surfaces which follow their host re-resolve against the changed states.
	for (const auto& child : *children()) {
		if (const auto surface = std::dynamic_pointer_cast<Surface>(child); surface && surface->inheritStates) {
			surface->onStyleStatesChanged();
		}
	}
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
