#include "EventRouter.hpp"

#include "FocusEvent.hpp"
#include "../Widget/FocusScope.hpp"
#include "../Widget/Widget.hpp"
#include "../Widget/Layer/Host.hpp"
#include "../Window/LayerBand.hpp"
#include "../Window/Window.hpp"

using namespace hg::engine::reflow;
using namespace hg;

/**/

namespace {
	// Restores the target of the enclosing route when a (nested) route returns.
	struct RouteScope {
		ref<wptr<Widget>> slot;
		wptr<Widget> previous;

		~RouteScope() {
			slot = ::hg::move(previous);
		}
	};

	void markState(ref<const sptr<Widget>> widget_, const WidgetStateFlagBits flag_, const bool value_);

	template <typename Event_, typename Invoke_>
	EventReply bubble(ref<const Vector<sptr<Widget>>> path_, ref<const Event_> event_, Invoke_ invoke_);

	sptr<Widget> windowContent(ref<const sptr<Window>> window_);

	sptr<Widget> clickTarget(ref<const sptr<Window>> window_, ref<const Vector<sptr<Widget>>> hit_);

	sptr<Widget> deepest(ref<const Vector<sptr<Widget>>> path_);

	// A copy, handlers may move the focus while it is walked.
	Vector<sptr<Widget>> focusedPath(ref<const sptr<Window>> window_);

	math::vec2 centred(const math::vec2 client_, const math::vec2 size_) noexcept;

	LayerBand anchorBand(ref<const sptr<Window>> window_, ref<const sptr<Widget>> anchor_);
}

/**/

void EventRouter::addObserver(nmpt<RouterObserver> observer_) {
	if (std::ranges::find(_observers, observer_) == _observers.end()) {
		_observers.push_back(observer_);
	}
}

void EventRouter::removeObserver(nmpt<RouterObserver> observer_) {
	const auto removed = std::ranges::remove(_observers, observer_);
	_observers.erase(removed.begin(), removed.end());
}

void EventRouter::registerWindow(ref<const sptr<Window>> window_) {
	if (findRoute(window_.get()) == nullptr) {
		_routes.emplace_back(WindowRoute { .window = window_, .hover = {} });
	}
}

void EventRouter::unregisterWindow(nmpt<const Window> window_) {
	auto removed = Vector<sptr<Window>> {};
	for (const auto& route : _routes) {
		if (const auto window = route.window.lock(); window != nullptr && window.get() == window_.get()) {
			removed.push_back(window);
		}
	}

	const auto remove = std::ranges::remove_if(
		_routes,
		[window_](const auto& entry_) { return entry_.window.expired() || entry_.window.lock().get() == window_.get(); }
	);
	_routes.erase(remove.begin(), remove.end());

	for (const auto& window : removed) {
		const auto observers = _observers;
		for (const auto observer : observers) {
			if (std::ranges::find(_observers, observer) == _observers.end()) {
				continue;
			}

			observer->onWindowRemoved(window);
		}
	}
}

