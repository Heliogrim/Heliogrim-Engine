#include "InputText.hpp"

#include "TextEditInternal.hpp"
#include "TextEditSteps.hpp"
#include "../../UikitComponentNames.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflow;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

InputText::InputText(
	mref<SharedPtr<uikit::Stack>> content_,
	mref<SharedPtr<uikit::Text>> text_,
	const StringView textKey_
) :
	InheritMeta(hg::move(content_), ReflowClassList {}, nullptr),
	Atom(
		{
			InputTextDataAttributes {
				math::vec2_t<String::size_type> {
					String::size_type { 0 }, std::numeric_limits<String::size_type>::max()
				},
				String {}
			}
		},
		{},
		{}
	),
	_text(
		hg::move(text_)
	),
	_edit(),
	_textKey(textKey_) {
	bindAttributeOwner(this);
	// Single line: pasted or typed control characters are dropped
	_edit.setFilter([](const u32 codePoint_) { return codePoint_ >= 0x20u && codePoint_ != 0x7Fu; });
	showTextEdit(_edit, *_text, false);
}

InputText::~InputText() = default;

string InputText::getTag() const noexcept {
	return std::format(R"(InputText <{:#x}>)", reinterpret_cast<u64>(this));
}

bool InputText::isFocusable() const noexcept {
	return isEnabled();
}

bool InputText::shouldTick() const noexcept {
	return isPristine() && state().isLayoutOrRenderPending();
}

void InputText::tick() {

	if (state().isFocus()) {
		TextEditSteps::tickFocused(*this);
		return;
	}

	if (isTouched() && isPristine()) {
		markAsUntouched();
	}

	_edit.reset(shownText());
	showEdit(false);
}

void InputText::onStyleStatesChanged() {
	InputBase::onStyleStatesChanged();

	// The value text resolves with this field's states, but only the field hears of a change.
	if (_text != nullptr) {
		_text->onStyleStatesChanged();
	}
}

SharedPtr<uikit::Stack> InputText::getContent() const noexcept {
	return std::static_pointer_cast<uikit::Stack>(_children.getChild());
}

SharedPtr<uikit::Text> InputText::valueText() const noexcept {
	return _text;
}

InputText::input_type InputText::value() const noexcept {
	return getDataAttributes().valueOf<attr::InputData::value>();
}

void InputText::setValue(StringView next_) {
	::hg::discard = getDataAttributes().update<attr::InputData::value>(String { next_ });
}

void InputText::setMixed(const bool mixed_) {

	if (_mixed == mixed_) {
		return;
	}

	_mixed = mixed_;

	if (not isDirty()) {
		if (not _edit.composition().empty()) {
			endTextComposition(_edit);
		}
		_edit.reset(shownText());
	}

	showEdit(state().isFocus());

	// Last, a listener may drop the field
	if (_mixed && isDirty() && _edit.text().empty()) {
		onEdited();
	}
}

void InputText::setPlaceholder(String placeholder_) {
	_placeholder = hg::move(placeholder_);
	showEdit(state().isFocus());
}

ref<const TextEditModel> InputText::edit() const noexcept {
	return _edit;
}

bool InputText::isEditing() const noexcept {
	return TextEditSteps::isEditing(*this);
}

bool InputText::highlightValue(const StringView part_) {
	// A placeholder is no value
	const auto isPlaceholder = _edit.text().empty() && _edit.composition().empty() && not _mixed;
	return _text->highlight(isPlaceholder ? StringView {} : part_);
}

void InputText::onBindingMissing(const StringView slot_, const bool missing_) {
	Input::onBindingMissing(slot_, missing_);
	TextEditSteps::onBindingMissing(*this, slot_);
}

void InputText::disable() {
	TextEditSteps::dropEdit(*this);
	Input::disable();
}

void InputText::setReadOnly(const bool readOnly_) {
	if (readOnly_) {
		TextEditSteps::dropEdit(*this);
	}
	Input::setReadOnly(readOnly_);
}

void InputText::reset() {

	if (_default == None || _missing) {
		return;
	}

	if (not _edit.composition().empty()) {
		endTextComposition(_edit);
	}

	_mixed = false;
	settleStatus(InputControlStatus::eValid);
	setValue(_default.value());
	markAsPristine();

	_edit.reset(shownText());
	showEdit(state().isFocus());

	// Last, a listener reads the settled field
	::hg::discard = _emitter.emit(ReflowEventNames::InputChangeEvent, InputChangeEvent { shared_from_this() });
}

void InputText::updateValueAndValidity(const bool propagate_, const bool emit_) {

	// Nothing typed over a mixed field: nothing to commit
	if (_mixed && _edit.text().empty()) {
		settleStatus(InputControlStatus::eValid);
		markAsPristine();
		return;
	}

	// A copy, and the field is held: check may change the text or drop the field
	const auto self = shared_from_this();
	const auto next = String { _edit.text() };

	if (check && next == shownText()) {
		settleStatus(InputControlStatus::eValid);
		markAsPristine();
		return;
	}

	if (const auto reason = refusalOf(next); not reason.empty()) {
		settleStatus(InputControlStatus::eInvalid);
		TextEditSteps::rejectEdit(*this, reason);
		return;
	}

	/**/

	settleStatus(InputControlStatus::eValid);
	_mixed = false;
	setValue(next);
	markAsPristine();

	// Last, a listener reads the settled field and may set it mixed again
	::hg::discard = _emitter.emit(ReflowEventNames::InputChangeEvent, InputChangeEvent { self });
}

Widget::listen_handle_type InputText::onInputChange(listen_fn_type<InputChangeEvent> listenFn_) {
	return _emitter.on(ReflowEventNames::InputChangeEvent, hg::move(listenFn_));
}

