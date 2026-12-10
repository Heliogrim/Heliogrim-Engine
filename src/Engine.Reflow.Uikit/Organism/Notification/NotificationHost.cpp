#include "NotificationHost.hpp"

#include "NotificationHistory.hpp"
#include "ToastCard.hpp"

import Engine.Reflow;
import std;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	constexpr float toastMargin = 16.F;
}

NotificationHost::NotificationHost() = default;

// Touches neither queue nor centre: both may be gone already, a left-over ticker is inert through its weak handle.
NotificationHost::~NotificationHost() = default;

void NotificationHost::unmount() {
	if (_subscription != 0uLL) {
		if (not _alive.expired()) {
			_center->unsubscribe(_subscription);
		}
		_subscription = 0uLL;
	}

	if (_history.has_value()) {
		const auto handle = *_history;
		_history = None;
		_router->closePopup(handle);
	}

	if (_ticker != 0uLL) {
		_queue->removeTicker(_ticker);
		_ticker = 0uLL;
	}

	if (const auto host = _host.lock(); host != nullptr) {
		if (const auto window = _window.lock(); window != nullptr) {
			window->dropLayer(host.get());
		}
	}

	_host.reset();
}

sptr<NotificationHost> NotificationHost::mount(
	ref<EventRouter> router_,
	ref<const sptr<Window>> window_,
	ref<NotificationCenter> center_,
	ref<UiQueue> queue_
) {
	auto self = sptr<NotificationHost> { new NotificationHost() };
	self->_router = &router_;
	self->_center = &center_;
	self->_alive = center_.aliveToken();
	self->_queue = &queue_;
	self->_window = window_;

	self->_subscription = center_.subscribe([weak = wptr<NotificationHost> { self }]() {
		if (const auto locked = weak.lock()) {
			locked->_dirty = true;
		}
	});

	const auto host = make_sptr<Host>(static_cast<sptr<Widget>>(self));
	self->_host = host;
	if (window_->requestLayer(LayerBand::eNotification, host) == nullptr) {
		::hg::panic("NotificationHost: the window refused the notification layer.");
	}

	self->setParent(host);
	host->markAsPending(true, true);

	self->_ticker = queue_.addTicker([weak = wptr<NotificationHost> { self }]() {
		if (const auto locked = weak.lock()) {
			locked->onTick();
		}
	});

	return self;
}

void NotificationHost::onTick() {
	if (_alive.expired()) {
		return;
	}

	_center->tick(std::chrono::steady_clock::now());
	if (_dirty) {
		_dirty = false;
		rebuild();
	}

	place();
}

void NotificationHost::rebuild() {
	if (_alive.expired()) {
		return;
	}

	// Keep the hover of surviving cards, release the ones which go away.
	auto old = Vector<sptr<ToastCard>> {};
	if (const auto kids = children()) {
		for (const auto& child : *kids) {
			if (auto card = std::dynamic_pointer_cast<ToastCard>(child)) {
				old.push_back(std::move(card));
			}
		}
	}
	clearChildren();

	const auto& history = _center->history();
	for (const auto id : _center->visible()) {
		const auto notice = std::ranges::find(history, id, &Notice::id);
		if (notice == history.end()) {
			continue;
		}

		auto card = ToastCard::make(*_center, *notice, [weak = wptr<NotificationHost> { std::static_pointer_cast<NotificationHost>(shared_from_this()) }]() {
			if (const auto locked = weak.lock()) {
				locked->openHistory();
			}
		});
		if (const auto prev = std::ranges::find(old, id, &ToastCard::noticeId); prev != old.end()) {
			card->adoptHover((*prev)->hovered());
			old.erase(prev);
		}
		addChild(std::move(card));
	}

	for (const auto& gone : old) {
		if (gone->hovered()) {
			_center->setHovered(gone->noticeId(), false);
		}
	}

	markAsPending(true, true);
}

void NotificationHost::place() {
	const auto host = _host.lock();
	const auto window = _window.lock();
	if (host == nullptr || window == nullptr) {
		return;
	}

	// The ticker runs before layout, so this places by the size of the previous frame.
	const auto target = window->getClientSize() - host->getLayoutState().layoutSize - math::vec2 { toastMargin };
	if (target != host->getHostOffset()) {
		host->setHostOffset(target);
		host->markAsPending(true, true);
	}
}

void NotificationHost::openHistory() {
	const auto host = _host.lock();
	const auto window = _window.lock();
	if (_alive.expired() || _history.has_value() || host == nullptr || window == nullptr) {
		return;
	}

	const auto anchor = PopupAnchor {
		.offset = host->getHostOffset(),
		.size = host->getLayoutState().layoutSize,
		.side = PopupSide::eAbove,
		.align = PopupAlign::eEnd
	};

	_history = _router->openPopup(
		window,
		makeNotificationHistory(*_router, *_center),
		anchor,
		wptr<Widget> { shared_from_this() },
		None,
		[weak = wptr<NotificationHost> { std::static_pointer_cast<NotificationHost>(shared_from_this()) }]() {
			if (const auto locked = weak.lock()) {
				locked->_history = None;
			}
		}
	);
}
