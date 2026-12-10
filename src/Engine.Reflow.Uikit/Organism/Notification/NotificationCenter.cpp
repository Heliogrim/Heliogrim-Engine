#include "NotificationCenter.hpp"

import Engine.Async;
import Engine.Common;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	constexpr auto maxVisible = 3uz;
	constexpr auto maxActions = 2uz;
	constexpr auto maxHistory = 500uz;
	constexpr auto shortFade = std::chrono::seconds { 4 };
	constexpr auto longFade = std::chrono::seconds { 8 };

	[[nodiscard]] std::chrono::steady_clock::duration fadeOf(ref<const Notice> notice_);
}

NotificationCenter::NotificationCenter(ref<UiQueue> queue_) :
	_queue(queue_),
	_alive(std::make_shared<bool>(true)),
	_nextId(1uLL),
	_playMode(false),
	_unread(0u) {}

NotificationCenter::~NotificationCenter() {
	_alive.reset();
}

u64 NotificationCenter::subscribe(std::function<void()> fn_) {
	return withLock(
		_subscribersMtx,
		[&] {
			const auto id = _nextSubscription++;
			_subscribers.emplace_back(id, ::hg::move(fn_));
			return id;
		}
	);
}

void NotificationCenter::unsubscribe(const u64 id_) {
	withLock(_subscribersMtx, [&] { std::erase_if(_subscribers, [id_](const auto& entry) { return entry.first == id_; }); });
}

u64 NotificationCenter::post(mref<Notice> notice_) {
	const auto id = _nextId.fetch_add(1uLL);
	notice_.id = id;
	_queue.post(
		[this, alive = wptr<bool> { _alive }, notice = std::move(notice_)]() mutable {
			if (alive.expired()) {
				return;
			}

			apply(std::move(notice));
		}
	);
	return id;
}

void NotificationCenter::complete(
	const u64 id_,
	const NoticeSeverity severity_,
	String title_,
	String description_
) {
	_queue.post(
		[this, alive = wptr<bool> { _alive }, id_, severity_, title = std::move(title_), description = std::move(description_)]() mutable {
			if (alive.expired()) {
				return;
			}

			const auto realId = resolve(id_);
			const auto it = std::ranges::find(_history, realId, &Notice::id);
			if (it == _history.end()) {
				return;
			}

			if (it->origin == NoticeOrigin::eBackground && severity_ == NoticeSeverity::eError) {
				++_unread;
			}

			it->severity = severity_;
			it->title = std::move(title);
			it->description = std::move(description);
			it->progress = nullptr;

			auto& rt = _runtime[realId];
			rt.faded = false;
			rt.armed = false;
			// a failed user action must be seen, whatever happened to its progress card
			if (it->origin == NoticeOrigin::eUser && severity_ == NoticeSeverity::eError) {
				rt.dismissed = false;
			}

			rebuild();
			changed();
		}
	);
}

void NotificationCenter::apply(mref<Notice> notice_) {

	if (notice_.actions.size() > maxActions) {
		notice_.actions.resize(maxActions);
	}

	const auto background = notice_.origin == NoticeOrigin::eBackground;
	const auto isError = notice_.severity == NoticeSeverity::eError;
	if (background && isError) {
		++_unread;
	}

	const auto existing = notice_.group.empty() ?
		_history.end() :
		std::ranges::find(_history, notice_.group, &Notice::group);

	if (existing != _history.end()) {
		const auto id = existing->id;
		const auto count = existing->count + 1u;
		auto progress = existing->progress ? existing->progress : notice_.progress;
		_alias[notice_.id] = id;
		*existing = std::move(notice_);
		existing->id = id;
		existing->count = count;
		existing->progress = std::move(progress);
		_runtime[id] = Runtime {};

	} else {
		_runtime[notice_.id] = Runtime {};
		_history.push_back(std::move(notice_));
		if (_history.size() > maxHistory) {
			const auto dropped = _history.front().id;
			std::erase_if(_alias, [dropped](const auto& entry_) { return entry_.second == dropped; });
			_runtime.erase(dropped);
			_history.pop_front();
		}
	}

	rebuild();
	changed();
}

