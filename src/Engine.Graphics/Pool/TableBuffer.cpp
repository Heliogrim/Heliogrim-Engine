#include "TableBuffer.hpp"

#include <Engine.Common/__macro.hpp>

#include "../vkinc.hpp"
#include "../Device/Device.hpp"
#include "../Memory/AllocationResult.hpp"
#include "../Memory/GlobalPooledAllocator.hpp"
#include "../Memory/MemoryProperty.hpp"

import Engine.Asserts;
import Engine.Async;
import Engine.Logging;

using namespace hg::engine::graphics;
using namespace hg;

u64 hg::engine::graphics::grownCapacity(const u64 current_, const u64 required_, const f32 factor_, const u64 step_, const u64 maximum_) {
	if (required_ <= current_) {
		return current_;
	}

	const auto grown = static_cast<u64>(std::ceil(static_cast<f64>(current_) * factor_));
	const auto next = std::max(required_, grown);
	return std::min((next + step_ - 1uLL) / step_ * step_, maximum_);
}

bool TableGrowth::grow(const u64 size_) {
	const auto keep = not pending && size > 0uLL;
	// A buffer created since the last accept was never uploaded, the source stays the one before it.
	if (not pending) {
		sourceSize = size;
	}

	size = size_;
	++generation;
	pending = true;
	return keep;
}

bool TableGrowth::accept() {
	pending = false;
	return std::exchange(sourceSize, 0uLL) > 0uLL;
}

u64 TableGrowth::copySize() const {
	return pending ? sourceSize : 0uLL;
}

u64 TableGrowth::fillSize() const {
	return pending ? size - sourceSize : 0uLL;
}

Opt<Buffer> hg::engine::graphics::allocateTableBuffer(
	ref<const sptr<Device>> device_,
	const u64 size_,
	ref<const TableShape> shape_
) {
	auto created = Buffer {};
	// Without a device only the growth is tracked.
	if (device_ == nullptr) {
		return SomeVal(std::move(created));
	}

	const auto usage = vk::BufferUsageFlagBits::eTransferSrc | vk::BufferUsageFlagBits::eTransferDst |
		vk::BufferUsageFlagBits::eStorageBuffer;
	const auto info = vk::BufferCreateInfo {
		vk::BufferCreateFlags(), size_, usage, vk::SharingMode::eExclusive, 0uL, nullptr
	};

	auto buffer = vk::Buffer {};
	if (device_->vkDevice().createBuffer(&info, nullptr, &buffer) != vk::Result::eSuccess) {
		return None;
	}

	created.buffer = buffer;
	created.device = device_->vkDevice();
	created.size = size_;
	created.usageFlags = usage;

	const auto properties = MemoryProperties { MemoryProperty::eDeviceLocal };
	if (memory::allocate(*device_->allocator(), device_, properties, created) != memory::AllocationResult::eSuccess) {
		created.destroy();
		return None;
	}

	created.bind();
	return SomeVal(std::move(created));
}

TableBuffer::~TableBuffer() {
	_source.destroy();
	_buffer.destroy();
}

bool TableBuffer::reserve(
	ref<RetireQueue> queue_,
	ref<const sptr<Device>> device_,
	const u64 required_,
	ref<const TableShape> shape_
) {
	return reserve(
		queue_,
		required_,
		shape_,
		[&device_](const u64 size_, ref<const TableShape> failed_) {
			return allocateTableBuffer(device_, size_, failed_);
		}
	);
}

bool TableBuffer::reserve(
	ref<RetireQueue> queue_,
	const u64 required_,
	ref<const TableShape> shape_,
	TableAllocate allocate_
) {
	const auto records = _growth.size / shape_.stride;
	const auto next = grownCapacity(records, std::max(required_, shape_.initial), shape_.factor, shape_.step, shape_.maximum);
	if (next == records) {
		return true;
	}

	const auto size = next * shape_.stride;
	auto created = allocate_(size, shape_);
	if (not created.has_value()) {
		if (_growth.size == 0uLL) {
			::hg::panic(std::format("Failed to allocate {} bytes for the table buffer '{}'", size, shape_.name));
		}

		if (size > _failedSize) {
			_failedSize = size;
			IM_CORE_ERRORF("Failed to allocate {} bytes for the table buffer '{}'", size, shape_.name);
		}
		return false;
	}

	_failedSize = 0uLL;
	auto dropped = Buffer {};
	const auto retire = withLock(
		_lock,
		[&] {
			// By size: without a device every handle is null.
			const auto inPlace = _growth.size > 0uLL;
			const auto keep = _growth.grow(size);
			if (keep) {
				_source = std::move(_buffer);

			} else {
				dropped = std::move(_buffer);
			}

			_buffer = std::move(*created);
			return inPlace && not keep;
		}
	);

	if (retire) {
		queue_.defer([buffer = std::move(dropped)]() mutable { buffer.destroy(); });
	}

	return true;
}

void TableBuffer::accept(ref<RetireQueue> queue_) {
	auto retired = Buffer {};
	const auto retire = withLock(
		_lock,
		[&] {
			if (not _growth.accept()) {
				return false;
			}

			retired = std::move(_source);
			return true;
		}
	);

	if (retire) {
		queue_.defer([source = std::move(retired)]() mutable { source.destroy(); });
	}
}

void TableBuffer::describe(ref<TableUpload> upload_) const {
	const concurrent::SpinLock guard { _lock };
	upload_.buffer = _buffer.buffer;
	upload_.size = _growth.size;
	upload_.generation = _growth.generation;
	upload_.copySize = _growth.copySize();
	upload_.source = upload_.copySize > 0uLL ? _source.buffer : VkBuffer {};
	upload_.fillSize = _growth.fillSize();
}

u64 TableBuffer::generation() const {
	const concurrent::SpinLock guard { _lock };
	return _growth.generation;
}
