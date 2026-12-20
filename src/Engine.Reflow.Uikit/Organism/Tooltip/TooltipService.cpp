#include "TooltipService.hpp"

#include "Tooltip.hpp"

import Engine.Common;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow;
using namespace hg;

namespace {
	constexpr auto showDelay = std::chrono::milliseconds { 500 };
	constexpr auto warmWindow = std::chrono::milliseconds { 300 };
}

/**/

uikit::TooltipService::TooltipService() noexcept = default;

uikit::TooltipService::~TooltipService() {
	clear();
}

void uikit::TooltipService::attach(ref<const sptr<Widget>> widget_, mref<TooltipContent> content_) {
	auto expired = Vector<nmpt<const Widget>> {};
	for (const auto& [key, entry] : _entries) {
		if (entry.widget.expired()) {
			expired.push_back(key);
		}
	}
	for (const auto key : expired) {
		_entries.erase(key);
	}

	_entries.insert_or_assign(nmpt<const Widget> { widget_.get() }, Entry { .widget = widget_, .content = ::hg::move(content_) });
}

void uikit::TooltipService::detach(ref<const Widget> widget_) {
	_entries.erase(nmpt<const Widget> { &widget_ });

	const auto target = _target.lock();
	if (target == nullptr || target.get() == &widget_) {
		_target.reset();
		_stamp.reset();
		close();
	}
}

void uikit::TooltipService::tick(const std::chrono::steady_clock::time_point now_) {

	if (_open.has_value()) {
		const auto target = _open->target.lock();
		if (target == nullptr || not _entries.contains(nmpt<const Widget> { target.get() }) || _open->window.expired()) {
			close();
		}
	}

	const auto target = _target.lock();
	if (not _open.has_value() && target != nullptr && not _suppressed) {
		const auto window = _window.lock();
		if (not _stamp.has_value()) {
			_stamp = now_;
		}

		const auto warm = _carried || (_closedAt.has_value() && now_ - *_closedAt < warmWindow);
		if (window != nullptr && (warm || now_ - *_stamp >= showDelay)) {
			show(window, target);
		}
	}

	_lastTick = now_;
}

void uikit::TooltipService::clear() {
	_entries.clear();
	_target.reset();
	_window.reset();
	_stamp.reset();
	_closedAt.reset();
	_suppressed = false;
	_carried = false;
	close();
}

bool uikit::TooltipService::isOpen() const noexcept {
	return _open.has_value();
}

void uikit::TooltipService::onHoverPath(ref<const sptr<Window>> window_, ref<const Vector<wptr<Widget>>> path_) {

	auto target = sptr<Widget> {};
	for (auto it = path_.rbegin(); it != path_.rend() && target == nullptr; ++it) {
		const auto widget = it->lock();
		if (widget == nullptr) {
			continue;
		}

		const auto entry = _entries.find(nmpt<const Widget> { widget.get() });
		if (entry == _entries.end()) {
			continue;
		}

		if (entry->second.widget.expired()) {
			_entries.erase(entry);
			continue;
		}

		target = widget;
	}

	// An empty hover path in another window must not steal the window holding the target or bubble.
	if (path_.empty() && _window.lock() != window_) {
		return;
	}

	_window = window_;
	if (_target.lock() == target) {
		return;
	}

	_target = target;
	_stamp.reset();
	_suppressed = false;

	const auto wasOpen = _open.has_value();
	_carried = target != nullptr && (wasOpen || _carried);
	close();

	// Only a hover-out opens the warm window, dismiss and suppress closes do not.
	if (wasOpen) {
		_closedAt = _lastTick;
	}
}

void uikit::TooltipService::onDismissInput(ref<const sptr<Window>> window_) {
	if (_window.lock() != window_) {
		return;
	}

	_suppressed = not _target.expired();
	_carried = false;
	_stamp.reset();
	close();
}

void uikit::TooltipService::onWindowRemoved(ref<const sptr<Window>> window_) {
	if (_window.lock() != window_) {
		return;
	}

	_window.reset();
	_target.reset();
	_stamp.reset();
	_suppressed = false;
	_carried = false;
	close();
}

void uikit::TooltipService::close() {

	if (not _open.has_value()) {
		return;
	}

	const auto open = ::hg::move(*_open);
	_open.reset();

	if (const auto window = open.window.lock()) {
		window->dropLayer(open.host.get());
	}
}

void uikit::TooltipService::show(ref<const sptr<Window>> window_, ref<const sptr<Widget>> target_) {

	const auto entry = _entries.find(nmpt<const Widget> { target_.get() });
	if (entry == _entries.end()) {
		return;
	}

	const auto anchor = anchorOf(*target_, PopupSide::eBelow, PopupAlign::eStart);
	const auto content = sptr<Widget> { makeTooltip(entry->second.content) };

	const auto host = make_sptr<Host>(content, placePopup(anchor, math::vec2 { 0.F }, window_->getClientSize()), window_->getClientSize());
	if (window_->requestLayer(LayerBand::eTooltip, host) == nullptr) {
		return;
	}

	content->setParent(host);
	// Placed from the host's computed size during layout, the content has none yet.
	host->setPlacement([anchor, window = wptr<Window>(window_)](const math::vec2 size_) {
		const auto locked = window.lock();
		return locked != nullptr ? placePopup(anchor, size_, locked->getClientSize()) : math::vec2 {};
	});
	host->markAsPending(true, true);

	_open = Open { .window = window_, .host = host, .target = target_ };
	_stamp.reset();
	_carried = false;
}