EventReply EventRouter::route(ref<const sptr<Window>> requested_, ref<const input::event::MouseButtonEvent> event_) {

	maintainPopups();

	// A held capture receives the pointer whichever window reported it.
	const auto window_ = captureWindow(requested_);

	if (event_._down) {
		notifyDismiss(window_);
	}

	if (event_._down && blocked(window_)) {
		if (const auto native = modalWindow()->nativeWindow(); native != nullptr) {
			native->raise();
		}
		return EventReply::consumed();
	}

	const auto point = math::vec2 { static_cast<float>(event_._pointer.x), static_cast<float>(event_._pointer.y) };
	if (event_._down && closeOnOutsideDown(window_, point)) {
		_dismissButton = event_._button;
		return EventReply::consumed();
	}

	// The release of a dismissing press must not click whatever lies below the closed popup.
	if (not event_._down && _dismissButton == event_._button) {
		_dismissButton.reset();
		return EventReply::consumed();
	}

	const auto hit = hitPath(window_, point);

	if (event_._down) {
		const RouteScope routing { _routeTarget, std::exchange(_routeTarget, deepest(hit)) };
		const auto version = _focusVersion;

		for (const auto& widget : hit) {
			markState(widget, WidgetStateFlagBits::ePress, true);
			_pressed.emplace_back(Press { .widget = widget, .button = event_._button });
		}

		EventReply reply {};
		sptr<Widget> capturer {};
		const auto visit = [&](ref<const sptr<Widget>> widget_, ref<const EventReply> next_) {
			if (next_.capturePointer && capturer == nullptr) {
				capturer = widget_;
			}
			reply = merge(reply, next_);
			return next_.isConsumed();
		};

		bool consumed = false;
		for (auto it = hit.begin(); it != hit.end() && not consumed; ++it) {
			consumed = visit(*it, (*it)->invokeOnPreviewMouseButtonDown(event_));
		}

		for (auto it = hit.rbegin(); it != hit.rend() && not consumed; ++it) {
			consumed = visit(*it, (*it)->invokeOnMouseButtonDown(event_));
		}

		// A focus requested by the reply or moved by a handler (e.g. opening a modal) wins over the click target.
		if (not hit.empty() && reply.focus.expired() && version == _focusVersion) {
			if (const auto target = clickTarget(window_, hit); target != window_->getFocusTarget()) {
				focus(window_, target);
			}
		}

		apply(window_, reply, capturer, event_._button);

		// A scope the press left the focus on forgets its field; only keyboard and programmatic focus restore one.
		if (const auto scope = Cast<FocusScope>(window_->getFocusTarget()); scope != nullptr) {
			scope->_remembered = scope;
		}

		return reply;
	}

	auto path = capturePath(window_);
	if (path.empty()) {
		path = hit;
	}

	const RouteScope routing { _routeTarget, std::exchange(_routeTarget, deepest(path)) };
	const auto reply = bubble(path, event_, &Widget::invokeOnMouseButtonUp);

	releasePress(event_._button);

	if (event_._button == _captureButton) {
		_captured.reset();
	}

	apply(window_, reply, nullptr, event_._button);
	return reply;
}

EventReply EventRouter::route(ref<const sptr<Window>> requested_, ref<const input::event::MouseMoveEvent> event_) {

	maintainPopups();

	// A held capture receives the pointer whichever window reported it.
	const auto window_ = captureWindow(requested_);

	const auto hit = hitPath(window_, math::vec2 { event_._pointer.x, event_._pointer.y });

	updateHover(window_, hit, event_);

	auto path = capturePath(window_);
	if (path.empty()) {
		path = hit;
	}

	const RouteScope routing { _routeTarget, std::exchange(_routeTarget, deepest(path)) };
	const auto reply = bubble(path, event_, &Widget::invokeOnMouseMove);
	apply(window_, reply, nullptr, 0uL);
	return reply;
}

EventReply EventRouter::route(ref<const sptr<Window>> window_, ref<const input::event::MouseWheelEvent> event_) {
	maintainPopups();
	notifyDismiss(window_);
	const auto path = hitPath(window_, math::vec2 { static_cast<float>(event_._pointer.x), static_cast<float>(event_._pointer.y) });
	const RouteScope routing { _routeTarget, std::exchange(_routeTarget, deepest(path)) };
	const auto reply = bubble(path, event_, &Widget::invokeOnWheel);
	apply(window_, reply, nullptr, 0uL);
	return reply;
}

EventReply EventRouter::route(ref<const sptr<Window>> requested_, ref<const input::event::KeyboardEvent> event_) {

	maintainPopups();

	// Keys go to the active modal whichever window has the OS focus.
	const auto modal = modalWindow();
	const auto& window_ = modal != nullptr ? modal : requested_;

	if (event_._down) {
		notifyDismiss(requested_);
	}

	const auto modals = _modals.size();

	const auto path = focusedPath(window_);

	const RouteScope routing { _routeTarget, std::exchange(_routeTarget, deepest(path)) };

	EventReply reply {};
	if (event_._down) {
		for (const auto& widget : path) {
			const auto next = widget->invokeOnPreviewKeyDown(event_);
			reply = merge(reply, next);
			if (next.isConsumed()) {
				apply(window_, reply, nullptr, 0uL);
				return reply;
			}
		}
	}

	reply = merge(reply, bubble(path, event_, event_._down ? &Widget::invokeOnKeyDown : &Widget::invokeOnKeyUp));
	apply(window_, reply, nullptr, 0uL);

	// Ctrl+Tab belongs to tab switching, never to focus traversal.
	if (event_._down && event_._key == input::key::tab && (event_._modifier & input::mod::ctrl) == 0u && not reply.isConsumed()) {
		const auto current = window_->getFocusTarget();
		const sptr<Widget> scope = current != nullptr ? nearestScope(current) : nullptr;
		const auto next = nextFocusable(
			scope != nullptr ? scope : windowContent(window_),
			current,
			(event_._modifier & input::mod::shift) != 0u
		);
		if (next != nullptr && next != current) {
			focus(window_, next);
		}
	}

	// An Escape that closed a modal must not close the popups it uncovered as well.
	if (event_._down && event_._key == input::key::escape && not reply.isConsumed() && _modals.size() == modals) {
		for (auto it = _popups.rbegin(); it != _popups.rend(); ++it) {
			if (it->window.lock() == window_ && not belowModal(*it)) {
				closePopup(PopupHandle { it->id });
				break;
			}
		}
	}

	return reply;
}

