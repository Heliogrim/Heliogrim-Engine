#include "BindingScheduler.hpp"

#include "BindingBase.hpp"
#include "PollRate.hpp"
#include "../Widget/Widget.hpp"

import Engine.Common;
import std;

using namespace hg::engine::reflow;
using namespace hg;

namespace {
	[[nodiscard]] std::chrono::steady_clock::duration periodOf(const PollRate rate_) noexcept;

	/**/

	[[nodiscard]] bool isRunnable(ref<Widget> widget_, const StringView slot_) noexcept;
}

/**/

BindingScheduler::~BindingScheduler() {
	for (const auto binding : _attached) {
		if (binding != nullptr) {
			binding->unschedule();
		}
	}
}

void BindingScheduler::attach(ref<BindingBase> binding_) {
	binding_._scheduler = this;
	binding_._order = ++_attachCount;
	_attached.push_back(std::addressof(binding_));
	binding_.markDue();
}

void BindingScheduler::detach(ref<BindingBase> binding_) {
	if (binding_._scheduler != this) {
		return;
	}

	/* shortcut: linear search per detach, index the entries when tearing down large trees shows up in a profile */
	for (const auto entries : { &_attached, &_queue, &_running }) {
		std::ranges::replace(*entries, std::addressof(binding_), nullptr);
	}

	binding_.unschedule();
}

u32 BindingScheduler::tick(const std::chrono::steady_clock::time_point now_) {
	u32 ran = 0u;

	/* Whatever is marked while this tick runs lands in the other buffer. */
	std::swap(_queue, _running);
	for (std::size_t i = 0u; i < _running.size(); ++i) {
		const auto binding = _running[i];
		if (binding == nullptr) {
			continue;
		}

		if (not isRunnable(*binding->_widget, binding->_slot)) {
			_queue.push_back(binding);
			continue;
		}

		binding->_queued = false;
		run(*binding, now_);
		++ran;
	}
	_running.clear();

	for (std::size_t i = 0u; i < _attached.size(); ++i) {
		const auto binding = _attached[i];
		if (binding == nullptr || not binding->_next.has_value() || *binding->_next > now_ ||
			not isRunnable(*binding->_widget, binding->_slot)) {
			continue;
		}

		run(*binding, now_);
		++ran;
	}

	std::erase(_attached, nullptr);
	std::erase(_queue, nullptr);
	return ran;
}

void BindingScheduler::run(ref<BindingBase> binding_, const std::chrono::steady_clock::time_point now_) {
	/* The read or the slot write may replace the binding, unparent the widget or destroy it. */
	const auto widget = binding_._widget->weak_from_this().lock();
	const auto binding = binding_.shared_from_this();

	/* Advanced before the read, which may detach the binding. */
	if (const auto rate = binding_.rate(); rate.has_value()) {
		const auto period = periodOf(*rate);
		auto& next = binding_._next;

		if (not next.has_value()) {
			const auto turn = binding_._order * 0.618034;
			const auto offset = std::chrono::steady_clock::duration {
				static_cast<std::chrono::steady_clock::rep>(static_cast<double>(period.count()) * (turn - std::floor(turn)))
			};
			next = now_ + std::max(offset, std::chrono::steady_clock::duration { 1 });

		} else if (*next <= now_) {
			*next += period;
			if (*next <= now_) {
				*next = now_ + period;
			}
		}
	}

	binding_.evaluate();
}

/**/

namespace {
	std::chrono::steady_clock::duration periodOf(const PollRate rate_) noexcept {
		using duration = std::chrono::steady_clock::duration;
		if (rate_ == PollRate::eFrame) {
			/* One clock step, so that it is due again in the next tick but not in this one. */
			return duration { 1 };

		} else if (rate_ == PollRate::eHz30) {
			return std::chrono::duration_cast<duration>(std::chrono::seconds { 1 }) / 30;

		} else if (rate_ == PollRate::eHz4) {
			return std::chrono::duration_cast<duration>(std::chrono::milliseconds { 250 });

		} else if (rate_ == PollRate::eHz1) {
			return std::chrono::duration_cast<duration>(std::chrono::seconds { 1 });

		} else {
			std::unreachable();
		}
	}

	/**/

	bool isRunnable(ref<Widget> widget_, const StringView slot_) noexcept {
		/* shortcut: walks every ancestor per due binding, cache the visibility on the widget when deep trees show up in a profile */
		/* A due binding of a hidden part walks to the root in each tick, one weak lock per ancestor. */
		auto visible = widget_.state().isVisible();

		/* A null parent counts as root, so a container must call setParent(nullptr) on a child it drops. */
		for (auto ancestor = widget_.parent(); ancestor != nullptr; ancestor = ancestor->parent()) {
			/* The flag forgives what is hidden below it, never the widget which holds it. */
			visible = (ancestor->bindsHidden() || visible) && ancestor->state().isVisible();
		}

		return visible && not widget_.defersBinding(slot_);
	}
}