EventReply InputText::invokeOnKeyDown(ref<const KeyboardEvent> event_) {

	if (not state().isFocus() || not isEnabled()) {
		return EventResponse::eUnhandled;
	}

	// Enter accepts the composed text first, then commits like any other Enter
	if (auto composed = takeCompositionOnEnter(_edit, event_); not composed.empty()) {
		static_cast<void>(invokeOnTextInput(TextInputEvent { ::hg::move(composed), false }));
	}

	const auto [reply, action] = routeTextEditKey(_edit, event_, platformTextClipboard(), isReadOnly());
	if (action == TextEditKeyAction::eUnhandled) {
		return reply;
	}

	if (action == TextEditKeyAction::eCommit) {
		if (isDirty()) {
			updateValueAndValidity(true, true);
		}
		// A change listener may have moved the focus
		if (not state().isFocus()) {
			return reply;
		}

		_edit.selectAll();

	} else if (action == TextEditKeyAction::eCancel) {
		// A pristine field has nothing to revert, so Escape leaves it
		if (not isDirty()) {
			return EventReply { reply }.withFocus(textEditEscapeTarget(shared_from_this()));
		}

		TextEditSteps::dropEdit(*this);
	}

	showEdit(true);

	// Last, a listener may move the focus or disable the field
	if (action == TextEditKeyAction::eEdited) {
		onEdited();
	}
	return reply;
}

EventReply InputText::invokeOnTextInput(ref<const TextInputEvent> event_) {

	if (not state().isFocus() || not isEditable()) {
		return EventResponse::eUnhandled;
	}

	auto edited = false;
	if (event_._composing) {
		_edit.setComposition(event_._text);

	} else {
		edited = _edit.insert(event_._text);
	}

	showEdit(true);

	// Last, as for a key
	if (edited) {
		onEdited();
	}
	return EventResponse::eConsumed;
}

EventReply InputText::invokeOnMouseButtonDown(ref<const MouseEvent> event_) {
	auto reply = pressTextClick(
		_downBeforeFocus,
		_keepSelection,
		state().isFocus(),
		_edit,
		*_text,
		event_,
		emptyText()
	);
	showMixedKey(*_text, not emptyText().empty() && _edit.displayText().empty(), _textKey);
	return reply;
}

EventReply InputText::invokeOnMouseButtonUp(ref<const MouseEvent> event_) {
	releaseTextClick(_downBeforeFocus, _keepSelection);
	return Input::invokeOnMouseButtonUp(event_);
}

EventReply InputText::invokeOnFocus(cref<FocusEvent> event_) {

	// A rejected buffer stays for the user to fix
	if (isPristine()) {
		_edit.reset(shownText());
	}

	_edit.setMaxCodePoints(getDataAttributes().valueOf<attr::InputData::limits>().max);
	_edit.selectAll();
	focusTextClick(_downBeforeFocus, _keepSelection, state().isPressed());

	showEdit(true);
	return Input::invokeOnFocus(event_);
}

EventReply InputText::invokeOnBlur(cref<FocusEvent> event_) {

	TextEditSteps::commitEdit(*this);
	TextEditSteps::resetPristine(*this);

	showEdit(false);
	return Input::invokeOnBlur(event_);
}

void InputText::settleEdit() {
	TextEditSteps::settle(*this);
}

void InputText::onEdited() {

	// Emptied over a mixed field: back to mixed, nothing to commit
	if (_mixed && _edit.text().empty()) {
		settleStatus(InputControlStatus::eValid);
		markAsPristine();
		return;
	}

	markAsDirty();

	if (check) {
		// check may drop the field
		const auto self = shared_from_this();
		const auto refused = _edit.text() != shownText() && not refusalOf(String { _edit.text() }).empty();
		settleStatus(refused ? InputControlStatus::eInvalid : InputControlStatus::eValid);
	}
}

String InputText::shownText() const {
	return _missing || _mixed ? String {} : String { value() };
}

String InputText::refusalOf(const StringView text_) const {

	const auto& limits = getDataAttributes().valueOf<attr::InputData::limits>();

	// Limits count code points, as the edit model does
	const auto length = static_cast<String::size_type>(
		std::ranges::count_if(text_, [](const char byte_) { return (byte_ & 0xC0) != 0x80; })
	);
	if (limits.max < length) {
		return std::format("Must have at most {} characters.", limits.max);
	}

	if (length < limits.min) {
		return std::format("Must have at least {} characters.", limits.min);
	}

	// A copy: the handler may replace itself
	if (const auto ask = check) {
		return ask(text_);
	}

	return {};
}

StringView InputText::emptyText() const noexcept {

	// A missing value shows nothing
	if (_missing) {
		return {};
	}

	return _mixed ? mixedFieldWord : StringView { _placeholder };
}

void InputText::showEdit(const bool focused_) {
	const auto empty = emptyText();
	showMixedKey(*_text, not empty.empty() && _edit.displayText().empty(), _textKey);
	showTextEdit(_edit, *_text, focused_, empty);
}

/**/

SharedPtr<InputText> uikit::makeInputText(const StringView valueComponent_) {

	const auto content = make_sptr<uikit::Stack>(ReflowClassList { UikitComponentNames::fieldHost });
	auto text = make_sptr<uikit::Text>(ReflowClassList { valueComponent_ }, nullptr);

	auto result = make_sptr<InputText>(clone(content), clone(text), valueComponent_);
	content->setParent(result);
	uikit::buildFieldContent(
		*result, *content, hg::move(text), nullptr, nullptr, false, UikitComponentNames::fieldPad
	);

	return result;
}
