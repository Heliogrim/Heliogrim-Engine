#include "InputIntegral.hpp"

#include <Engine.Common/Math/MathDefaultDefine.hpp>

#include "TextEditInternal.hpp"
#include "../../UikitComponentNames.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflow;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	[[nodiscard]] bool isIntegralCodePoint(const u32 codePoint_, const bool signed_) noexcept;

	// A paste the filter would only take in part is rejected as a whole, "2.5" must not become 25
	class IntegralClipboard final :
		public TextClipboard {
	private:
		bool _signed;

	public:
		explicit IntegralClipboard(const bool signed_) noexcept :
			_signed(signed_) {}

	public:
		[[nodiscard]] String get() const override {
			auto text = platformTextClipboard().get();
			const auto accepted = std::ranges::all_of(text, [this](const char byte_) {
				return isIntegralCodePoint(static_cast<u8>(byte_), _signed);
			});
			return accepted ? text : String {};
		}

		void set(const StringView utf8_) override {
			platformTextClipboard().set(utf8_);
		}
	};
}

InputIntegral::InputIntegral(mref<SharedPtr<uikit::Stack>> content_, mref<SharedPtr<uikit::Text>> text_) :
	Input(hg::move(content_), ReflowClassList {}, nullptr),
	Atom(
		{
			InputIntegralDataAttributes {
				math::vec2_t<s64> { std::numeric_limits<s64>::min(), std::numeric_limits<s64>::max() },
				InputIntegralPrecision::eS64,
				1,
				0.
			}
		},
		{},
		{}
	),
	_text(hg::move(text_)),
	_edit() {
	bindAttributeOwner(this);
	_edit.setFilter([this](const u32 codePoint_) {
		return isIntegralCodePoint(codePoint_, bounds().x < 0);
	});
}

InputIntegral::~InputIntegral() = default;

string InputIntegral::getTag() const noexcept {
	return std::format(R"(InputIntegral <{:#x}>)", reinterpret_cast<u64>(this));
}

bool InputIntegral::isFocusable() const noexcept {
	return isEnabled();
}

bool InputIntegral::shouldTick() const noexcept {
	return not state().isFocus() && isPristine() && state().isLayoutOrRenderPending();
}

void InputIntegral::tick() {

	if (isTouched() && isPristine()) {
		markAsUntouched();
	}

	_edit.reset(format(value()));
	showTextEdit(_edit, *_text, false);
}

SharedPtr<uikit::Stack> InputIntegral::getContent() const noexcept {
	return std::static_pointer_cast<uikit::Stack>(_children.getChild());
}

SharedPtr<uikit::Text> InputIntegral::valueText() const noexcept {
	return _text;
}

InputIntegral::input_type InputIntegral::value() const noexcept {
	return getDataAttributes().valueOf<attr::InputData::value>();
}

void InputIntegral::setValue(value_type next_) {
	if (getDataAttributes().update<attr::InputData::value>(next_)) {
		markAsPending(true, true);
	}
}

void InputIntegral::setEditText(const StringView text_) {
	if (not _edit.composition().empty()) {
		endTextComposition(_edit);
	}

	_edit.reset(text_);
	onEdited();
	showTextEdit(_edit, *_text, state().isFocus());
}

void InputIntegral::stepBy(const bool up_, const bool fine_, const bool coarse_) {

	const auto base = gestureBase();
	if (base == None) {
		return;
	}

	const auto step = getDataAttributes().valueOf<attr::InputData::step>();
	constexpr auto coarseMax = std::numeric_limits<s64>::max() / 10;
	// Ctrl wins over Shift
	const auto amount = coarse_ ? math::clamp(step, -coarseMax, coarseMax) * 10 : fine_ ? s64 { 1 } : step;
	// Nothing to add, so nothing to commit
	if (amount == 0) {
		return;
	}

	const auto from = base.value();
	// Wrapping arithmetic, then saturation where it wrapped
	const auto wrapped = static_cast<s64>(up_ ?
		static_cast<u64>(from) + static_cast<u64>(amount) :
		static_cast<u64>(from) - static_cast<u64>(amount));
	const auto rises = up_ == (amount >= 0);
	const auto overflowed = rises ? wrapped < from : wrapped > from;
	const auto target = not overflowed ? wrapped : rises ? std::numeric_limits<s64>::max() : std::numeric_limits<s64>::min();

	const auto range = bounds();
	const auto next = math::clamp(target, range.x, range.y);

	_gestureStart = base;
	commitValue(next, overflowed || next != target);
	_gestureStart = None;

	_edit.selectAll();
	showTextEdit(_edit, *_text, state().isFocus());
}