EventReply EventRouter::route(ref<const sptr<Window>> requested_, ref<const input::event::TextInputEvent> event_) {

	maintainPopups();

	const auto modal = modalWindow();
	const auto& window_ = modal != nullptr ? modal : requested_;
	const auto path = focusedPath(window_);

	const RouteScope routing { _routeTarget, std::exchange(_routeTarget, deepest(path)) };
	const auto reply = bubble(path, event_, &Widget::invokeOnTextInput);
	apply(window_, reply, nullptr, 0uL);
	return reply;
}

EventReply EventRouter::route(ref<const sptr<Window>> window_, ref<const input::event::DragDropEvent> event_) {
	maintainPopups();
	const auto path = hitPath(window_, math::vec2 { static_cast<float>(event_._pointer.x), static_cast<float>(event_._pointer.y) });
	const RouteScope routing { _routeTarget, std::exchange(_routeTarget, deepest(path)) };
	const auto reply = bubble(path, event_, &Widget::invokeOnDrop);
	apply(window_, reply, nullptr, 0uL);
	return reply;
}

void EventRouter::clearHover(ref<const sptr<Window>> window_) {
	updateHover(window_, {}, input::event::MouseMoveEvent { math::fvec2 { -1.F }, math::fvec2 { 0.F }, 0uL, 0uL });
}

void EventRouter::updateHover(
	ref<const sptr<Window>> window_,
	ref<const Vector<sptr<Widget>>> hit_,
	ref<const input::event::MouseMoveEvent> event_
) {

	auto* const route = findRoute(window_.get());
	if (route == nullptr) {
		return;
	}

	// Attention: Enter and leave handlers may (un)register windows, which invalidates `route`.
	const auto previous = std::exchange(route->hover, {});
	for (auto it = previous.rbegin(); it != previous.rend(); ++it) {
		const auto widget = it->lock();
		if (widget == nullptr || std::ranges::find(hit_, widget) != hit_.end()) {
			continue;
		}

		markState(widget, WidgetStateFlagBits::eHover, false);
		widget->invokeOnMouseLeave(event_);
	}

	auto hover = Vector<wptr<Widget>> {};
	for (const auto& widget : hit_) {
		if (not widget->state().isHover()) {
			markState(widget, WidgetStateFlagBits::eHover, true);
			widget->invokeOnMouseEnter(event_);
		}
		hover.push_back(widget);
	}

	if (auto* const current = findRoute(window_.get())) {
		current->hover = hover;
	}

	const auto observers = _observers;
	for (const auto observer : observers) {
		if (std::ranges::find(_observers, observer) == _observers.end()) {
			continue;
		}

		observer->onHoverPath(window_, hover);
	}
}

void EventRouter::focus(ref<const sptr<Window>> window_, ref<const sptr<Widget>> target_) {

	// An unmounted target or one in another window would leave a foreign focus chain.
	if (target_ == nullptr || target_->root() != window_) {
		return;
	}

	// Moving the focus to another window means the popup windows lost theirs.
	Vector<u64> lost {};
	for (const auto& popup : _popups) {
		if (popup.window.lock() != window_) {
			lost.push_back(popup.id);
		}
	}
	closePopups(lost);

	moveFocus(window_, target_);
}

void EventRouter::blur(ref<const sptr<Window>> window_) {
	focus(window_, window_);
}

FocusSnapshot EventRouter::snapshotFocus(ref<const sptr<Window>> window_) const {
	return FocusSnapshot { .path = window_->_focus };
}

void EventRouter::restoreFocus(ref<const sptr<Window>> window_, ref<const FocusSnapshot> snapshot_) {
	for (auto it = snapshot_.path.rbegin(); it != snapshot_.path.rend(); ++it) {
		if (const auto widget = it->lock(); widget != nullptr && widget != window_ && widget->root() == window_) {
			focus(window_, widget);
			return;
		}
	}
	focus(window_, windowContent(window_));
}

