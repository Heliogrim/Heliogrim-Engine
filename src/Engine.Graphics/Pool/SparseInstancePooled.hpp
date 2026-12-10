#pragma once

#include <cstdlib>
#include <Engine.Common/__macro.hpp>

#include "../Buffer/SparseBuffer.hpp"
#include "../Buffer/SparseBufferView.hpp"
#include "../Command/CommandBuffer.hpp"
#include "../Command/CommandPool.hpp"
#include "../Command/CommandQueue.hpp"
#include "../Memory/GlobalPooledAllocator.hpp"
#include "../Memory/VirtualMemory.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Logging;
#endif

namespace hg::engine::graphics {
	template <typename ValueType_>
	class SparseInstancePooled {
	public:
		using this_type = SparseInstancePooled<ValueType_>;

	public:
		constexpr static auto stride = sizeof(ValueType_);

	public:
		SparseInstancePooled(cref<sptr<Device>> device_) :
			_device(device_),
			_allocator(_device->allocator()),
			_buffer(nullptr),
			_monotonicIndex(0uL),
			_releasedList() {}

		SparseInstancePooled(cref<this_type>) = delete;

		SparseInstancePooled(mref<this_type>) = delete;

		~SparseInstancePooled() = default;

	public:
		void setup(u32 reservedInstances_) {

			assert(_buffer == nullptr);

			/**/

			const auto reservedSize = stride * reservedInstances_;
			if (reservedSize > _device->maxBufferSize()) {
				::hg::panic(
					"SparseInstancePooled reservation of " + std::to_string(reservedSize) + " bytes (stride " + std::to_string(stride) +
					") exceeds maxBufferSize " + std::to_string(_device->maxBufferSize())
				);
			}

			vk::BufferCreateInfo bci {
				vk::BufferCreateFlagBits::eSparseBinding | vk::BufferCreateFlagBits::eSparseResidency,
				reservedSize,
				vk::BufferUsageFlagBits::eStorageBuffer | vk::BufferUsageFlagBits::eTransferSrc |
				vk::BufferUsageFlagBits::eTransferDst,
				vk::SharingMode::eExclusive,
				0uL,
				nullptr,
				nullptr
			};

			auto vkBuffer = _device->vkDevice().createBuffer(bci);

			const auto req = _device->vkDevice().getBufferMemoryRequirements(vkBuffer);
			const auto layout = memory::MemoryLayout {
				req.alignment,
				MemoryProperty::eHostVisible,
				req.memoryTypeBits
			};

			auto memory = make_uptr<VirtualMemory>(_allocator, layout, req.size);
			auto buffer = make_uptr<SparseBuffer>(std::move(memory), reservedSize, vkBuffer, bci.usage);

			const auto requiredPages = (reservedSize / req.alignment) + ((reservedSize % req.alignment) ? 1uLL : 0uLL);

			for (u64 page = 0uLL; page < requiredPages; ++page) {
				auto vbp = buffer->addPage(req.alignment, req.alignment * page);
				[[maybe_unused]] const auto loadResult = vbp->load();
				assert(loadResult);
			}

			buffer->updateBindingData();
			buffer->enqueueBindingSync(_device->graphicsQueue());

			buffer->stamp();
			_buffer = std::move(buffer);
		}

		void destroy() {

			if (not _buffer) {
				return;
			}

			_buffer.reset();
			_monotonicIndex = 0uL;
			_releasedList.clear();
		}

	private:
		sptr<Device> _device;
		nmpt<memory::GlobalPooledAllocator> _allocator;

	private:
		uptr<SparseBuffer> _buffer;

		u32 _monotonicIndex;
		Vector<u32> _releasedList;

	private:
		[[nodiscard]] u64 liveSize() const {
			return (std::min)(_buffer->memorySize(), _buffer->size());
		}

