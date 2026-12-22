#include "InputText.hpp"

#include "../../UikitComponentNames.hpp"
#include "../../Desc/Surface.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Platform;
import Engine.Reflow;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	// The platform has to drop it too, or it commits later at a new caret or widget
	void endComposition(ref<TextEditModel> model_) {
		model_.setComposition({});
		if (auto platform = engine::Platform::get(); platform != None) {
			platform.value().clearTextComposition();
		}
	}
}

InputText::InputText(mref<SharedPtr<uikit::Stack>> content_, mref<SharedPtr<uikit::Text>> text_) :
	Input(hg::move(content_), ReflowClassList {}, nullptr),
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
	_edit() {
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
	return not state().isFocus() && isPristine() && state().isLayoutOrRenderPending();
}

void InputText::tick() {

	if (isTouched() && isPristine()) {
		markAsUntouched();
	}

	_edit.reset(value());
	showTextEdit(_edit, *_text, false);
}

SharedPtr<uikit::Stack> InputText::getContent() const noexcept {
	return std::static_pointer_cast<uikit::Stack>(_children.getChild());
}

InputText::input_type InputText::value() const noexcept {
	return getDataAttributes().valueOf<attr::InputData::value>();
}

void InputText::setValue(StringView next_) {
	if (getDataAttributes().update<attr::InputData::value>(String { next_ })) {
		markAsPending(true, true);
	}
}

ref<const TextEditModel> InputText::edit() const noexcept {
	return _edit;
}

void InputText::updateValueAndValidity(const bool propagate_, const bool emit_) {

	const auto next = StringView { _edit.text() };
	const auto& limits = getDataAttributes().valueOf<attr::InputData::limits>();

	// Limits count code points, as the edit model does
	const auto length = static_cast<String::size_type>(
		std::ranges::count_if(next, [](const char byte_) { return (byte_ & 0xC0) != 0x80; })
	);
	if (length < limits.min || limits.max < length) {
		settleStatus(InputControlStatus::eInvalid);
		return;
	}

	/**/

	settleStatus(InputControlStatus::eValid);
	setValue(next);
	::hg::discard = _emitter.emit(ReflowEventNames::InputChangeEvent, InputChangeEvent { shared_from_this() });

	markAsPristine();
}

Widget::listen_handle_type InputText::onInputChange(listen_fn_type<InputChangeEvent> listenFn_) {
	return _emitter.on(ReflowEventNames::InputChangeEvent, hg::move(listenFn_));
}

EventReply InputText::invokeOnKeyDown(ref<const KeyboardEvent> event_) {

	if (not state().isFocus()) {
		return EventResponse::eUnhandled;
	}

	const auto [reply, action] = routeTextEditKey(_edit, event_, platformTextClipboard());
	if (action == TextEditKeyAction::eUnhandled) {
		return reply;
	}

	if (action == TextEditKeyAction::eEdited) {
		markAsDirty();

	} else if (action == TextEditKeyAction::eCommit) {
		updateValueAndValidity(true, true);

	} else if (action == TextEditKeyAction::eCancel) {
		_edit.reset(value());
		settleStatus(InputControlStatus::eValid);
		markAsPristine();
	}

	showTextEdit(_edit, *_text, true);
	return reply;
}

EventReply InputText::invokeOnTextInput(ref<const TextInputEvent> event_) {

	if (not state().isFocus()) {
		return EventResponse::eUnhandled;
	}

	if (event_._composing) {
		_edit.setComposition(event_._text);

	} else if (_edit.insert(event_._text)) {
		markAsDirty();
	}

	showTextEdit(_edit, *_text, true);
	return EventResponse::eConsumed;
}

EventReply InputText::invokeOnMouseButtonDown(ref<const MouseEvent> event_) {

	// The focus gaining click leaves the select-all of invokeOnFocus
	if (not state().isFocus()) {
		_downBeforeFocus = true;
		return EventResponse::eUnhandled;
	}

	if (std::exchange(_keepSelection, false) || event_._button != input::mouse::left) {
		return EventResponse::eUnhandled;
	}

	// The hit test has to measure the model text, so an open composition is cancelled
	if (not _edit.composition().empty()) {
		endComposition(_edit);
		showTextEdit(_edit, *_text, true);
	}

	const auto origin = _text->getLayoutState().layoutOffset.x +
		_text->getLayoutAttributes().valueOf<attr::BoxLayout::padding>().x;
	_edit.setCaret(
		_text->hitIndex(static_cast<f32>(event_._pointer.x) - origin),
		(event_._modifier & input::mod::shift) != 0u
	);

	showTextEdit(_edit, *_text, true);
	return EventResponse::eConsumed;
}

EventReply InputText::invokeOnMouseButtonUp(ref<const MouseEvent> event_) {

	// The focusing press is over, even if its down never got here (consumed in preview)
	_downBeforeFocus = false;
	_keepSelection = false;
	return Input::invokeOnMouseButtonUp(event_);
}

EventReply InputText::invokeOnFocus(cref<FocusEvent> event_) {

	// A rejected buffer stays for the user to fix
	if (isPristine()) {
		_edit.reset(value());
	}

	_edit.setMaxCodePoints(getDataAttributes().valueOf<attr::InputData::limits>().max);
	_edit.selectAll();
	// Pressed without a down yet: the focusing click is still to come
	_keepSelection = state().isPressed() && not std::exchange(_downBeforeFocus, false);

	showTextEdit(_edit, *_text, true);
	return Input::invokeOnFocus(event_);
}

EventReply InputText::invokeOnBlur(cref<FocusEvent> event_) {

	if (not _edit.composition().empty()) {
		endComposition(_edit);
	}
	if (isDirty()) {
		updateValueAndValidity(true, true);
	}

	showTextEdit(_edit, *_text, false);
	return Input::invokeOnBlur(event_);
}

void InputText::onAttachDataWatcher(ref<engine::reflow::DataWatcher> watcher_) {
	if (getDataAttributes().queryOf<attr::InputData::value>() != nullptr) {
		watcher_.attach(this, getDataAttributes().get<attr::InputData::value>());
	}
	Input::onAttachDataWatcher(watcher_);
}
void InputText::onDetachDataWatcher(ref<engine::reflow::DataWatcher> watcher_) {
	if (getDataAttributes().queryOf<attr::InputData::value>() != nullptr) {
		watcher_.detach(getDataAttributes().get<attr::InputData::value>());
	}
	Input::onDetachDataWatcher(watcher_);
}

/**/

SharedPtr<InputText> uikit::makeInputText() {

	const auto content = make_sptr<uikit::Stack>();
	content->getLayoutAttributes().update<engine::reflow::attr::BoxLayout::placement>(ReflowPlacement::eMiddleLeft);

	auto text = make_sptr<uikit::Text>();
	text->getStaticClassList().add(UikitComponentNames::fieldText);

	auto result = make_sptr<InputText>(clone(content), clone(text));
	text->stateHost = result;
	content->setParent(result);
	content->addChild(uikit::makeFieldSurface(*result));
	content->addChild(hg::move(text));

	return result;
}