PopupHandle EventRouter::openPopup(
	ref<const sptr<Window>> window_,
	sptr<Widget> content_,
	ref<const PopupAnchor> anchor_,
	wptr<Widget> anchorWidget_,
	Opt<PopupHandle> parent_,
	std::function<void()> onClosed_
) {
	auto snapshot = snapshotFocus(window_);

	const auto size = content_->getLayoutState().layoutSize;
	const auto scope = make_sptr<FocusScope>(FocusScopeKind::ePopup);
	scope->setContent(::hg::move(content_));

	const auto host = make_sptr<Host>(scope, placePopup(anchor_, size, window_->getClientSize()), window_->getClientSize());
	// A popup opened inside the active modal is hosted in its band, else it would sit below the dialog.
	const auto modal = routedInsideActiveModal() ? _modals.back().id : 0uLL;
	const auto band = std::max(LayerBand::ePopup, anchorBand(window_, anchorWidget_.lock()));
	discard = window_->requestLayer(modal != 0uLL ? std::max(band, LayerBand::eDialog) : band, host);
	scope->setParent(host);
	// Placed from the host's computed size during layout, the content has none yet.
	host->setPlacement([anchor = anchor_, window = wptr<Window>(window_)](const math::vec2 size_) {
		const auto locked = window.lock();
		return locked != nullptr ? placePopup(anchor, size_, locked->getClientSize()) : math::vec2 {};
	});
	host->markAsPending(true, true);

	const auto id = ++_popupIds;
	const bool anchored = not anchorWidget_.expired();
	_popups.emplace_back(
		Popup {
			.id = id,
			// A popup anchored inside another one is its child, so the parent closes it first.
			.parent = parent_.has_value() ? parent_->id : popupIdOf(anchorWidget_.lock()),
			.window = window_,
			.host = host,
			.anchor = anchor_,
			.anchorWidget = ::hg::move(anchorWidget_),
			.anchored = anchored,
			.modal = modal,
			.snapshot = ::hg::move(snapshot),
			.onClosed = ::hg::move(onClosed_)
		}
	);

	const auto first = nextFocusable(scope, nullptr, false);
	focus(window_, first != nullptr ? first : scope);

	return PopupHandle { id };
}

void EventRouter::closePopup(const PopupHandle handle_) {

	Vector<u64> children {};
	for (const auto& popup : _popups) {
		if (popup.parent == handle_.id) {
			children.push_back(popup.id);
		}
	}
	closePopups(children);

	const auto it = std::ranges::find_if(_popups, [&handle_](const auto& popup_) { return popup_.id == handle_.id; });
	if (it == _popups.end()) {
		return;
	}

	auto popup = ::hg::move(*it);
	_popups.erase(it);

	if (const auto window = popup.window.lock()) {
		window->dropLayer(popup.host.get());
		// Only a popup holding the focus hands it back, a popup below a modal must not pull it out.
		bool focused = false;
		for (auto next = window->getFocusTarget(); next != nullptr && not focused; next = next->parent()) {
			focused = next == popup.host;
		}
		if (focused) {
			restoreFocus(window, popup.snapshot);
		}
	}

	if (popup.onClosed) {
		popup.onClosed();
	}
}

bool EventRouter::hasOpenPopup(nmpt<const Window> window_) const noexcept {
	return std::ranges::any_of(_popups, [window_](const auto& popup_) { return popup_.window.lock().get() == window_.get(); });
}

bool EventRouter::closePopupOf(ref<const sptr<Widget>> widget_) {

	auto id = popupIdOf(widget_);
	if (id == 0uLL) {
		return false;
	}

	for (auto it = _popups.end(); it != _popups.begin();) {
		--it;
		if (it->id == id && it->parent != 0uLL) {
			id = it->parent;
			it = _popups.end();
		}
	}

	closePopup(PopupHandle { id });
	return true;
}