		void grow(s64 requiredBytes_) {

			constexpr auto default_step_size = 1uLL;
			constexpr auto default_sparse_buffer_align = 128uLL;

			const auto prevSize = liveSize();
			const auto nextSize = (requiredBytes_ > 0) ?
				(std::max)(static_cast<u64>(requiredBytes_), _buffer->memorySize()) :
				_buffer->memorySize() + default_step_size * stride;

			const auto dr = lldiv(nextSize, default_sparse_buffer_align);
			const auto maxSize = _device->maxBufferSize();
			const auto maxSizeAligned = (maxSize / default_sparse_buffer_align) * default_sparse_buffer_align;
			const auto nextSizeAligned = (std::min)((dr.quot + (dr.rem > 0 ? 1uLL : 0uLL)) * default_sparse_buffer_align, maxSizeAligned);

			// Without the check, a capped grow rebuilds at the same or a smaller size and the caller's view runs past the end.
			if (nextSizeAligned <= prevSize || (requiredBytes_ > 0 && nextSizeAligned < static_cast<u64>(requiredBytes_))) {
				::hg::panic(
					"SparseInstancePooled cannot grow: stride " + std::to_string(stride) + ", live " + std::to_string(prevSize) +
					" bytes, required " + std::to_string(requiredBytes_) +
					" bytes, maxBufferSize " + std::to_string(maxSize)
				);
			}

			/**/

			vk::BufferCreateInfo bci {
				vk::BufferCreateFlagBits::eSparseBinding | vk::BufferCreateFlagBits::eSparseResidency,
				nextSizeAligned,
				vk::BufferUsageFlagBits::eStorageBuffer | vk::BufferUsageFlagBits::eTransferSrc |
				vk::BufferUsageFlagBits::eTransferDst,
				vk::SharingMode::eExclusive,
				0uL,
				nullptr,
				nullptr
			};

			auto vkBuffer = _device->vkDevice().createBuffer(bci);

			const auto req = _device->vkDevice().getBufferMemoryRequirements(vkBuffer);
			const auto layout = memory::MemoryLayout {
				req.alignment,
				MemoryProperty::eHostVisible,
				req.memoryTypeBits
			};

			auto memory = make_uptr<VirtualMemory>(_allocator, layout, req.size);
			auto buffer = make_uptr<SparseBuffer>(std::move(memory), nextSizeAligned, vkBuffer, bci.usage);

			const auto requiredPages = (nextSizeAligned / req.alignment) + ((nextSizeAligned % req.alignment) ?
				1uLL :
				0uLL);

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
					vk::AccessFlags {}, vk::AccessFlagBits::eTransferWrite, 0uL, 0uL, buffer->vkBuffer(), 0uL,
					nextSizeAligned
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
					0uL, nextSizeAligned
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

			buffer->stamp();
			_buffer = std::move(buffer);
		}

	public:
		struct AcquireResult {
			u32 instanceIndex;
			uptr<SparseBufferView> dataView;
		};

		[[nodiscard]] AcquireResult acquire() {

			if (not _releasedList.empty()) {

				const auto index = _releasedList.back();
				_releasedList.pop_back();

				return { index, _buffer->makeView(index * stride, stride) };
			}

			/**/

			auto index = _monotonicIndex++;

			if (liveSize() < (index + 1uLL) * stride) {
				grow(-1LL);
			}

			return { index, _buffer->makeView(index * stride, stride) };
		}

		[[nodiscard]] AcquireResult acquire(const u32 instance_) {

			if (not _releasedList.empty()) {

				auto iter = _releasedList.rbegin();
				for (; iter != _releasedList.rend(); ++iter) {
					if ((*iter) == instance_) {
						break;
					}
				}

				if (iter != _releasedList.rend()) {
					_releasedList.erase(iter.base() - 1uL);
					return { instance_, _buffer->makeView(instance_ * stride, stride) };
				}
			}

			/**/

			_monotonicIndex = MAX(_monotonicIndex, instance_ + 1uL);

			if (liveSize() < (instance_ + 1uLL) * stride) {
				grow(static_cast<s64>((instance_ + 1uLL) * stride));
			}

			return { instance_, _buffer->makeView(instance_ * stride, stride) };
		}

		void release(u32 instanceIndex_) {
			_releasedList.emplace_back(instanceIndex_);
		}

	public:
		[[nodiscard]] uptr<SparseBufferView> getDataView(const u32 instanceIndex_) const {
			return _buffer->makeView(instanceIndex_ * stride, stride);
		}

		[[nodiscard]] nmpt<SparseBuffer> getPoolView() const {
			return _buffer.get();
		}
	};
}
