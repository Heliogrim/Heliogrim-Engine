#include "TimestampPool.hpp"

#include "../vkinc.hpp"
#include "../Command/CommandQueue.hpp"

import Engine.Asserts;
import Engine.Common;

using namespace hg::engine::graphics;
using namespace hg;

TimestampPool::TimestampPool(ref<const sptr<Device>> device_, const u32 count_) :
	_device(device_),
	_pool(nullptr),
	_count(count_),
	_validBits(0uL),
	_period(device_->limits().timestampPeriod) {

	if (_count == 0uL) {
		::hg::panic("TimestampPool requires a query count of at least 1, got 0");
	}

	const auto families = _device->vkPhysicalDevice().getQueueFamilyProperties();
	_validBits = families[_device->graphicsQueue()->familyIdx()].timestampValidBits;
	if (_validBits == 0uL) {
		::hg::panic("the graphics queue family reports timestampValidBits 0: GPU timestamps are unavailable");
	}

	const auto info = ::vk::QueryPoolCreateInfo { {}, ::vk::QueryType::eTimestamp, _count };
	_pool = _device->vkDevice().createQueryPool(info);
}

TimestampPool::~TimestampPool() {
	_device->vkDevice().destroyQueryPool(static_cast<::vk::QueryPool>(_pool));
}

_::VkQueryPool TimestampPool::pool() const noexcept {
	return _pool;
}

u32 TimestampPool::count() const noexcept {
	return _count;
}

u32 TimestampPool::validBits() const noexcept {
	return _validBits;
}

f32 TimestampPool::period() const noexcept {
	return _period;
}

Vector<u64> TimestampPool::read() const {
	auto values = Vector<u64>(_count);
	const auto result = _device->vkDevice().getQueryPoolResults(
		static_cast<::vk::QueryPool>(_pool),
		0uL,
		_count,
		_count * sizeof(u64),
		values.data(),
		sizeof(u64),
		::vk::QueryResultFlagBits::e64 | ::vk::QueryResultFlagBits::eWait
	);
	if (result != ::vk::Result::eSuccess) {
		::hg::panic("reading timestamp query results failed");
	}

	return values;
}

f64 hg::engine::graphics::timestampIntervalNs(const u64 t0_, const u64 t1_, const u32 validBits_, const f32 period_) noexcept {
	const auto mask = validBits_ >= 64uL ? ~0uLL : (1uLL << validBits_) - 1uLL;
	return static_cast<f64>(((t1_ & mask) - (t0_ & mask)) & mask) * period_;
}