ModalHandle EventRouter::openModal(
	ref<const sptr<Window>> window_,
	sptr<Widget> content_,
	std::function<void()> onClosed_,
	std::function<void()> onActivated_
) {

	auto modal = Modal {
		.id = ++_modalIds,
		.window = window_,
		.content = ::hg::move(content_),
		.host = nullptr,
		.snapshot = {},
		.onClosed = ::hg::move(onClosed_),
		.onActivated = ::hg::move(onActivated_)
	};
	const auto handle = ModalHandle { modal.id };

	// A modal opened from a popup restores the focus from before the outermost popup, the popup is gone by then.
	for (auto id = popupIdOf(_routeTarget.lock()); id != 0uLL;) {
		const auto popup = std::ranges::find_if(_popups, [id](const auto& popup_) { return popup_.id == id; });
		if (popup == _popups.end()) {
			break;
		}

		if (popup->parent == 0uLL) {
			modal.snapshot = popup->snapshot;
			break;
		}

		id = popup->parent;
	}

	// Only a request from an event routed inside the active modal nests, any other waits its turn.
	const auto nests = routedInsideActiveModal();

	if (nests || (_modals.empty() && _queuedModals.empty())) {
		activateModal(::hg::move(modal));

	} else {
		_queuedModals.emplace_back(::hg::move(modal));
	}

	return handle;
}

void EventRouter::closeModal(const ModalHandle handle_) {

	if (const auto queued = std::ranges::find_if(_queuedModals, [&handle_](const auto& modal_) { return modal_.id == handle_.id; });
		queued != _queuedModals.end()) {
		auto modal = ::hg::move(*queued);
		_queuedModals.erase(queued);
		if (modal.onClosed) {
			modal.onClosed();
		}
		return;
	}

	// Modals nested above close first, their handlers may close this one as well.
	for (;;) {
		const auto it = std::ranges::find_if(_modals, [&handle_](const auto& modal_) { return modal_.id == handle_.id; });
		if (it == _modals.end()) {
			return;
		}

		if (std::next(it) == _modals.end()) {
			break;
		}

		closeModal(ModalHandle { _modals.back().id });
	}

	auto modal = ::hg::move(_modals.back());
	_modals.pop_back();

	if (const auto window = modal.window.lock()) {
		window->dropLayer(modal.host.get());
		restoreFocus(window, modal.snapshot);

	} else if (const auto main = mainWindow()) {
		restoreFocus(main, snapshotFocus(main));
	}

	if (modal.onClosed) {
		modal.onClosed();
	}

	while (_modals.empty() && not _queuedModals.empty()) {
		auto next = ::hg::move(_queuedModals.front());
		_queuedModals.erase(_queuedModals.begin());

		if (not next.window.expired()) {
			activateModal(::hg::move(next));

		} else if (next.onClosed) {
			next.onClosed();
		}
	}
}

Opt<ModalHandle> EventRouter::activeModal() const noexcept {
	if (_modals.empty()) {
		return None;
	}
	return SomeVal<ModalHandle>(_modals.back().id);
}

Vector<sptr<Widget>> EventRouter::hitPath(ref<const sptr<Window>> window_, const math::vec2 point_) const {

	Vector<sptr<Widget>> path {};
	if (window_ == nullptr || not contains(*window_, point_) || blocked(window_)) {
		return path;
	}

	path.push_back(window_);

	// The active modal hides every layer below its host and the content.
	const auto layers = window_->layers();
	auto floor = 0uLL;
	bool modal = false;
	for (auto idx = 0uLL; idx < layers.size() && not _modals.empty(); ++idx) {
		if (layers[idx] != nullptr && layers[idx]->host.lock() == _modals.back().host) {
			floor = idx;
			modal = true;
		}
	}

	sptr<Widget> next {};
	for (auto idx = layers.size(); idx > floor && next == nullptr; --idx) {
		const auto& layer = layers[idx - 1uLL];
		if (layer == nullptr || not isHitTestable(layer->band)) {
			continue;
		}

		const auto host = layer->host.lock();
		if (host != nullptr && host->state().isVisible() && contains(*host, point_)) {
			next = host;
		}
	}

	// The title bar shares the content rectangle, so the content (1) is tested before the title bar (0).
	const auto* const windowChildren = window_->children();
	for (const auto idx : { 1uLL, 0uLL }) {
		if (next != nullptr || modal || windowChildren->size() <= idx) {
			continue;
		}

		const auto& child = (*windowChildren)[idx];
		if (child->state().isVisible() && contains(*child, point_)) {
			next = child;
		}
	}

	while (next != nullptr) {
		path.push_back(next);

		const auto* const children = next->children();
		next = nullptr;
		if (children == nullptr) {
			break;
		}

		for (auto it = children->rbegin(); it != children->rend(); ++it) {
			if ((*it)->state().isVisible() && contains(**it, point_)) {
				next = *it;
				break;
			}
		}
	}

	return path;
}

sptr<Widget> EventRouter::captured() const noexcept {
	return _captured.lock();
}

void EventRouter::releaseCapture() noexcept {
	_captured.reset();
}