ref<const TextEditModel> InputIntegral::edit() const noexcept {
	return _edit;
}

InputIntegral::value_type InputIntegral::gestureDelta() const noexcept {

	if (_gestureStart == None) {
		return 0;
	}

	// A start set by code may lie far outside the limits, so the difference wraps instead of overflowing
	return static_cast<s64>(static_cast<u64>(value()) - static_cast<u64>(_gestureStart.value()));
}

void InputIntegral::updateValueAndValidity(const bool propagate_, const bool emit_) {

	const auto parsed = parse();
	if (parsed == None) {
		settleStatus(InputControlStatus::eInvalid);
		return;
	}

	commitValue(parsed.value(), false);
}

Widget::listen_handle_type InputIntegral::onInputChange(listen_fn_type<InputChangeEvent> listenFn_) {
	return _emitter.on(ReflowEventNames::InputChangeEvent, hg::move(listenFn_));
}

EventReply InputIntegral::invokeOnKeyDown(ref<const KeyboardEvent> event_) {

	if (not state().isFocus()) {
		return EventResponse::eUnhandled;
	}

	// Enter accepts the composed text first, then commits like any other Enter
	if (auto composed = takeCompositionOnEnter(_edit, event_); not composed.empty()) {
		static_cast<void>(invokeOnTextInput(TextInputEvent { ::hg::move(composed), false }));
	}

	auto clipboard = IntegralClipboard { bounds().x < 0 };
	const auto [reply, action] = routeTextEditKey(_edit, event_, clipboard);
	if (action == TextEditKeyAction::eUnhandled) {
		const auto up = event_._key == input::key::up;
		if (not up && event_._key != input::key::down) {
			return reply;
		}

		const auto coarse = (event_._modifier & input::mod::ctrl) != 0u;
		// An IME composition keeps its arrows, but a Ctrl chord must not reach the editor shortcuts
		if (not _edit.composition().empty()) {
			return coarse ? EventReply::consumed() : reply;
		}

		stepBy(up, (event_._modifier & input::mod::shift) != 0u, coarse);
		return EventReply::consumed();
	}

	if (action == TextEditKeyAction::eEdited) {
		onEdited();

	} else if (action == TextEditKeyAction::eCommit) {
		// The shown text is rounded, so it is only written back after an edit
		if (isDirty()) {
			updateValueAndValidity(true, true);
		}
		_edit.selectAll();

	} else if (action == TextEditKeyAction::eCancel) {
		// A pristine field has nothing to revert, so Escape leaves it
		if (not isDirty()) {
			return EventReply { reply }.withFocus(textEditEscapeTarget(shared_from_this()));
		}

		_edit.reset(format(value()));
		settleStatus(InputControlStatus::eValid);
		markAsPristine();
	}

	showTextEdit(_edit, *_text, true);
	return reply;
}

EventReply InputIntegral::invokeOnTextInput(ref<const TextInputEvent> event_) {

	if (not state().isFocus()) {
		return EventResponse::eUnhandled;
	}

	if (event_._composing) {
		_edit.setComposition(event_._text);

	} else if (_edit.insert(event_._text)) {
		onEdited();
	}

	showTextEdit(_edit, *_text, true);
	return EventResponse::eConsumed;
}

EventReply InputIntegral::invokeOnMouseButtonDown(ref<const MouseEvent> event_) {
	return pressTextClick(_downBeforeFocus, _keepSelection, state().isFocus(), _edit, *_text, event_);
}

EventReply InputIntegral::invokeOnMouseButtonUp(ref<const MouseEvent> event_) {
	releaseTextClick(_downBeforeFocus, _keepSelection);
	return Input::invokeOnMouseButtonUp(event_);
}

EventReply InputIntegral::invokeOnFocus(cref<FocusEvent> event_) {

	// A rejected buffer stays for the user to fix
	if (isPristine()) {
		_edit.reset(format(value()));
	}

	_edit.selectAll();
	focusTextClick(_downBeforeFocus, _keepSelection, state().isPressed());

	showTextEdit(_edit, *_text, true);
	return Input::invokeOnFocus(event_);
}

