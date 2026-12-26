#include "BindingBase.hpp"

#include "BindingScheduler.hpp"
#include "../Widget/Widget.hpp"

import Engine.Common;
import std;

using namespace hg::engine::reflow;
using namespace hg;

/**/

BindingBase::BindingBase(ref<Widget> widget_, const StringView slot_) noexcept :
	_widget(std::addressof(widget_)),
	_slot(slot_) {}

BindingBase::~BindingBase() {
	if (_scheduler != nullptr) {
		_scheduler->detach(*this);
	}
}

StringView BindingBase::slot() const noexcept {
	return _slot;
}

void BindingBase::markDue() {
	if (_scheduler != nullptr && not _queued) {
		_queued = true;
		_scheduler->_queue.push_back(this);
	}
}

bool BindingBase::isAttached() const noexcept {
	return _scheduler != nullptr;
}

void BindingBase::reportMissing(const bool missing_) {
	/* The slot write may have replaced the binding. */
	if (isAttached() && _missing != missing_) {
		_missing = missing_;
		_widget->onBindingMissing(_slot, missing_);
	}
}

void BindingBase::unschedule() noexcept {
	_scheduler = nullptr;
	_next = None;
	_queued = false;
}