void NotificationCenter::tick(const std::chrono::steady_clock::time_point now_) {

	auto dirty = false;

	// fade pass over what is currently shown
	for (const auto id : _visible) {
		auto& rt = _runtime[id];
		const auto it = std::ranges::find(_history, id, &Notice::id);
		if (it == _history.end()) {
			continue;
		}

		const auto fade = fadeOf(*it);

		if (rt.hovered) {
			rt.armed = false;

		} else if (fade == std::chrono::steady_clock::duration {}) {
			continue;

		} else if (not rt.armed) {
			rt.armed = true;
			rt.deadline = now_ + fade;

		} else if (now_ >= rt.deadline) {
			rt.faded = true;
			dirty = true;
		}
	}

	if (not dirty) {
		return;
	}

	rebuild();

	// notices that surfaced just now start their clock on this very tick
	for (const auto id : _visible) {
		auto& rt = _runtime[id];
		const auto it = std::ranges::find(_history, id, &Notice::id);
		if (it == _history.end()) {
			continue;
		}

		const auto fade = fadeOf(*it);
		if (not rt.armed && not rt.hovered && fade != std::chrono::steady_clock::duration {}) {
			rt.armed = true;
			rt.deadline = now_ + fade;
		}
	}

	changed();
}

void NotificationCenter::dismiss(const u64 id_) {
	const auto it = _runtime.find(resolve(id_));
	if (it == _runtime.end()) {
		return;
	}

	it->second.dismissed = true;
	rebuild();
	changed();
}

void NotificationCenter::setHovered(const u64 id_, const bool hovered_) {
	const auto it = _runtime.find(resolve(id_));
	if (it != _runtime.end()) {
		it->second.hovered = hovered_;
	}
}

void NotificationCenter::setPlayMode(const bool playMode_) {
	// shortcut: no play-session hook yet, wire when PIE gets one
	_playMode = playMode_;
	rebuild();
	changed();
}

void NotificationCenter::markRead() {
	_unread = 0u;
	changed();
}

std::span<const u64> NotificationCenter::visible() const { return _visible; }

Vector<u64> NotificationCenter::running() const {
	auto result = Vector<u64> {};
	for (ref<const Notice> notice : _history) {
		if (notice.progress) {
			result.push_back(notice.id);
		}
	}
	return result;
}

ref<const std::deque<Notice>> NotificationCenter::history() const { return _history; }

u32 NotificationCenter::unread() const { return _unread; }

wptr<bool> NotificationCenter::aliveToken() const noexcept { return _alive; }

void NotificationCenter::rebuild() {
	_visible.clear();
	// Newest first so the newest notices win the slots; reversed afterwards to keep visible() oldest first.
	for (ref<const Notice> notice : _history | std::views::reverse) {
		if (_visible.size() >= maxVisible) {
			break;
		}

		const auto& rt = _runtime[notice.id];
		const auto isError = notice.severity == NoticeSeverity::eError;
		const auto background = notice.origin == NoticeOrigin::eBackground;
		if (rt.dismissed || rt.faded || (background && isError) || (_playMode && not isError)) {
			continue;
		}

		_visible.push_back(notice.id);
	}
	std::ranges::reverse(_visible);
}

void NotificationCenter::changed() const {
	if (onChanged) {
		onChanged();
	}
	// Copy: a hook may unsubscribe (or drop its owner) while the list is walked.
	const auto copy = withLock(_subscribersMtx, [&] { return _subscribers; });
	for (const auto& [id, fn] : copy) {
		fn();
	}
}

u64 NotificationCenter::resolve(const u64 id_) const {
	const auto it = _alias.find(id_);
	return it != _alias.end() ? it->second : id_;
}

/**/

namespace {
	/** Zero for notices that never fade: user errors and running progress */
	[[nodiscard]] std::chrono::steady_clock::duration fadeOf(ref<const Notice> notice_) {
		if (notice_.progress || notice_.severity == NoticeSeverity::eError) {
			return {};
		}

		return notice_.severity == NoticeSeverity::eWarning ? longFade : shortFade;
	}
}
