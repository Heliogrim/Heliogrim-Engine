#pragma once

#include <cassert>

#include "../Buffer/SparseBuffer.hpp"
#include "../Buffer/SparseBufferView.hpp"
#include "../Command/CommandBuffer.hpp"
#include "../Command/CommandPool.hpp"
#include "../Command/CommandQueue.hpp"
#include "../Memory/GlobalPooledAllocator.hpp"
#include "../Memory/VirtualMemory.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::graphics {
	constexpr u64 legacyPoolClampBytes = 2uLL << 30uLL;

	/** OC6: a legacy pool buffer stays bindable as one storage descriptor, in whole elements. */
	[[nodiscard]] constexpr u64 legacyPoolReservation(
		const u64 requested_,
		const u64 maxBufferSize_,
		const u64 maxStorageBufferRange_,
		const u64 elementSize_
	) noexcept {
		assert(elementSize_ != 0uLL);
		// The range term also clamps buffers without eStorageBuffer usage (today both), for the future storage user (W15.3, OC6).
		const auto clamped = (std::min)(
			(std::min)(requested_, maxBufferSize_),
			(std::min)(maxStorageBufferRange_, legacyPoolClampBytes)
		);
		return clamped / elementSize_ * elementSize_;
	}

	template <typename ValueType_>
	class SparseRangePooled {
	public:
		using this_type = SparseRangePooled<ValueType_>;

	public:
		SparseRangePooled(cref<sptr<Device>> device_) :
			_device(device_),
			_allocator(_device->allocator()),
			_buffer(nullptr),
			_usableSize(0uLL),
			_monotonicOffset(0uL),
			_releasedList() {}

		SparseRangePooled(cref<this_type>) = delete;

		SparseRangePooled(mref<this_type>) = delete;

		~SparseRangePooled() = default;

	private:
	public:
		vk::BufferCreateFlags _vkBufferCreate;
		vk::BufferUsageFlags _vkBufferUsage;

	public:
		void setup(u64 reserved_, const u64 elementSize_ = 1uLL) {

			assert(_buffer == nullptr);

			/**/

			const auto reservedSize = legacyPoolReservation(
				reserved_,
				_device->maxBufferSize(),
				_device->limits().maxStorageBufferRange,
				elementSize_
			);
			assert(reservedSize != 0uLL);

			vk::BufferCreateInfo bci {
				vk::BufferCreateFlagBits::eSparseBinding | vk::BufferCreateFlagBits::eSparseResidency | _vkBufferCreate,
				reservedSize,
				_vkBufferUsage,
				vk::SharingMode::eExclusive,
				0uL,
				nullptr,
				nullptr
			};

			auto vkBuffer = _device->vkDevice().createBuffer(bci);

			const auto req = _device->vkDevice().getBufferMemoryRequirements(vkBuffer);
			// pages are bound whole, so a partial last page is not usable
			_usableSize = reservedSize / req.alignment * req.alignment / elementSize_ * elementSize_;
			assert(_usableSize != 0uLL);
			const auto layout = memory::MemoryLayout {
				req.alignment,
				MemoryProperty::eDeviceLocal,
				req.memoryTypeBits
			};

			auto memory = make_uptr<VirtualMemory>(_allocator, layout, req.size);
			auto buffer = make_uptr<SparseBuffer>(std::move(memory), reservedSize, vkBuffer, bci.usage);

			buffer->updateBindingData();
			buffer->enqueueBindingSync(_device->graphicsQueue());

			_buffer = std::move(buffer);
		}

		void destroy() {

			if (not _buffer) {
				return;
			}

			_buffer.reset();
			_usableSize = 0uLL;
			_monotonicOffset = 0uL;
			_releasedList.clear();
		}

	private:
		sptr<Device> _device;
		nmpt<memory::GlobalPooledAllocator> _allocator;

	private:
		uptr<SparseBuffer> _buffer;

		u64 _usableSize;
		u64 _monotonicOffset;
		Vector<std::pair<u64, u64>> _releasedList;

		/** Guards _monotonicOffset and _releasedList; never held across GPU work. */
		mutable concurrent::SpinMutex _lock {};
		/** Serializes page growth and binding (waits on a fence); only taken by acquire. */
		concurrent::SpinMutex _bindLock {};

	private:
		// shortcut: replaces _buffer under live views and is not called today; upgrade before enabling growth (the grown usable size is page-rounded, not element-floored).
		void grow(u64 required_) {

			const auto alignment = _buffer->memory()->layout().align;

			const auto prevSize = _buffer->memorySize();
			const auto nextSize = (required_ / alignment) * alignment + ((required_ % alignment) ? alignment : 0uLL);

			/**/

			vk::BufferCreateInfo bci {
				vk::BufferCreateFlagBits::eSparseBinding | vk::BufferCreateFlagBits::eSparseResidency | _vkBufferCreate,
				nextSize,
				_vkBufferUsage,
				vk::SharingMode::eExclusive,
				0uL,
				nullptr,
				nullptr
			};

			auto vkBuffer = _device->vkDevice().createBuffer(bci);

			const auto req = _device->vkDevice().getBufferMemoryRequirements(vkBuffer);
			const auto layout = memory::MemoryLayout {
				req.alignment,
				MemoryProperty::eDeviceLocal,
				req.memoryTypeBits
			};

			auto memory = make_uptr<VirtualMemory>(_allocator, layout, req.size);
			auto buffer = make_uptr<SparseBuffer>(std::move(memory), nextSize, vkBuffer, bci.usage);

			const auto requiredPages = (nextSize / req.alignment) + ((nextSize % req.alignment) ? 1uLL : 0uLL);

			for (u64 page = 0uLL; page < requiredPages; ++page) {
				auto vbp = buffer->addPage(req.alignment, req.alignment * page);
				[[maybe_unused]] const auto loadResult = vbp->load();
				assert(loadResult);
			}

			buffer->updateBindingData();
			buffer->enqueueBindingSync(_device->graphicsQueue());

			/**/

			const auto cmdPool = _device->transferQueue()->pool();
			cmdPool->lck().lock();
			auto cmd = cmdPool->make();

			cmd.begin();
			std::array<vk::BufferMemoryBarrier, 2uLL> before {
				vk::BufferMemoryBarrier {
					vk::AccessFlagBits::eShaderRead, vk::AccessFlagBits::eTransferRead, 0uL, 0uL, _buffer->vkBuffer(),
					0uL, prevSize
				},
				vk::BufferMemoryBarrier {
					vk::AccessFlags {}, vk::AccessFlagBits::eTransferWrite, 0uL, 0uL, buffer->vkBuffer(), 0uL, nextSize
				}
			};
			cmd.vkCommandBuffer().pipelineBarrier(
				vk::PipelineStageFlagBits::eAllCommands,
				vk::PipelineStageFlagBits::eTransfer,
				vk::DependencyFlagBits::eByRegion,
				0uL,
				nullptr,
				static_cast<u32>(before.size()),
				before.data(),
				0uL,
				nullptr
			);

			const vk::BufferCopy region { 0uL, 0uL, prevSize };
			cmd.vkCommandBuffer().copyBuffer(_buffer->vkBuffer(), buffer->vkBuffer(), 1uL, &region);

			std::array<vk::BufferMemoryBarrier, 2uLL> after {
				vk::BufferMemoryBarrier {
					vk::AccessFlagBits::eTransferRead, vk::AccessFlagBits::eShaderRead, 0uL, 0uL, _buffer->vkBuffer(),
					0uL, prevSize
				},
				vk::BufferMemoryBarrier {
					vk::AccessFlagBits::eTransferWrite, vk::AccessFlagBits::eShaderRead, 0uL, 0uL, buffer->vkBuffer(),
					0uL, nextSize
				}
			};
			cmd.vkCommandBuffer().pipelineBarrier(
				vk::PipelineStageFlagBits::eTransfer,
				vk::PipelineStageFlagBits::eAllCommands,
				vk::DependencyFlagBits::eByRegion,
				0uL,
				nullptr,
				static_cast<u32>(after.size()),
				after.data(),
				0uL,
				nullptr
			);
			cmd.end();

			_device->transferQueue()->submitWait(cmd);

			cmd.release();
			cmdPool->lck().unlock();

			/**/

			_buffer = std::move(buffer);
			_usableSize = nextSize;
		}

	public:
		[[nodiscard]] bool owns(cref<SparseBufferView> view_) const noexcept {
			return &view_.owner() == _buffer.get();
		}

		// shortcut: released ranges are never coalesced and pages are never unbound; upgrade when fragmentation or residency matters.
		[[nodiscard]] uptr<SparseBufferView> acquire(u64 requestSize_) {
			concurrent::SpinLock guard { _lock };

			auto mark = _releasedList.end();
			for (auto it = _releasedList.begin(); it != _releasedList.end(); ++it) {

				const auto range = it->second - it->first;
				if (range < requestSize_) {
					continue;
				}

				if (mark == _releasedList.end() || range < (mark->second - mark->first)) {
					mark = it;
				}
			}

			if (mark != _releasedList.end() && (mark->second - mark->first) >= requestSize_) {
				const auto range = *mark;
				_releasedList.erase(mark);
				guard.unlock();
				return _buffer->makeView(range.first, (range.second - range.first));
			}

			/**/

			if (requestSize_ > _usableSize - _monotonicOffset) {
				return nullptr;
			}

			_monotonicOffset += requestSize_;
			const auto range = std::pair(_monotonicOffset - requestSize_, _monotonicOffset);
			guard.unlock();

			/**/

			// Pages are grown to cover the range end, so concurrent acquires may find their pages already bound.
			{
				concurrent::SpinLock bindGuard { _bindLock };

				const auto pageAlign = _buffer->memory()->layout().align;
				const auto requiredPages = (range.second / pageAlign) + ((range.second % pageAlign) ? 1uLL : 0uLL);

				const u64 basePage = _buffer->getPageCount();
				if (requiredPages > basePage) {
					for (u64 page = basePage; page < requiredPages; ++page) {

						auto vbp = _buffer->addPage(pageAlign, page * pageAlign);
						[[maybe_unused]] const auto loadResult = vbp->load();
						assert(loadResult);
					}

					_buffer->updateBindingData(basePage);
					_buffer->enqueueBindingSync(_device->graphicsQueue());
				}
			}

			/**/

			return _buffer->makeView(range.first, requestSize_);
		}

		[[nodiscard]] u64 usableSize() const {
			concurrent::SpinLock guard { _lock };
			return _usableSize;
		}

		/** Bytes left behind the monotonic offset; released ranges are not counted. */
		[[nodiscard]] u64 tailSpace() const {
			concurrent::SpinLock guard { _lock };
			return _usableSize - _monotonicOffset;
		}

		/** Test hook: ranges currently returned and not yet reused. */
		[[nodiscard]] u64 releasedRanges() const {
			concurrent::SpinLock guard { _lock };
			return _releasedList.size();
		}

		void release(mref<uptr<SparseBufferView>> view_) {
			const auto range = std::pair(view_->offset(), view_->offset() + view_->size());
			view_.reset();

			concurrent::SpinLock guard { _lock };
			_releasedList.emplace_back(range);
		}
	};
}
