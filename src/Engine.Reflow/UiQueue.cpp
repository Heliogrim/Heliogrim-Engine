#include "UiQueue.hpp"

import Engine.Async;

using namespace hg::engine::reflow;
using namespace hg;

UiQueue::UiQueue() :
	_mtx(),
	_drainMtx(),
	_drainThread(),
	_pending(),
	_tickers(),
	_nextId(1uLL),
	_closed(false) {}

UiQueue::~UiQueue() = default;

void UiQueue::post(mref<std::function<void()>> fn_) {
	withLock(
		_mtx,
		[&] {
			if (_closed) {
				return;
			}

			_pending.push_back(std::move(fn_));
		}
	);
}

u64 UiQueue::addTicker(mref<std::function<void()>> fn_) {
	return withLock(
		_mtx,
		[&] {
			if (_closed) {
				return 0uLL;
			}

			const auto id = _nextId++;
			_tickers.emplace_back(id, std::move(fn_));
			return id;
		}
	);
}

void UiQueue::removeTicker(const u64 id_) {
	// Inside the drain (a ticker removing itself) apply at once; otherwise wait for the running drain.
	const auto inDrain = _drainThread.load() == std::this_thread::get_id();
	auto drainGuard = concurrent::SpinLock { _drainMtx, concurrent::defer_lock };
	if (not inDrain) {
		drainGuard.lock();
	}

	withLock(_mtx, [&] { std::erase_if(_tickers, [id_](const auto& entry_) { return entry_.first == id_; }); });
}

void UiQueue::drain() {
	// Assumes posted callbacks and tickers never park: the fiber stays on one thread for the whole drain.
	auto drainGuard = concurrent::SpinLock { _drainMtx };
	_drainThread.store(std::this_thread::get_id());

	auto work = Vector<std::function<void()>> {};
	withLock(_mtx, [&] { work.swap(_pending); });
	for (const auto& fn : work) {
		fn();
	}

	// Snapshot ids, re-resolve each under the lock so a ticker removed mid-drain never runs.
	auto ids = Vector<u64> {};
	withLock(
		_mtx,
		[&] {
			for (const auto& entry : _tickers) {
				ids.push_back(entry.first);
			}
		}
	);
	for (const auto id : ids) {
		auto fn = withLock(
			_mtx,
			[&] {
				const auto it = std::ranges::find(_tickers, id, &decltype(_tickers)::value_type::first);
				return it != _tickers.end() ? it->second : std::function<void()> {};
			}
		);
		if (not fn) {
			continue;
		}

		fn();
	}

	_drainThread.store(std::thread::id {});
}

void UiQueue::clear() {
	const auto inDrain = _drainThread.load() == std::this_thread::get_id();
	auto drainGuard = concurrent::SpinLock { _drainMtx, concurrent::defer_lock };
	if (not inDrain && not drainGuard.try_lock()) {
		if (onClearBlocked) {
			onClearBlocked();
		}
		drainGuard.lock();
	}

	withLock(
		_mtx,
		[&] {
			_closed = true;
			_pending.clear();
			_tickers.clear();
		}
	);
}

ref<UiQueue> UiQueue::get() {
	static auto instance = UiQueue {};
	return instance;
}
