#include "RetireQueue.hpp"

#include <Engine.Common/__macro.hpp>

import Engine.Asserts;
import std;

using namespace hg::engine::graphics;
using namespace hg;

namespace {
	// Runs every entry; the first exception is returned so one throw neither drops the batch nor the ran count.
	template <typename R, typename F>
	std::exception_ptr runAll(R& run_, F&& each_) {
		std::exception_ptr first {};
		for (auto& entry : run_) {
			try {
				each_(entry);
			} catch (...) {
				if (not first) {
					first = std::current_exception();
				}
			}
		}
		return first;
	}
}

void RetireQueue::defer(mref<item_type> item_, const u64 owner_) {
	{
		auto guard = concurrent::SpinLock { _lock };
		// A closed queue still takes items deferred by an item this thread's drain() runs; the drain loop runs them.
		if (not _closed || std::ranges::find(_draining, std::this_thread::get_id()) != _draining.end()) {
			++_deferred;
			_pending.push_back(Pending { std::move(item_), owner_, _lastId });
			return;
		}
	}

	// Q-7: the queue is gone, nothing can still read the item.
	::hg::assertd(false);
	{
		auto guard = concurrent::SpinLock { _lock };
		++_deferred;
		++_ran;
	}
	item_();
}

void RetireQueue::defer(mref<item_type> item_) {
	defer(std::move(item_), 0uLL);
}

void RetireQueue::staged(nmpt<resource::CopyOnWriteBase> res_) {
	auto guard = concurrent::SpinLock { _stagedLock };
	if (std::ranges::find(_staged, res_) == _staged.end()) {
		_staged.push_back(res_);
	}
}

void RetireQueue::unstaged(nmpt<resource::CopyOnWriteBase> res_) {
	auto guard = concurrent::SpinLock { _stagedLock };
	if (const auto it = std::ranges::find(_staged, res_); it != _staged.end()) {
		_staged.erase(it);
	}
}

u64 RetireQueue::begin() {
	auto guard = concurrent::SpinLock { _lock };
	_open.push_back(++_lastId);
	return _lastId;
}

void RetireQueue::end(const u64 id_) {
	auto guard = concurrent::SpinLock { _lock };
	if (const auto it = std::ranges::find(_open, id_); it != _open.end()) {
		_open.erase(it);
	}
}

void RetireQueue::extract(FnRef<u64()> reserved_, const u64 completed_) {

	Vector<Ripe> run {};
	{
		auto guard = concurrent::SpinLock { _lock };
		// Every allocation before the first mutation: a bad_alloc leaves no stale _running entry for drain(owner) to wait on.
		_running.reserve(_running.size() + 1uz);

		// shortcut: one tag value, correct for the single graphics timeline; a per-queue tag tuple once a second queue reads snapshot data (spec 5.3)
		std::size_t stamped = 0uz;
		const auto guardOpen = _open.empty() ? ~0uLL : _open.front();
		while (stamped < _pending.size() && _pending[stamped].newest < guardOpen) {
			++stamped;
		}

		if (stamped > 0uz) {
			// Read once, after the guard holds; every stamp of this call shares it.
			const auto tag = reserved_();
			_ripe.reserve(_ripe.size() + stamped);
			for (std::size_t i = 0uz; i < stamped; ++i) {
				_ripe.push_back(Ripe { std::move(_pending[i].item), _pending[i].owner, tag });
			}
			_pending.erase(_pending.begin(), _pending.begin() + static_cast<std::ptrdiff_t>(stamped));
		}

		std::size_t ripe = 0uz;
		while (ripe < _ripe.size() && _ripe[ripe].tag <= completed_) {
			++ripe;
		}
		run.reserve(ripe);
		std::move(_ripe.begin(), _ripe.begin() + static_cast<std::ptrdiff_t>(ripe), std::back_inserter(run));
		_ripe.erase(_ripe.begin(), _ripe.begin() + static_cast<std::ptrdiff_t>(ripe));
		_running.push_back(std::this_thread::get_id());
	}

	const auto err = runAll(
		run,
		[&](auto& entry) {
			if (_observer) {
				_observer(entry.tag, completed_);
			}
			entry.item();
		}
	);

	settle(run.size());
	if (err) {
		std::rethrow_exception(err);
	}
}