sptr<Window> EventRouter::pointerOwner() {

	// The capturing widget may have unmounted mid-drag, e.g. with its popup.
	if (const auto target = _captured.lock(); target != nullptr && target->root() == nullptr) {
		_captured.reset();
	}

	if (const auto target = _captured.lock()) {
		return std::static_pointer_cast<Window>(target->root());
	}

	for (const auto& press : _pressed) {
		if (const auto widget = press.widget.lock(); widget != nullptr && widget->root() != nullptr) {
			return std::static_pointer_cast<Window>(widget->root());
		}
	}
	return nullptr;
}

bool EventRouter::intersects(ref<const math::vec2> off_, ref<const math::vec2> size_, ref<const math::vec2> point_) noexcept {
	return point_.x >= off_.x && point_.x < off_.x + size_.x && point_.y >= off_.y && point_.y < off_.y + size_.y;
}

bool EventRouter::contains(ref<const Widget> widget_, ref<const math::vec2> point_) noexcept {
	const auto& layout = widget_.getLayoutState();
	return intersects(layout.layoutOffset, layout.layoutSize, point_);
}

ptr<EventRouter::WindowRoute> EventRouter::findRoute(const ptr<const Window> window_) noexcept {
	for (auto& entry : _routes) {
		if (entry.window.lock().get() == window_) {
			return &entry;
		}
	}
	return nullptr;
}

sptr<Window> EventRouter::captureWindow(ref<const sptr<Window>> window_) const {
	const auto target = _captured.lock();
	if (target == nullptr || target->root() == nullptr) {
		return window_;
	}
	return std::static_pointer_cast<Window>(target->root());
}

Vector<sptr<Widget>> EventRouter::capturePath(ref<const sptr<Window>> window_) {

	const auto target = _captured.lock();
	if (target == nullptr) {
		return {};
	}

	const auto root = target->root();
	if (root == nullptr) {
		_captured.reset();
		return {};
	}

	if (root != window_) {
		return {};
	}

	Vector<sptr<Widget>> path {};
	for (auto next = target; next != nullptr; next = next->parent()) {
		path.push_back(next);
	}
	std::ranges::reverse(path);
	return path;
}

void EventRouter::releasePress(const u32 button_) {

	Vector<sptr<Widget>> released {};
	std::erase_if(
		_pressed,
		[&released, button_](const auto& press_) {
			if (press_.button != button_) {
				return false;
			}

			if (auto widget = press_.widget.lock()) {
				released.push_back(::hg::move(widget));
			}
			return true;
		}
	);

	for (const auto& widget : released) {
		if (std::ranges::none_of(_pressed, [&widget](const auto& press_) { return press_.widget.lock() == widget; })) {
			markState(widget, WidgetStateFlagBits::ePress, false);
		}
	}
}

void EventRouter::apply(
	ref<const sptr<Window>> window_,
	ref<const EventReply> reply_,
	ref<const sptr<Widget>> capturer_,
	const u32 button_
) {
	if (reply_.releaseCapture) {
		_captured.reset();
	}

	if (capturer_ != nullptr) {
		_captured = capturer_;
		_captureButton = button_;
	}

	if (const auto target = reply_.focus.lock()) {
		focus(window_, target);
	}
}

void EventRouter::moveFocus(ref<const sptr<Window>> window_, ref<const sptr<Widget>> target_) {

	onWindowFocusChanged(window_);

	const auto version = ++_focusVersion;
	const FocusEvent event { target_ };

	Vector<sptr<Widget>> chain {};
	for (auto next = target_; next != nullptr; next = next->parent()) {
		chain.push_back(next);
	}
	std::ranges::reverse(chain);

	auto& path = window_->_focus;
	u64 keep = 0uLL;
	while (keep < chain.size() && keep < path.size() && path[keep].lock() == chain[keep]) {
		++keep;
	}

	// Attention: Detach one stale entry per blur, a handler moving the focus again sees a coherent path and wins.
	while (path.size() > keep) {
		const auto widget = path.back().lock();
		path.pop_back();
		if (widget == nullptr) {
			continue;
		}

		markState(widget, WidgetStateFlagBits::eFocus, false);
		widget->invokeOnBlur(event);
		if (version != _focusVersion) {
			return;
		}
	}

	for (auto idx = keep; idx < chain.size(); ++idx) {
		path.emplace_back(chain[idx]);
		markState(chain[idx], WidgetStateFlagBits::eFocus, true);
	}

	for (const auto& widget : chain) {
		if (const auto scope = Cast<FocusScope>(widget); scope != nullptr && scope != target_) {
			scope->_remembered = target_;
		}
	}

	for (auto idx = chain.size(); idx > keep; --idx) {
		if (chain[idx - 1uLL]->invokeOnFocus(event).isConsumed() || version != _focusVersion) {
			break;
		}
	}
}

