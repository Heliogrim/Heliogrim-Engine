#include "TableBuffer.hpp"

#include <Engine.Common/__macro.hpp>

#include "../vkinc.hpp"
#include "../Device/Device.hpp"
#include "../Memory/AllocationResult.hpp"
#include "../Memory/GlobalPooledAllocator.hpp"
#include "../Memory/MemoryProperty.hpp"

import Engine.Asserts;
import Engine.Async;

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

TableBuffer::~TableBuffer() {
	_source.destroy();
	_buffer.destroy();
}

void TableBuffer::reserve(ref<const sptr<Device>> device_, const u64 required_, ref<const TableShape> shape_) {
	const auto records = _growth.size / shape_.stride;
	const auto next = grownCapacity(records, std::max(required_, shape_.initial), shape_.factor, shape_.step, shape_.maximum);
	if (next == records) {
		return;
	}

	const auto size = next * shape_.stride;
	auto created = Buffer {};
	// Without a device only the growth is tracked.
	if (device_ != nullptr) {
		const auto usage = vk::BufferUsageFlagBits::eTransferSrc | vk::BufferUsageFlagBits::eTransferDst |
			vk::BufferUsageFlagBits::eStorageBuffer;
		const auto info = vk::BufferCreateInfo { vk::BufferCreateFlags(), size, usage, vk::SharingMode::eExclusive, 0uL, nullptr };

		auto buffer = vk::Buffer {};
		if (device_->vkDevice().createBuffer(&info, nullptr, &buffer) != vk::Result::eSuccess) {
			::hg::panic(std::format("Failed to allocate {} bytes for the table buffer '{}'", size, shape_.name));
		}

		created.buffer = buffer;
		created.device = device_->vkDevice();
		created.size = size;
		created.usageFlags = usage;

		const auto properties = MemoryProperties { MemoryProperty::eDeviceLocal };
		const auto result = memory::allocate(*device_->allocator(), device_, properties, created);
		if (result != memory::AllocationResult::eSuccess) {
			// shortcut: a table that cannot grow ends the process, report it to the caller once a scene can shed load.
			::hg::panic(std::format("Failed to allocate {} bytes for the table buffer '{}'", size, shape_.name));
		}

		created.bind();
	}

	auto dropped = Buffer {};
	withLock(
		_lock,
		[&] {
			if (_growth.grow(size)) {
				_source = std::move(_buffer);

			} else {
				dropped = std::move(_buffer);
			}

			_buffer = std::move(created);
		}
	);

	dropped.destroy();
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
