#include "InputToggle.hpp"

import Engine.Common;
import Engine.Reflow;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

InputToggle::InputToggle() :
	Input(NullWidget::instance(), ReflowClassList {}, nullptr),
	Atom({ InputToggleDataAttributes { false } }, {}, {}),
	_activeToggleListener(),
	_activeContent(),
	_inactiveToggleListener(),
	_inactiveContent() {
	bindAttributeOwner(this);
}

InputToggle::~InputToggle() = default;

string InputToggle::getTag() const noexcept {
	return std::format(R"(InputToggle <{:#x}>)", reinterpret_cast<u64>(this));
}

bool InputToggle::isFocusable() const noexcept {
	return isEnabled();
}

bool InputToggle::shouldTick() const noexcept {
	return isPristine() && state().isLayoutOrRenderPending();
}
void InputToggle::tick() {

	if (isTouched() && isPristine()) {
		markAsUntouched();
	}

	showContent();
}

void InputToggle::setActiveContent(mref<SharedPtr<Widget>> active_) {
	if (_activeContent != nullptr && _activeContent != NullWidget::instance()) {
		_activeContent->dropOnClick(_activeToggleListener);
	}

	_activeContent = hg::move(active_);

	showContent();

	if (_activeContent != nullptr && _activeContent != NullWidget::instance()) {
		_activeToggleListener = _activeContent->onClick(
			[this]([[maybe_unused]] ref<const engine::input::event::MouseButtonEvent> event_) {
				if (not isEnabled()) {
					return EventResponse::eUnhandled;
				}

				// Warning: Maybe cause use-after-free due to immediate tree-rewrite in `setValue`
				setValue(false);
				updateValueAndValidity(true, true);
				return EventResponse::eHandled;
			}
		);
	}
}

void InputToggle::setInactiveContent(mref<SharedPtr<Widget>> inactive_) {
	if (_inactiveContent != nullptr && _inactiveContent != NullWidget::instance()) {
		_inactiveContent->dropOnClick(_activeToggleListener);
	}

	_inactiveContent = hg::move(inactive_);

	showContent();

	if (_inactiveContent != nullptr && _inactiveContent != NullWidget::instance()) {
		_inactiveToggleListener = _inactiveContent->onClick(
			[this]([[maybe_unused]] ref<const engine::input::event::MouseButtonEvent> event_) {
				if (not isEnabled()) {
					return EventResponse::eUnhandled;
				}

				// Warning: Maybe cause use-after-free due to immediate tree-rewrite in `setValue`
				setValue(true);
				updateValueAndValidity(true, true);
				return EventResponse::eHandled;
			}
		);
	}
}

InputToggle::value_type InputToggle::value() const noexcept {
	return getDataAttributes().valueOf<attr::InputData::value>();
}

void InputToggle::setValue(bool enabled_) {

	if (getDataAttributes().update<attr::InputData::value>(enabled_)) {
		showContent();
	}
}

void InputToggle::updateValueAndValidity(bool propagate_, bool emit_) {
	discard = _emitter.emit(ReflowEventNames::InputChangeEvent, InputChangeEvent { shared_from_this() });
	markAsPristine();
}

Widget::listen_handle_type InputToggle::onInputChange(listen_fn_type<InputChangeEvent> listenFn_) {
	return _emitter.on(ReflowEventNames::InputChangeEvent, hg::move(listenFn_));
}

void InputToggle::onAttachDataWatcher(ref<DataWatcher> watcher_) {
	if (getDataAttributes().queryOf<attr::InputData::value>() != nullptr) {
		watcher_.attach(this, getDataAttributes().get<attr::InputData::value>());
	}
	Input::onAttachDataWatcher(watcher_);
}
void InputToggle::onDetachDataWatcher(ref<DataWatcher> watcher_) {
	if (getDataAttributes().queryOf<attr::InputData::value>() != nullptr) {
		watcher_.detach(getDataAttributes().get<attr::InputData::value>());
	}
	Input::onDetachDataWatcher(watcher_);
}

/**/

SharedPtr<InputToggle> uikit::makeInputToggle(
	mref<SharedPtr<Widget>> active_,
	mref<SharedPtr<Widget>> inactive_,
	bool value_
) {

	auto result = make_sptr<InputToggle>();
	result->setActiveContent(hg::move(active_));
	result->setInactiveContent(hg::move(inactive_));
	result->setValue(value_);

	return result;
}

/**/

void InputToggle::showContent() {

	const auto& content = getDataAttributes().valueOf<attr::InputData::value>() ? _activeContent : _inactiveContent;
	if (content == nullptr || _children.getChild() == content) {
		return;
	}

	content->setParent(shared_from_this());
	auto prev = _children.setChild(clone(content));
	prev->setParent(nullptr);
}
