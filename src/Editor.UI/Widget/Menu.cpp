#include "Menu.hpp"

#include "MenuItem.hpp"
#include "MenuSpacer.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

editor::ui::Menu::Menu(
	mref<SharedPtr<uikit::Stack>> content_,
	mref<SharedPtr<uikit::VerticalLayout>> layout_
) :
	CompoundWidget(::hg::move(content_), ReflowClassList {}, nullptr),
	_selected(None),
	_layout(::hg::move(layout_)) {}

editor::ui::Menu::~Menu() = default;

string editor::ui::Menu::getTag() const noexcept {
	return std::format(R"(Menu <{:#x}>)", reinterpret_cast<u64>(this));
}

bool editor::ui::Menu::isFocusable() const noexcept {
	return true;
}

EventReply editor::ui::Menu::invokeOnKeyDown(ref<const engine::input::event::KeyboardEvent> event_) {

	namespace key = ::hg::engine::input::key;

	// Tab would focus a button inside a row, which shows no focus.
	if (event_._key == key::tab && (event_._modifier & ::hg::engine::input::mod::ctrl) == 0u) {
		return EventReply::consumed();
	}

	// A pick closes the popup that holds this menu.
	const auto self = shared_from_this();

	if (event_._key == key::left) {
		const auto opener = _openedBy.lock();
		if (opener == nullptr) {
			return EventResponse::eUnhandled;
		}

		opener->invokeOnSelected(false);
		opener->dropHover();
		opener->setHighlighted(true);
		return EventReply::consumed();
	}

	const auto items = rows();
	const auto lit = ::hg::FindIf(items.begin(), items.end(), [](const auto& row_) { return row_->isHighlighted(); });
	const auto found = lit != items.end();
	const auto at = static_cast<size_t>(lit - items.begin());

	if (not items.empty() && (event_._key == key::up || event_._key == key::down)) {
		const auto last = items.size() - 1uz;
		const auto next = event_._key == key::down ?
			(found ? std::min(at + 1uz, last) : 0uz) :
			(found ? std::max(at, 1uz) - 1uz : last);
		highlight(*items[next]);
		return EventReply::consumed();
	}

	if (found && event_._key == key::right && (*lit)->enterSubMenu()) {
		return EventReply::consumed();
	}

	if (found && event_._key == key::enter) {
		if (not (*lit)->enterSubMenu()) {
			// What a click does: the row runs its click listeners on button up.
			::hg::discard = (*lit)->invokeOnMouseButtonUp(
				engine::input::event::MouseButtonEvent { math::ivec2 { 0 }, 1u, false, 0u }
			);
		}
		return EventReply::consumed();
	}

	return EventResponse::eUnhandled;
}

Vector<SharedPtr<MenuItem>> editor::ui::Menu::rows() const {

	auto result = Vector<SharedPtr<MenuItem>> {};
	for (const auto& child : *_layout->children()) {
		if (auto row = Cast<MenuItem>(child)) {
			result.emplace_back(::hg::move(row));
		}
	}

	return result;
}

void editor::ui::Menu::highlight(ref<MenuItem> row_) {

	// Only the selection may hold an open submenu.
	if (_selected != None) {
		_selected->invokeOnSelected(false);
	}
	_selected = Some(row_);

	for (const auto& row : rows()) {
		// A resting mouse does not take the highlight back, its next move does.
		row->dropHover();
		row->setHighlighted(row.get() == &row_);
	}
}

void editor::ui::Menu::highlightFirst() {
	if (const auto items = rows(); not items.empty()) {
		highlight(*items.front());
	}
}

void editor::ui::Menu::clearHighlight() {
	for (const auto& row : rows()) {
		row->dropHover();
		row->setHighlighted(false);
	}
}

void editor::ui::Menu::setOpenedBy(mref<WeakPtr<MenuItem>> item_) {
	_openedBy = ::hg::move(item_);
}

void editor::ui::Menu::changeSelection(mref<Opt<ref<MenuItem>>> next_) {

	for (const auto& row : rows()) {
		row->setHighlighted(false);
	}

	if (_selected != None) {
		_selected->invokeOnSelected(false);
	}

	_selected = ::hg::move(next_);

	// Keys act in the menu whose row is lit, also after a hover.
	const auto window = std::static_pointer_cast<Window>(root());
	const auto focusSelf = [this, &window]() {
		if (window != nullptr) {
			WindowManager::get()->focus(window, shared_from_this());
		}
	};

	// A submenu returns the focus to where it was when it opened, so this menu takes it first.
	focusSelf();
	if (_selected != None) {
		_selected->invokeOnSelected(true);
		focusSelf();
	}
}

void editor::ui::Menu::addMenuItem(mref<SharedPtr<MenuItem>> menuItem_) {

	menuItem_->onMouseEnter(
		[this, item = menuItem_.get()](const auto& event_) {
			changeSelection(Some(*item));
			return EventResponse::eHandled;
		}
	);

	/**/

	_layout->addChild(::hg::move(menuItem_));
}

void editor::ui::Menu::addMenuSpacer(mref<SharedPtr<MenuSpacer>> menuSpacer_) {
	_layout->addChild(::hg::move(menuSpacer_));
}

void editor::ui::Menu::addMenuHeading(mref<SharedPtr<uikit::Text>> heading_) {
	_layout->addChild(::hg::move(heading_));
}

SharedPtr<editor::ui::Menu> editor::ui::makeMenu() {

	auto stack = make_sptr<uikit::Stack>();

	auto background = make_sptr<uikit::Surface>();
	background->component = "[Menu] > background";
	stack->addChild(::hg::move(background));

	auto layout = make_sptr<uikit::VerticalLayout>();
	layout->set<attr::BoxLayout::padding>(Padding { 4.F });
	layout->set<attr::BoxLayout::widthGrow>(1.F);
	stack->addChild(clone(layout));

	auto menu = make_sptr<Menu>(clone(stack), hg::move(layout));
	stack->setParent(menu);

	return menu;
}
