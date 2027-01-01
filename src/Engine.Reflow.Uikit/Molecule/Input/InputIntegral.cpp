#include "InputIntegral.hpp"

#include <Engine.Common/Math/MathDefaultDefine.hpp>

#include "TextEditInternal.hpp"
#include "TextEditSteps.hpp"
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

InputIntegral::InputIntegral(
	mref<SharedPtr<uikit::Stack>> content_,
	mref<SharedPtr<uikit::Text>> text_,
	mref<SharedPtr<uikit::Text>> unit_
) :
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
	_unit(hg::move(unit_)),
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
	return isPristine() && state().isLayoutOrRenderPending();
}

void InputIntegral::tick() {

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

void InputIntegral::onStyleStatesChanged() {
	InputBase::onStyleStatesChanged();

	// The value and unit texts resolve with this field's states, but only the field hears of a change.
	if (_text != nullptr) {
		_text->onStyleStatesChanged();
	}

	if (_unit != nullptr) {
		_unit->onStyleStatesChanged();
	}
}

SharedPtr<uikit::Stack> InputIntegral::getContent() const noexcept {
	return std::static_pointer_cast<uikit::Stack>(_children.getChild());
}

SharedPtr<uikit::Text> InputIntegral::valueText() const noexcept {
	return _text;
}

SharedPtr<uikit::Text> InputIntegral::unitText() const noexcept {
	return _unit;
}

InputIntegral::input_type InputIntegral::value() const noexcept {
	return getDataAttributes().valueOf<attr::InputData::value>();
}

void InputIntegral::setValue(value_type next_) {
	::hg::discard = getDataAttributes().update<attr::InputData::value>(next_);
}

void InputIntegral::setMixed(const bool mixed_) {

	if (_mixed == mixed_) {
		return;
	}

	_mixed = mixed_;

	if (isDirty()) {
		if (_mixed && _edit.text().empty()) {
			onEdited();
		}

	} else {
		if (not _edit.composition().empty()) {
			endTextComposition(_edit);
		}
		_edit.reset(shownText());
	}

	showEdit(state().isFocus());
}

void InputIntegral::setEditText(const StringView text_) {
	if (not _edit.composition().empty()) {
		endTextComposition(_edit);
	}

	_edit.reset(text_);
	onEdited();
	showEdit(state().isFocus());
}

void InputIntegral::stepBy(const bool up_, const bool fine_, const bool coarse_) {

	// A step would take the running scrub's gesture start with it
	if (_scrubbing) {
		return;
	}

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

	// From typed text the step is absolute
	if (isDirty()) {
		_mixed = false;
	}

	_gestureStart = base;
	commitValue(next, overflowed || next != target);
	_gestureStart = None;

	_edit.selectAll();
	showEdit(state().isFocus());
}

void InputIntegral::scrubBy(const f32 dx_, const u32 modifier_) {

	if (not _scrubbing) {
		const auto base = gestureBase();
		if (base == None) {
			return;
		}

		_gestureStart = base;
		_scrubAnchor = ScrubAnchor {
			.from = static_cast<f64>(base.value()),
			.factor = scrubFactor(modifier_)
		};
		_scrubRestore = value();
		_scrubWarned = styleStates() & InteractiveStateFlagBits::eWarning;
		_scrubTyped = None;
		_scrubMixed = _mixed;
		if (isDirty()) {
			_scrubTyped = String { _edit.text() };
			_mixed = false;
		}
		_scrubbing = true;
		setStyleState(InteractiveStateFlagBits::eDrag, true);
	}

	const auto step = getDataAttributes().valueOf<attr::InputData::step>();
	const auto range = bounds();
	const auto low = static_cast<f64>(range.x);
	const auto high = static_cast<f64>(range.y);
	const auto target = scrubTarget(
		_scrubAnchor,
		dx_,
		static_cast<f64>(step > 0 ? step : s64 { 1 }),
		modifier_,
		low,
		high
	);

	// Clamped before rounding, a target past the range of s64 cannot be converted
	const auto clamped = target < low || high < target;
	const auto next = target <= low ? range.x :
		target >= high ? range.y :
		static_cast<s64>(std::llround(target));
	const auto changed = next != value();

	settleStatus(InputControlStatus::eValid);
	setValue(next);
	markAsPristine();

	_edit.reset(format(next));
	showEdit(state().isFocus());
	setStyleState(InteractiveStateFlagBits::eWarning, clamped);

	// Last, a listener may end the scrub
	if (changed) {
		::hg::discard = _emitter.emit(
			ReflowEventNames::InputChangeEvent,
			InputChangeEvent { shared_from_this(), InputChangePhase::eLive }
		);
	}
}

void InputIntegral::endScrub(const InputChangePhase phase_) {

	if (not _scrubbing) {
		return;
	}

	// First, so a listener which takes the focus away does not end it twice
	_scrubbing = false;
	_scrubPressX = None;
	setStyleState(InteractiveStateFlagBits::eDrag, false);

	// A drag which ends on its start value changed nothing, so it commits nothing
	const auto idle = phase_ == InputChangePhase::eCommit && value() == _gestureStart.value();
	if (phase_ == InputChangePhase::eCommit && not idle) {
		const auto warned = styleStates() & InteractiveStateFlagBits::eWarning;
		commitValue(value(), warned);

	} else {
		_mixed = _scrubMixed;
		setValue(_scrubRestore);
		// A cancelled gesture has no delta
		_gestureStart = _scrubRestore;
		if (_scrubTyped != None) {
			_edit.reset(_scrubTyped.value());
			onEdited();

		} else {
			_edit.reset(shownText());
			setStyleState(InteractiveStateFlagBits::eWarning, _scrubWarned);
		}

		if (phase_ == InputChangePhase::eCancel) {
			// A cancel releases the capture, so the button's release never gets here
			releaseTextClick(_downBeforeFocus, _keepSelection);
		}

		// An idle release takes back the eLive values as well
		::hg::discard = _emitter.emit(
			ReflowEventNames::InputChangeEvent,
			InputChangeEvent { shared_from_this(), InputChangePhase::eCancel }
		);
	}

	_gestureStart = None;
	if (idle && _pressMarks != None) {
		_edit.setCaret(_pressMarks.value().anchor, false);
		_edit.setCaret(_pressMarks.value().caret, true);

	} else {
		_edit.selectAll();
	}
	showEdit(state().isFocus());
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

bool InputIntegral::isScrubbing() const noexcept {
	return _scrubbing;
}

bool InputIntegral::isChanged() const noexcept {

	if (_default == None || _missing) {
		return false;
	}

	const auto range = bounds();
	return _mixed || value() != math::clamp(_default.value(), range.x, range.y);
}

bool InputIntegral::isEditing() const noexcept {
	return TextEditSteps::isEditing(*this, _scrubbing);
}

bool InputIntegral::highlightValue(const StringView part_) {
	return _text->highlight(part_);
}

void InputIntegral::onBindingMissing(const StringView slot_, const bool missing_) {
	Input::onBindingMissing(slot_, missing_);
	TextEditSteps::onBindingMissing(*this, slot_);
	// A held press must not scrub once the value returns
	if (missing_ && slot_ == attr::InputData::value) {
		_scrubPressX = None;
	}
}

void InputIntegral::disable() {
	// Before the field counts as disabled, so a listener sees the same state as for Escape
	endScrub(InputChangePhase::eCancel);
	// A held press must not scrub after the next enable()
	_scrubPressX = None;
	TextEditSteps::dropEdit(*this);
	Input::disable();
}

void InputIntegral::setReadOnly(const bool readOnly_) {
	// As in disable()
	if (readOnly_) {
		endScrub(InputChangePhase::eCancel);
		_scrubPressX = None;
		TextEditSteps::dropEdit(*this);
	}
	Input::setReadOnly(readOnly_);
}

void InputIntegral::reset() {

	if (_default == None || _missing) {
		return;
	}

	// The drag ends without its own commit or cancel, the commit below stands for both
	if (_scrubbing) {
		_scrubbing = false;
		_scrubPressX = None;
		_scrubMixed = false;
		setStyleState(InteractiveStateFlagBits::eDrag, false);
	}
	_gestureStart = None;

	if (not _edit.composition().empty()) {
		endTextComposition(_edit);
	}

	_mixed = false;
	const auto range = bounds();
	commitValue(math::clamp(_default.value(), range.x, range.y), false);
}

void InputIntegral::updateValueAndValidity(const bool propagate_, const bool emit_) {

	// The scrub commits on its own end; a validation from outside only settles the status
	if (_scrubbing) {
		settleStatus(InputControlStatus::eValid);
		return;
	}

	// Nothing typed over a mixed field: nothing to commit
	if (_mixed && _edit.text().empty()) {
		settleStatus(InputControlStatus::eValid);
		markAsPristine();
		return;
	}

	const auto parsed = parse();
	if (parsed == None) {
		settleStatus(InputControlStatus::eInvalid);
		TextEditSteps::rejectEdit(
			*this,
			rejectionReason(),
			_unit != nullptr ? StringView { _unit->getText() } : StringView {}
		);
		return;
	}

	_mixed = false;
	commitValue(parsed.value(), false);
}

Widget::listen_handle_type InputIntegral::onInputChange(listen_fn_type<InputChangeEvent> listenFn_) {
	return _emitter.on(ReflowEventNames::InputChangeEvent, hg::move(listenFn_));
}

EventReply InputIntegral::invokeOnKeyDown(ref<const KeyboardEvent> event_) {

	// A running scrub owns the keyboard, an edit or commit would cut into its gesture
	if (_scrubbing) {
		if (event_._key != input::key::escape) {
			return EventReply::consumed();
		}

		endScrub(InputChangePhase::eCancel);
		return EventReply::consumed().withRelease();
	}

	if (not state().isFocus() || not isEnabled()) {
		return EventResponse::eUnhandled;
	}

	// Enter accepts the composed text first, then commits like any other Enter
	if (auto composed = takeCompositionOnEnter(_edit, event_); not composed.empty()) {
		static_cast<void>(invokeOnTextInput(TextInputEvent { ::hg::move(composed), false }));
	}

	auto clipboard = IntegralClipboard { bounds().x < 0 };
	const auto [reply, action] = routeTextEditKey(_edit, event_, clipboard, isReadOnly());
	if (action == TextEditKeyAction::eUnhandled) {
		const auto up = event_._key == input::key::up;
		if (not up && event_._key != input::key::down) {
			return reply;
		}

		const auto coarse = (event_._modifier & input::mod::ctrl) != 0u;
		// An IME composition or a read-only field steps nothing, but a Ctrl chord must not reach the editor shortcuts
		if (not _edit.composition().empty() || not isEditable()) {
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

		TextEditSteps::dropEdit(*this);
	}

	showEdit(true);
	return reply;
}

EventReply InputIntegral::invokeOnTextInput(ref<const TextInputEvent> event_) {

	if (not state().isFocus() || not isEditable()) {
		return EventResponse::eUnhandled;
	}

	if (_scrubbing) {
		return EventResponse::eConsumed;
	}

	if (event_._composing) {
		_edit.setComposition(event_._text);

	} else if (_edit.insert(event_._text)) {
		onEdited();
	}

	showEdit(true);
	return EventResponse::eConsumed;
}

EventReply InputIntegral::invokeOnMouseButtonDown(ref<const MouseEvent> event_) {
	const auto scrubs = event_._button == input::mouse::left && isEditable();
	if (scrubs) {
		_scrubPressX = static_cast<f32>(event_._pointer.x);
		// Only a focused field has a caret worth keeping, focusing selects all
		_pressMarks = None;
		if (state().isFocus()) {
			_pressMarks = _edit.marks();
		}
	}

	auto reply = pressTextClick(_downBeforeFocus, _keepSelection, state().isFocus(), _edit, *_text, event_, TextEditSteps::emptyText(*this));
	showMixedKey(*_text, not TextEditSteps::emptyText(*this).empty() && _edit.displayText().empty(), UikitComponentNames::fieldText);
	return scrubs ? hg::move(reply).withCapture() : reply;
}

EventReply InputIntegral::invokeOnMouseButtonUp(ref<const MouseEvent> event_) {
	// The router keeps the capture on another button's release, so the drag goes on
	if (event_._button == input::mouse::left) {
		endScrub(InputChangePhase::eCommit);
		_scrubPressX = None;
	}

	releaseTextClick(_downBeforeFocus, _keepSelection);
	return Input::invokeOnMouseButtonUp(event_);
}

EventReply InputIntegral::invokeOnMouseMove(ref<const MouseMoveEvent> event_) {

	// The release may never arrive, so a move without the button ends the press
	// A move carries SDL's button mask, where the left bit equals the left button's id
	if ((event_._button & input::mouse::left) == 0u) {
		endScrub(InputChangePhase::eCancel);
		_scrubPressX = None;
		return Input::invokeOnMouseMove(event_);
	}

	if (_scrubPressX == None || not isEditable()) {
		return Input::invokeOnMouseMove(event_);
	}

	const auto dx = static_cast<f32>(event_._pointer.x) - _scrubPressX.value();
	// Without a base no scrub can start, so the move stays with the text
	if (not _scrubbing && (std::abs(dx) < scrubThreshold || gestureBase() == None)) {
		return Input::invokeOnMouseMove(event_);
	}

	scrubBy(dx, event_._modifier);
	return EventReply::consumed();
}

EventReply InputIntegral::invokeOnFocus(cref<FocusEvent> event_) {

	// A rejected buffer stays for the user to fix
	if (isPristine()) {
		_edit.reset(shownText());
	}

	_edit.selectAll();
	focusTextClick(_downBeforeFocus, _keepSelection, state().isPressed());

	showEdit(true);
	return Input::invokeOnFocus(event_);
}

EventReply InputIntegral::invokeOnBlur(cref<FocusEvent> event_) {

	// Before the commit below, losing the focus gives the scrub up
	endScrub(InputChangePhase::eCancel);

	TextEditSteps::commitEdit(*this);
	TextEditSteps::resetPristine(*this);

	showEdit(false);
	return Input::invokeOnBlur(event_);
}

void InputIntegral::settleEdit() {
	endScrub(InputChangePhase::eCancel);
	// A held press must not scrub what the field shows next
	_scrubPressX = None;
	TextEditSteps::settle(*this);
}

void InputIntegral::onEdited() {

	if (_mixed && _edit.text().empty()) {
		setStyleState(InteractiveStateFlagBits::eWarning, false);
		settleStatus(InputControlStatus::eValid);
		markAsPristine();
		return;
	}

	markAsDirty();
	setStyleState(InteractiveStateFlagBits::eWarning, false);
	settleStatus(parse() == None ? InputControlStatus::eInvalid : InputControlStatus::eValid);
}

math::vec2_t<s64> InputIntegral::typeRange() const noexcept {

	const auto range = []<class Type_>(std::type_identity<Type_>) {
		constexpr auto low = static_cast<s64>(std::numeric_limits<Type_>::min());
		constexpr auto high = std::cmp_greater(std::numeric_limits<Type_>::max(), std::numeric_limits<s64>::max()) ?
			std::numeric_limits<s64>::max() :
			static_cast<s64>(std::numeric_limits<Type_>::max());
		return math::vec2_t<s64> { low, high };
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

math::vec2_t<s64> InputIntegral::bounds() const noexcept {
	const auto type = typeRange();
	const auto& limits = getDataAttributes().valueOf<attr::InputData::limits>();
	return math::vec2_t<s64> { std::max(limits.min, type.x), std::min(limits.max, type.y) };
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

String InputIntegral::rejectionReason() const {

	auto overflow = false;
	const auto result = parseNumber<s64>(_edit.text(), &overflow);
	if (result == None) {
		return String { overflow ? tooLargeReason : notANumberReason };
	}

	// A limit at the end of the type is no bound, except the zero of an unsigned type
	const auto type = typeRange();
	const auto range = bounds();
	const auto hasMin = range.x > type.x || type.x == 0;
	const auto hasMax = range.y < type.y;
	if ((result.value() < range.x && not hasMin) || (range.y < result.value() && not hasMax)) {
		return String { tooLargeReason };
	}

	return TextEditSteps::numberReason(
		hasMin ? format(range.x) : String {},
		hasMax ? format(range.y) : String {}
	);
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

	_edit.reset(shownText());
	showEdit(state().isFocus());
	setStyleState(InteractiveStateFlagBits::eWarning, clamped_);

	// Last, a listener reads the settled field
	::hg::discard = _emitter.emit(ReflowEventNames::InputChangeEvent, InputChangeEvent { shared_from_this() });
}

String InputIntegral::shownText() const {
	// A scrub shows its digits, also over a mixed field
	return _missing || (_mixed && not _scrubbing) ? String {} : format(value());
}

void InputIntegral::showEdit(const bool focused_) {
	const auto emptyText = TextEditSteps::emptyText(*this);
	showMixedKey(*_text, not emptyText.empty() && _edit.displayText().empty(), UikitComponentNames::fieldText);
	showTextEdit(_edit, *_text, focused_, emptyText);
}

/**/

SharedPtr<InputIntegral> uikit::makeInputIntegral(const StringView unit_) {

	const auto content = make_sptr<uikit::Stack>(ReflowClassList { UikitComponentNames::fieldHost });
	auto text = make_sptr<uikit::Text>(ReflowClassList { UikitComponentNames::fieldText }, nullptr);

	auto unit = make_sptr<uikit::Text>(ReflowClassList { UikitComponentNames::fieldUnitText }, nullptr);
	unit->setText(String { unit_ });

	auto result = make_sptr<InputIntegral>(clone(content), clone(text), clone(unit));
	content->setParent(result);
	uikit::buildFieldContent(
		*result, *content, hg::move(text), hg::move(unit), nullptr, false, UikitComponentNames::fieldPad
	);

	return result;
}

/**/

namespace {
	bool isIntegralCodePoint(const u32 codePoint_, const bool signed_) noexcept {
		return (codePoint_ >= '0' && codePoint_ <= '9') || codePoint_ == '+' || (codePoint_ == '-' && signed_);
	}
}
