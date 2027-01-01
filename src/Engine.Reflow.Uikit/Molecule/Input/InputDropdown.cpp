#include "InputDropdown.hpp"

#include "DropdownList.hpp"
#include "TextEditInternal.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow;
using namespace hg;

uikit::InputDropdown::InputDropdown(SharedPtr<DropdownField> visual_, Vector<String> labels_) :
	InheritMeta(::hg::move(visual_)),
	_labels(::hg::move(labels_)) {}

uikit::InputDropdown::~InputDropdown() {
	closeMenu();
}

string uikit::InputDropdown::getTag() const noexcept {
	return std::format(R"(InputDropdown <{:#x}>)", reinterpret_cast<u64>(this));
}

bool uikit::InputDropdown::isFocusable() const noexcept {
	return isEditable();
}

void uikit::InputDropdown::setListAnchor(std::function<PopupAnchor()> anchor_) {
	_listAnchor = ::hg::move(anchor_);
}

void uikit::InputDropdown::openMenu() {

	if (_labels.empty() || _menu.has_value() || not isEditable()) {
		return;
	}

	const auto current = value();
	_openValue = current;
	_openMixed = _mixed;

	const auto highlighted = _mixed || current >= _labels.size() ? Opt<u32> { None } : Some(u32 { current });

	auto list = make_sptr<DropdownList>();
	list->build(
		_labels,
		highlighted,
		[this, self = weak_from_this()](const u32 index_) {
			// Choosing closes the list, which runs foreign listeners before this is used again
			if (const auto held = self.lock()) {
				choose(index_);
			}
		}
	);
	// The list lines up with the well, which sits inside the ring space; a bare field has none
	const auto& parts = *getContent()->children();
	const Widget& well = parts.empty() ? static_cast<const Widget&>(*this) : *parts.front();
	const auto anchor = _listAnchor ? _listAnchor() : anchorOf(well, PopupSide::eBelow, PopupAlign::eStart);
	list->set<attr::BoxLayout::minWidth>(ReflowUnit { ReflowUnitType::eAbsolute, anchor.size.x });

	const auto window = std::static_pointer_cast<Window>(root());
	_menu = WindowManager::get()->openPopup(
		window,
		::hg::move(list),
		anchor,
		weak_from_this(),
		None,
		[this, self = weak_from_this()]() {
			if (not self.expired()) {
				_menu = None;
			}
		}
	);
}

void uikit::InputDropdown::closeMenu() {
	if (const auto& manager = WindowManager::get(); _menu.has_value() && manager != nullptr) {
		manager->closePopup(*_menu);
	}
}

void uikit::InputDropdown::choose(const u32 index_) {
	closeMenu();

	// The current entry changes nothing, unless it ends a mixed state
	if (_mixed || index_ != value()) {
		pick(index_);
	}
}

void uikit::InputDropdown::disable() {
	closeMenu();
	InputChoice::disable();
}

void uikit::InputDropdown::setReadOnly(const bool readOnly_) {
	if (readOnly_) {
		closeMenu();
	}

	InputChoice::setReadOnly(readOnly_);
}

void uikit::InputDropdown::settleEdit() {
	closeMenu();
}

bool uikit::InputDropdown::highlightValue(const StringView part_) {
	return getContent()->valueText()->highlight(part_);
}

bool uikit::InputDropdown::isInUse() const noexcept {
	return isEditing() || _menu.has_value();
}

void uikit::InputDropdown::onStyleStatesChanged() {
	InputChoice::onStyleStatesChanged();

	// The texts resolve with this field's states, but only the field hears of a change.
	getContent()->valueText()->onStyleStatesChanged();
	getContent()->caretText()->onStyleStatesChanged();
}

EventReply uikit::InputDropdown::invokeOnKeyDown(ref<const KeyboardEvent> event_) {

	namespace key = ::hg::engine::input::key;

	const auto altDown = event_._key == key::down && (event_._modifier & ::hg::engine::input::mod::alt) != 0u;
	namespace mod = ::hg::engine::input::mod;
	const auto plain = (event_._modifier & (mod::ctrl | mod::alt)) == 0u;
	const auto opens = altDown || (plain && (event_._key == key::enter || event_._key == key::space));

	if (not isEditable() || not opens) {
		return EventResponse::eUnhandled;
	}

	openMenu();
	return EventReply::consumed();
}

EventReply uikit::InputDropdown::invokeOnMouseButtonDown(ref<const MouseEvent> event_) {

	if (event_._button != ::hg::engine::input::mouse::left || not isEditable()) {
		return InputChoice::invokeOnMouseButtonDown(event_);
	}

	if (_menu.has_value()) {
		closeMenu();

	} else {
		// Before the list opens, so the popup hands the focus back to this field
		WindowManager::get()->focus(std::static_pointer_cast<Window>(root()), shared_from_this());
		openMenu();
	}

	::hg::discard = InputChoice::invokeOnMouseButtonDown(event_);
	return EventResponse::eConsumed;
}

void uikit::InputDropdown::present() {
	const auto current = value();
	const auto mixed = _mixed && not _missing;

	auto text = StringView {};
	if (mixed) {
		text = mixedFieldWord;

	} else if (not _missing && current < _labels.size()) {
		text = _labels[current];
	}

	getContent()->show(text, mixed);

	// A list opened on another state would pick blindly
	if (_menu.has_value() && (_missing || current != _openValue || _mixed != _openMixed)) {
		closeMenu();
	}
}

SharedPtr<uikit::InputDropdown> uikit::makeInputDropdown(Vector<String> labels_) {
	const auto first = labels_.empty() ? String {} : String { labels_.front() };

	auto visual = make_sptr<DropdownField>();
	auto input = make_sptr<InputDropdown>(clone(visual), ::hg::move(labels_));
	visual->setParent(input);
	visual->build(*input, first);
	return input;
}