void EventRouter::maintainPopups() {

	Vector<u64> stale {};
	for (auto& popup : _popups) {

		const auto window = popup.window.lock();
		const auto anchor = popup.anchorWidget.lock();
		if (window == nullptr || (popup.anchored && (anchor == nullptr || anchor->root() != window))) {
			stale.push_back(popup.id);
			continue;
		}
	}

	closePopups(stale);

	Vector<u64> gone {};
	for (auto& modal : _modals) {

		const auto window = modal.window.lock();
		if (window == nullptr) {
			gone.push_back(modal.id);
			continue;
		}
	}

	for (auto it = gone.rbegin(); it != gone.rend(); ++it) {
		closeModal(ModalHandle { *it });
	}
}

u64 EventRouter::popupIdOf(sptr<Widget> widget_) const {
	for (; widget_ != nullptr; widget_ = widget_->parent()) {
		for (const auto& popup : _popups) {
			if (popup.host == widget_) {
				return popup.id;
			}
		}
	}
	return 0uLL;
}

void EventRouter::closePopups(ref<const Vector<u64>> ids_) {
	// Top first, a popup closes after the ones opened above it.
	for (auto it = ids_.rbegin(); it != ids_.rend(); ++it) {
		closePopup(PopupHandle { *it });
	}
}

bool EventRouter::closeOnOutsideDown(ref<const sptr<Window>> window_, const math::vec2 point_) {

	bool inside = false;
	ptr<const Popup> top = nullptr;
	for (const auto& popup : _popups) {
		if (popup.window.lock() == window_ && not belowModal(popup)) {
			inside = inside || contains(*popup.host, point_);
			top = &popup;
		}
	}

	// A flipped or shifted popup may cover its own anchor, a down inside it belongs to the popup.
	if (top == nullptr || inside) {
		return false;
	}

	// A down on the top anchor toggles it closed, its own handler must not reopen it.
	if (const auto anchor = top->anchorWidget.lock(); anchor != nullptr && contains(*anchor, point_)) {
		closePopup(PopupHandle { top->id });
		return true;
	}

	Vector<u64> outside {};
	for (const auto& popup : _popups) {
		if (popup.window.lock() == window_ && not belowModal(popup)) {
			outside.push_back(popup.id);
		}
	}
	closePopups(outside);
	return true;
}

bool EventRouter::belowModal(ref<const Popup> popup_) const {
	const auto window = popup_.window.lock();
	if (window == nullptr || window != modalWindow()) {
		return false;
	}

	const auto layers = window->layers();
	const auto index = [&layers](ref<const sptr<Host>> host_) {
		const auto it = std::ranges::find_if(
			layers,
			[&host_](const auto& layer_) { return layer_ != nullptr && layer_->host.lock() == host_; }
		);
		return std::ranges::distance(layers.begin(), it);
	};
	return index(popup_.host) < index(_modals.back().host);
}

sptr<Window> EventRouter::modalWindow() const {
	return _modals.empty() ? nullptr : _modals.back().window.lock();
}

bool EventRouter::blocked(ref<const sptr<Window>> window_) const {
	const auto modal = modalWindow();
	return modal != nullptr && modal != window_;
}

sptr<Window> EventRouter::mainWindow() const {
	for (const auto& entry : _routes) {
		if (auto window = entry.window.lock()) {
			return window;
		}
	}
	return nullptr;
}

bool EventRouter::routedInsideActiveModal() const {
	if (_modals.empty()) {
		return false;
	}

	// Popups opened inside the modal count as inside it, the walk continues from their anchor.
	for (auto next = _routeTarget.lock(); next != nullptr;) {
		if (next == _modals.back().host) {
			return true;
		}

		const auto popup = std::ranges::find_if(_popups, [&next](const auto& popup_) { return popup_.host == next; });
		if (popup != _popups.end() && popup->modal == _modals.back().id) {
			return true;
		}

		next = popup != _popups.end() ? popup->anchorWidget.lock() : next->parent();
	}
	return false;
}