void RetireQueue::drain() {

	{
		auto guard = concurrent::SpinLock { _lock };
		_draining.push_back(std::this_thread::get_id());
	}

	// Fixed point: running an item may defer more (a dropped Material frees its textures).
	std::exception_ptr err {};
	for (;;) {
		Vector<Ripe> run {};
		{
			auto guard = concurrent::SpinLock { _lock };
			// allocate first, register last (see extract)
			_running.reserve(_running.size() + 1uz);
			run.reserve(_ripe.size() + _pending.size());
			std::move(_ripe.begin(), _ripe.end(), std::back_inserter(run));
			_ripe.clear();
			for (auto& entry : _pending) {
				run.push_back(Ripe { std::move(entry.item), entry.owner, 0uLL });
			}
			_pending.clear();
			_running.push_back(std::this_thread::get_id());
		}

		const auto batch = run.size();
		if (auto first = runAll(run, [](auto& entry) { entry.item(); }); first && not err) {
			err = first;
		}
		settle(batch);
		if (batch == 0uz) {
			break;
		}
	}

	{
		auto guard = concurrent::SpinLock { _lock };
		_draining.erase(std::ranges::find(_draining, std::this_thread::get_id()));
	}
	if (err) {
		std::rethrow_exception(err);
	}
}

void RetireQueue::drain(const u64 owner_) {

	Vector<Ripe> run {};
	{
		auto guard = concurrent::SpinLock { _lock };
		// allocate first, register last (see extract)
		_running.reserve(_running.size() + 1uz);
		run.reserve(_ripe.size() + _pending.size());
		for (auto& entry : _ripe) {
			if (entry.owner == owner_) {
				run.push_back(std::move(entry));
			}
		}
		std::erase_if(_ripe, [&](const auto& entry_) { return entry_.owner == owner_; });
		for (auto& entry : _pending) {
			if (entry.owner == owner_) {
				run.push_back(Ripe { std::move(entry.item), entry.owner, 0uLL });
			}
		}
		std::erase_if(_pending, [&](const auto& entry_) { return entry_.owner == owner_; });
		_running.push_back(std::this_thread::get_id());
	}

	const auto err = runAll(run, [](auto& entry) { entry.item(); });

	settle(run.size());

	// A batch another thread already took may hold this owner's entries; the owner must not die before it ran.
	bool self = false;
	{
		auto guard = concurrent::SpinLock { _lock };
		self = std::ranges::find(_running, std::this_thread::get_id()) != _running.end();
	}
	::hg::assertd(not self);
	while (not self) {
		{
			auto guard = concurrent::SpinLock { _lock };
			if (_running.empty()) {
				break;
			}
		}
		std::this_thread::yield();
	}
	if (err) {
		std::rethrow_exception(err);
	}
}

void RetireQueue::close() {
	auto guard = concurrent::SpinLock { _lock };
	_closed = true;
}

void RetireQueue::publishAll() {
	auto guard = concurrent::SpinLock { _stagedLock };
	{
		auto inner = concurrent::SpinLock { _lock };
		// A closed queue runs publish() -> defer inline under _stagedLock; a destroyed resource would then self-deadlock in unstaged().
		::hg::assertd(not _closed);
		if (_closed) {
			return;
		}
	}
	// false = lost the try_lock to an off-tick guard, the entry stays for the next extract.
	std::erase_if(_staged, [](const auto& res_) { return res_->publish(); });
}

bool RetireQueue::draining() const noexcept {
	auto guard = concurrent::SpinLock { _lock };
	return _closed || not _draining.empty();
}

u64 RetireQueue::deferred() const {
	auto guard = concurrent::SpinLock { _lock };
	return _deferred;
}

u64 RetireQueue::ran() const {
	auto guard = concurrent::SpinLock { _lock };
	return _ran;
}

void RetireQueue::observe(std::function<void(const u64 tag_, const u64 completed_)> observer_) {
	_observer = std::move(observer_);
}

void RetireQueue::settle(const std::size_t ran_) {
	auto guard = concurrent::SpinLock { _lock };
	_ran += ran_;
	_running.erase(std::ranges::find(_running, std::this_thread::get_id()));
}