EventReply InputIntegral::invokeOnBlur(cref<FocusEvent> event_) {

	if (not _edit.composition().empty()) {
		endTextComposition(_edit);
	}

	if (isDirty()) {
		updateValueAndValidity(true, true);
	}

	showTextEdit(_edit, *_text, false);
	return Input::invokeOnBlur(event_);
}

void InputIntegral::onAttachDataWatcher(ref<engine::reflow::DataWatcher> watcher_) {
	if (getDataAttributes().queryOf<attr::InputData::value>() != nullptr) {
		watcher_.attach(this, getDataAttributes().get<attr::InputData::value>());
	}
	Input::onAttachDataWatcher(watcher_);
}
void InputIntegral::onDetachDataWatcher(ref<engine::reflow::DataWatcher> watcher_) {
	if (getDataAttributes().queryOf<attr::InputData::value>() != nullptr) {
		watcher_.detach(getDataAttributes().get<attr::InputData::value>());
	}
	Input::onDetachDataWatcher(watcher_);
}

void InputIntegral::onEdited() {
	markAsDirty();
	setStyleState(InteractiveStateFlagBits::eWarning, false);
	settleStatus(parse() == None ? InputControlStatus::eInvalid : InputControlStatus::eValid);
}

math::vec2_t<s64> InputIntegral::bounds() const noexcept {

	const auto range = [this]<class Type_>(std::type_identity<Type_>) {
		const auto& limits = getDataAttributes().valueOf<attr::InputData::limits>();
		constexpr auto low = static_cast<s64>(std::numeric_limits<Type_>::min());
		constexpr auto high = std::cmp_greater(std::numeric_limits<Type_>::max(), std::numeric_limits<s64>::max()) ?
			std::numeric_limits<s64>::max() :
			static_cast<s64>(std::numeric_limits<Type_>::max());
		return math::vec2_t<s64> { std::max(limits.min, low), std::min(limits.max, high) };
	};

	switch (getDataAttributes().valueOf<attr::InputData::precision>()) {
		case InputIntegralPrecision::eS8: return range(std::type_identity<s8> {});
		case InputIntegralPrecision::eS16: return range(std::type_identity<s16> {});
		case InputIntegralPrecision::eS32: return range(std::type_identity<s32> {});
		case InputIntegralPrecision::eS64: return range(std::type_identity<s64> {});
		case InputIntegralPrecision::eU8: return range(std::type_identity<u8> {});
		case InputIntegralPrecision::eU16: return range(std::type_identity<u16> {});
		case InputIntegralPrecision::eU32: return range(std::type_identity<u32> {});
		case InputIntegralPrecision::eU64: return range(std::type_identity<u64> {});
		default: std::unreachable();
	}
}

Opt<s64> InputIntegral::parse() const noexcept {
	const auto result = parseNumber<s64>(_edit.text());
	if (result == None) {
		return None;
	}

	const auto range = bounds();
	if (result.value() < range.x || range.y < result.value()) {
		return None;
	}

	return result;
}

String InputIntegral::format(const s64 value_) const {
	return std::format(R"({})", value_);
}

Opt<InputIntegral::value_type> InputIntegral::gestureBase() const noexcept {
	return isDirty() ? parse() : SomeVal<value_type>(value());
}

void InputIntegral::commitValue(const value_type next_, const bool clamped_) {

	settleStatus(InputControlStatus::eValid);
	setValue(next_);
	markAsPristine();

	_edit.reset(format(next_));
	showTextEdit(_edit, *_text, state().isFocus());
	setStyleState(InteractiveStateFlagBits::eWarning, clamped_);

	// Last, a listener reads the settled field
	::hg::discard = _emitter.emit(ReflowEventNames::InputChangeEvent, InputChangeEvent { shared_from_this() });
}

/**/

SharedPtr<InputIntegral> uikit::makeInputIntegral(const StringView unit_) {

	const auto content = make_sptr<uikit::Stack>(ReflowClassList { UikitComponentNames::fieldHost });
	auto text = make_sptr<uikit::Text>(ReflowClassList { UikitComponentNames::fieldText }, nullptr);

	auto result = make_sptr<InputIntegral>(clone(content), clone(text));
	content->setParent(result);
	uikit::buildFieldContent(*result, *content, hg::move(text), unit_);

	return result;
}

/**/

namespace {
	bool isIntegralCodePoint(const u32 codePoint_, const bool signed_) noexcept {
		return (codePoint_ >= '0' && codePoint_ <= '9') || codePoint_ == '+' || (codePoint_ == '-' && signed_);
	}
}
