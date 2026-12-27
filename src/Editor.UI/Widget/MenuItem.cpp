#include "MenuItem.hpp"

#include "Menu.hpp"

import Engine.Reflow;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

MenuItem::MenuItem() :
	InheritMeta(ReflowClassList {}, nullptr),
	_subMenu() {}

MenuItem::~MenuItem() {
	hideSubMenu();
};

String MenuItem::getTag() const noexcept {
	return std::format(R"(MenuItem <{:#x}>)", reinterpret_cast<u64>(this));
}

void MenuItem::setContent(mref<SharedPtr<Widget>> content_) {
	content_->setParent(shared_from_this());
	auto prev = _children.setChild(::hg::move(content_));
	prev->setParent(nullptr);

	markAsPending(true, true);
}

void MenuItem::setSubMenu(mref<SharedPtr<Menu>> subMenu_) {
	_subMenu = ::hg::move(subMenu_);
}

void MenuItem::showSubMenu() {

	::hg::assertrt(not _subMenuPopup.has_value());

	auto window = std::static_pointer_cast<Window>(root());
	::hg::assertrt(window != nullptr);

	// The menu is reused, so it starts without the highlight of the last time.
	_subMenu->clearHighlight();
	_subMenu->setOpenedBy(std::static_pointer_cast<MenuItem>(shared_from_this()));

	_subMenuPopup = WindowManager::get()->openPopup(
		window,
		_subMenu,
		anchorOf(*this, PopupSide::eRight, PopupAlign::eStart),
		weak_from_this(),
		None,
		[this, self = weak_from_this()]() {
			if (not self.expired()) {
				_subMenuPopup = None;
			}
		}
	);
}

void MenuItem::hideSubMenu() {

	// The manager is gone at shutdown, its router drops the popups itself.
	if (const auto& manager = WindowManager::get(); _subMenuPopup.has_value() && manager != nullptr) {
		manager->closePopup(*_subMenuPopup);
	}
}

EventResponse MenuItem::invokeOnSelected(bool selected_) {

	if (selected_ && _subMenu != nullptr) {
		showSubMenu();
		return EventResponse::eHandled;
	}

	if (not selected_ && _subMenuPopup.has_value() && _subMenu != nullptr) {
		hideSubMenu();
		return EventResponse::eHandled;
	}

	return EventResponse::eUnhandled;
}

bool MenuItem::enterSubMenu() {

	if (_subMenu == nullptr) {
		return false;
	}

	// Opening it anew focuses it, also when a hover had opened it.
	hideSubMenu();
	showSubMenu();
	_subMenu->highlightFirst();
	return true;
}

bool MenuItem::isHighlighted() const {
	const auto mask = static_cast<u8>(InteractiveStateFlagBits::eHover) |
		static_cast<u8>(InteractiveStateFlagBits::eSelected);
	return std::ranges::any_of(*children(), [mask](const auto& content_) {
		return (content_->styleStates().unwrap & mask) != 0u;
	});
}

void MenuItem::setHighlighted(const bool highlighted_) {
	// The content carries the look of the row.
	for (const auto& content : *children()) {
		content->setStyleState(InteractiveStateFlagBits::eSelected, highlighted_);
	}
}

void MenuItem::dropHover() {
	const auto drop = [](ref<Widget> widget_) {
		if (widget_.state().isHover()) {
			widget_.state().unset(WidgetStateFlagBits::eHover);
			widget_.markAsPending(false, true);
			widget_.onStyleStatesChanged();
		}
	};

	drop(*this);
	for (const auto& content : *children()) {
		drop(*content);
	}
}

/**/

SharedPtr<MenuItem> editor::ui::makeMenuItem() {
	return make_sptr<MenuItem>();
}
