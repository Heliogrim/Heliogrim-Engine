#include "InputSelect.hpp"

#include "EditorUiEventNames.hpp"
#include "Builder/MenuBuilder.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflow;
import Engine.Reflow.Uikit;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

InputSelect::InputSelect(
	mref<SharedPtr<uikit::Stack>> content_,
	mref<SharedPtr<uikit::Text>> text_
) :
	Input(hg::move(content_), ReflowClassList {}, nullptr),
	Atom({}, {}, {}),
	_text(hg::move(text_)),
	_menu() {
	bindAttributeOwner(this);
}

InputSelect::~InputSelect() {
	closeMenu();
}

string InputSelect::getTag() const noexcept {
	return std::format(R"(InputSelect <{:#x}>)", reinterpret_cast<u64>(this));
}

bool InputSelect::shouldTick() const noexcept {
	return isPristine() && state().isLayoutOrRenderPending();
}

void InputSelect::tick() {

	if (isTouched() && isPristine()) {
		markAsUntouched();
	}

	const auto& dataValue = getDataAttributes().valueOf<attr::InputData::value>();
	_text->setText(_missing ? String {} : dataValue);
}

void InputSelect::openMenu() {

	assertd(not _menu.has_value());

	const auto window = std::static_pointer_cast<Window>(root());
	assertrt(window != nullptr);

	/**/

	auto menuBuilder = MenuBuilder {};
	const auto builderEvent = SelectMenuEvent { menuBuilder };

	const auto result = invokeOnSelectMenu(builderEvent);
	::hg::assertrt(result == EventResponse::eHandled || result == EventResponse::eConsumed);

	// The menu lines up with the well, which sits inside the ring space of the host
	const auto& well = (*(*children())[0]->children())[0];

	_menu = WindowManager::get()->openPopup(
		window,
		menuBuilder.construct(),
		anchorOf(*well, PopupSide::eBelow, PopupAlign::eStart),
		weak_from_this(),
		None,
		[this, self = weak_from_this()]() {
			if (not self.expired()) {
				_menu = None;
			}
		}
	);
}

void InputSelect::closeMenu() {
	// The manager is gone at shutdown, its router drops the popups itself.
	if (const auto& manager = WindowManager::get(); _menu.has_value() && manager != nullptr) {
		manager->closePopup(*_menu);
	}
}

// A pick from an open menu would still write to the target
void InputSelect::onBindingMissing(const StringView slot_, const bool missing_) {
	Input::onBindingMissing(slot_, missing_);
	if (slot_ == attr::InputData::value) {
		if (missing_) {
			closeMenu();
		}

		// A returning value equal to the old one marks nothing for tick()
		_text->setText(_missing ? String {} : getDataAttributes().valueOf<attr::InputData::value>());
	}
}

void InputSelect::disable() {
	closeMenu();
	Input::disable();
}

void InputSelect::setReadOnly(const bool readOnly_) {
	if (readOnly_) {
		closeMenu();
	}
	Input::setReadOnly(readOnly_);
}

void InputSelect::reset() {

	if (_default == None || _missing) {
		return;
	}

	closeMenu();
	_mixed = false;
	::hg::discard = getDataAttributes().update<attr::InputData::value>(String { _default.value() });
	markAsPristine();
	_text->setText(_default.value());

	// Last, a listener reads the settled field
	::hg::discard = _emitter.emit(ReflowEventNames::InputChangeEvent, InputChangeEvent { shared_from_this() });
}

void InputSelect::settleEdit() {
	closeMenu();
}

bool InputSelect::highlightValue(const StringView part_) {
	return _text->highlight(part_);
}

bool InputSelect::isInUse() const noexcept {
	return isEditing() || _menu.has_value();
}

Widget::listen_handle_type InputSelect::onInputChange(listen_fn_type<InputChangeEvent> listenFn_) {
	return _emitter.on(ReflowEventNames::InputChangeEvent, hg::move(listenFn_));
}

Widget::listen_handle_type InputSelect::onSelectMenu(listen_fn_type<SelectMenuEvent> listenFn_) {
	return _emitter.on(EditorUiEventNames::SelectMenuEvent, ::hg::move(listenFn_));
}

bool InputSelect::dropOnSelectMenu(listen_handle_type handle_) {
	return _emitter.off<SelectMenuEvent>(EditorUiEventNames::SelectMenuEvent, ::hg::move(handle_));
}

EventResponse InputSelect::invokeOnSelectMenu(ref<const SelectMenuEvent> event_) const {
	return _emitter.emit(EditorUiEventNames::SelectMenuEvent, event_);
}

bool InputSelect::isFocusable() const noexcept {
	return isEditable();
}

EventReply InputSelect::invokeOnFocus(cref<FocusEvent> event_) {
	// TODO: Check whether we still need this | Could replace mount button up
	return Input::invokeOnFocus(event_);
}

EventReply InputSelect::invokeOnMouseButtonDown(ref<const MouseEvent> event_) {

	if (event_._button != 1u || not isEditable()) {
		return Input::invokeOnMouseButtonDown(event_);
	}

	if (_menu.has_value()) {
		closeMenu();
	} else {
		// Focus first, so the popup's focus snapshot restores the select when the menu closes.
		WindowManager::get()->focus(std::static_pointer_cast<Window>(root()), shared_from_this());
		openMenu();
	}

	discard = Input::invokeOnMouseButtonDown(event_);
	return EventResponse::eConsumed;
}

EventReply InputSelect::invokeOnKeyDown(ref<const engine::input::event::KeyboardEvent> event_) {

	namespace key = ::hg::engine::input::key;
	const auto altDown = event_._key == key::down && (event_._modifier & ::hg::engine::input::mod::alt) != 0u;

	namespace mod = ::hg::engine::input::mod;
	const auto plain = (event_._modifier & (mod::ctrl | mod::alt)) == 0u;
	const auto opens = altDown || (plain && (event_._key == key::enter || event_._key == key::space));

	if (not isEditable() || _menu.has_value() || not opens) {
		return EventResponse::eUnhandled;
	}

	openMenu();
	return EventReply::consumed();
}

void InputSelect::updateValueAndValidity(bool propagate_, bool emit_) {
	Input<std::string>::updateValueAndValidity(propagate_, emit_);
}

Input<std::string>::input_type InputSelect::value() const noexcept {
	return getDataAttributes().valueOf<attr::InputData::value>();
}

SharedPtr<InputSelect> editor::ui::makeInputSelect() {

	const auto content = make_sptr<uikit::Stack>(ReflowClassList { uikit::UikitComponentNames::fieldHost });

	auto text = make_sptr<uikit::Text>(ReflowClassList { uikit::UikitComponentNames::fieldText }, nullptr);

	auto result = make_sptr<InputSelect>(clone(content), clone(text));
	content->setParent(result);
	uikit::buildFieldContent(
		*result, *content, hg::move(text), nullptr, nullptr, false, uikit::UikitComponentNames::fieldPad
	);

	return result;
}