void EventRouter::activateModal(mref<Modal> modal_) {

	const auto window = modal_.window.lock();
	if (modal_.snapshot.path.empty()) {
		modal_.snapshot = snapshotFocus(window);
	}

	// A drag must not continue into a window the modal blocks.
	_captured.reset();

	const auto size = modal_.content->getLayoutState().layoutSize;
	const auto scope = make_sptr<FocusScope>(FocusScopeKind::eDialog);
	scope->setContent(::hg::move(modal_.content));

	modal_.host = make_sptr<Host>(scope, centred(window->getClientSize(), size), window->getClientSize());
	discard = window->requestLayer(LayerBand::eDialog, modal_.host);
	scope->setParent(modal_.host);
	modal_.host->markAsPending(true, true);
	modal_.host->setPlacement([window = wptr<Window>(window)](const math::vec2 size_) {
		const auto locked = window.lock();
		return locked != nullptr ? centred(locked->getClientSize(), size_) : math::vec2 {};
	});
	auto activated = ::hg::move(modal_.onActivated);
	_modals.emplace_back(::hg::move(modal_));

	if (const auto native = window->nativeWindow(); native != nullptr) {
		native->raise();
	}

	// Opening a modal closes nothing, so the focus moves without closing the popups of other windows.
	const auto first = nextFocusable(scope, nullptr, false);
	moveFocus(window, first != nullptr ? first : scope);

	if (activated) {
		activated();
	}
}

void EventRouter::notifyDismiss(ref<const sptr<Window>> window_) {
	const auto observers = _observers;
	for (const auto observer : observers) {
		if (std::ranges::find(_observers, observer) == _observers.end()) {
			continue;
		}

		observer->onDismissInput(window_);
	}
}

/**/

namespace {
	void markState(ref<const sptr<Widget>> widget_, const WidgetStateFlagBits flag_, const bool value_) {
		const auto before = widget_->state().unwrap;
		if (value_) {
			widget_->state().set(flag_);

		} else {
			widget_->state().unset(flag_);
		}

		widget_->markAsPending(false, true);
		if (before != widget_->state().unwrap) {
			widget_->onStyleStatesChanged();
		}
	}

	template <typename Event_, typename Invoke_>
	EventReply bubble(ref<const Vector<sptr<Widget>>> path_, ref<const Event_> event_, Invoke_ invoke_) {
		EventReply reply {};
		for (auto it = path_.rbegin(); it != path_.rend(); ++it) {
			const auto next = std::invoke(invoke_, **it, event_);
			reply = merge(reply, next);
			if (next.isConsumed()) {
				break;
			}
		}
		return reply;
	}

	sptr<Widget> windowContent(ref<const sptr<Window>> window_) {
		return (*window_->children())[1];
	}

	sptr<Widget> clickTarget(ref<const sptr<Window>> window_, ref<const Vector<sptr<Widget>>> hit_) {
		for (auto it = hit_.rbegin(); it != hit_.rend(); ++it) {
			if ((*it)->isFocusable()) {
				return *it;
			}
		}

		// Nothing focusable was pressed: blur into the pressed scope, or outside every scope into the focused one.
		auto scope = nearestScope(hit_.back());
		const auto current = window_->getFocusTarget();
		if (scope == nullptr && current != nullptr && current->root() == window_) {
			scope = nearestScope(current);
		}

		return scope != nullptr ? sptr<Widget> { scope } : windowContent(window_);
	}

	sptr<Widget> deepest(ref<const Vector<sptr<Widget>>> path_) {
		return path_.empty() ? nullptr : path_.back();
	}

	Vector<sptr<Widget>> focusedPath(ref<const sptr<Window>> window_) {
		Vector<sptr<Widget>> path {};
		for (const auto& entry : window_->getFocusPath()) {
			if (auto widget = entry.lock()) {
				path.push_back(::hg::move(widget));
			}
		}
		return path;
	}

	math::vec2 centred(const math::vec2 client_, const math::vec2 size_) noexcept {
		return math::vec2 { std::max(0.F, (client_.x - size_.x) * 0.5F), std::max(0.F, (client_.y - size_.y) * 0.5F) };
	}

	LayerBand anchorBand(ref<const sptr<Window>> window_, ref<const sptr<Widget>> anchor_) {
		for (auto next = anchor_; next != nullptr; next = next->parent()) {
			if (next->parent() != window_) {
				continue;
			}

			for (const auto& layer : window_->layers()) {
				if (layer->host.lock() == next) {
					return layer->band;
				}
			}
			break;
		}
		return LayerBand::eContent;
	}
}
