#pragma once

#include <stdlib.h>
#include <string.h>
#include <Engine.Common/__macro.hpp>

#include "../vkinc.hpp"
#include "../Buffer/BufferRegion.hpp"
#include "../Buffer/SparseBuffer.hpp"
#include "../Command/CommandQueue.hpp"
#include "../Memory/GlobalPooledAllocator.hpp"
#include "../Memory/VirtualMemory.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Async;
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
				MemoryProperty::eDeviceLocal,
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

			withLock(
				_lock,
				[&] {
					_mirror.assign(liveSize(), _::byte {});
					_dirtyBits.assign(wordCount(), 0uLL);
#if defined(_DEBUG) && not defined(NDEBUG)
					_heldBits.assign(wordCount(), 0uLL);
#endif
				}
			);
		}

		void destroy() {

			if (not _buffer) {
				return;
			}

			auto old = withLock(
				_lock,
				[&] {
					_mirror.clear();
					_dirtyBits.clear();
#if defined(_DEBUG) && not defined(NDEBUG)
					_heldBits.clear();
#endif
					_liveCount = 0uL;
					return std::exchange(_buffer, nullptr);
				}
			);
			_monotonicIndex = 0uL;
			_releasedList.clear();

			// An in-flight frame may still read the buffer; the retire queue frees it once that frame completed.
			_device->graphicsQueue()->retire()->defer([old = std::move(old)]() mutable { old.reset(); });
		}

	private:
		sptr<Device> _device;
		nmpt<memory::GlobalPooledAllocator> _allocator;

	private:
		uptr<SparseBuffer> _buffer;

		u32 _monotonicIndex;
		Vector<u32> _releasedList;

		// Guards the mirror, the dirty bits and the live count (and the debug-only held bits); write() is any-thread.
		mutable concurrent::SpinMutex _lock {};
		Vector<_::byte> _mirror;
		// One bit per instance slot of the mirror.
		Vector<u64> _dirtyBits;
#if defined(_DEBUG) && not defined(NDEBUG)
		// One bit per instance slot of the mirror; set while the slot is acquired.
		Vector<u64> _heldBits;
#endif
		u32 _liveCount = 0uL;

	private:
		[[nodiscard]] u64 wordCount() const {
			return (_mirror.size() / stride + 63uLL) / 64uLL;
		}

		void markDirty(const u64 firstInstance_, const u64 count_) {
			// Caller holds _lock.
			for (auto instance = firstInstance_; instance < firstInstance_ + count_; ++instance) {
				_dirtyBits[instance / 64uLL] |= 1uLL << (instance % 64uLL);
			}
		}

#if defined(_DEBUG) && not defined(NDEBUG)
		void markHeld(const u32 instance_) {
			withLock(
				_lock,
				[&] {
					auto& held = _heldBits[instance_ / 64uLL];
					const auto bit = 1uLL << (instance_ % 64uLL);
					if ((held & bit) != 0uLL) {
						::hg::panic("SparseInstancePooled::acquire of a slot that is already held: instance " + std::to_string(instance_));
					}

					held |= bit;
				}
			);
		}
#else
		void markHeld(const u32) {}
#endif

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
				MemoryProperty::eDeviceLocal,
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

			buffer->stamp();

			// Swap under the lock, so takeUploads() sees a buffer together with the ranges that target it.
			auto old = withLock(
				_lock,
				[&] {
					auto prev = std::exchange(_buffer, std::move(buffer));
					_mirror.resize(liveSize(), _::byte {});
					_dirtyBits.resize(wordCount(), 0uLL);
#if defined(_DEBUG) && not defined(NDEBUG)
					_heldBits.resize(wordCount(), 0uLL);
#endif
					markDirty(0uLL, _mirror.size() / stride);
					return prev;
				}
			);

			// An in-flight frame may still read the old buffer; the retire queue frees it once that frame completed.
			_device->graphicsQueue()->retire()->defer([old = std::move(old)]() mutable { old.reset(); });
		}

	public:
		struct AcquireResult {
			u32 instanceIndex;
		};

		[[nodiscard]] AcquireResult acquire() {

			if (not _releasedList.empty()) {

				const auto index = _releasedList.back();
				_releasedList.pop_back();
				markHeld(index);

				return { index };
			}

			/**/

			auto index = _monotonicIndex++;

			if (liveSize() < (index + 1uLL) * stride) {
				grow(-1LL);
			}

			markHeld(index);
			return { index };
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
					markHeld(instance_);
					return { instance_ };
				}
			}

			/**/

			_monotonicIndex = MAX(_monotonicIndex, instance_ + 1uL);

			if (liveSize() < (instance_ + 1uLL) * stride) {
				grow(static_cast<s64>((instance_ + 1uLL) * stride));
			}

			markHeld(instance_);
			return { instance_ };
		}

		/**
		 * A released slot reads as zero on the next take, so readers past the release see no data.
		 */
		void release(u32 instanceIndex_) {
			const auto destroyed = withLock(
				_lock,
				[&] {
					// destroy() cleared the mirror; a stale index must not reach the fresh free list
					if (_mirror.empty()) {
						return true;
					}

					const auto offset = static_cast<u64>(instanceIndex_) * stride;
					if (offset + stride > _mirror.size()) {
						::hg::panic(
							"SparseInstancePooled::release out of range: instance " + std::to_string(instanceIndex_) + ", stride " +
							std::to_string(stride) +
							", mirror " + std::to_string(_mirror.size()) + " bytes"
						);
					}

#if defined(_DEBUG) && not defined(NDEBUG)
					auto& held = _heldBits[instanceIndex_ / 64uLL];
					const auto bit = 1uLL << (instanceIndex_ % 64uLL);
					if ((held & bit) == 0uLL) {
						::hg::panic("SparseInstancePooled::release of a slot that is not held: instance " + std::to_string(instanceIndex_));
					}

					held &= ~bit;
#endif
					std::memset(_mirror.data() + offset, 0, stride);
					markDirty(instanceIndex_, 1uLL);
					return false;
				}
			);

			if (destroyed) {
				return;
			}

			_releasedList.emplace_back(instanceIndex_);
		}

	public:
		/** Any thread. */
		void write(const u32 instance_, ref<const ValueType_> value_) {
			concurrent::SpinLock guard { _lock };

			const auto offset = static_cast<u64>(instance_) * stride;
			if (offset + stride > _mirror.size()) {
				::hg::panic(
					"SparseInstancePooled::write out of range: instance " + std::to_string(instance_) + ", stride " +
					std::to_string(stride) +
					", mirror " + std::to_string(_mirror.size()) + " bytes"
				);
			}

			std::memcpy(_mirror.data() + offset, std::addressof(value_), stride);
			markDirty(instance_, 1uLL);
			// grow-only: a release does not lower it
			_liveCount = std::max(_liveCount, static_cast<u32>(instance_ + 1uL));
		}

		struct InstanceUploads {
			Vector<BufferRegion> regions;
			Vector<_::byte> bytes;
			// The buffer the regions were taken for; a later grow() makes it stale.
			vk::Buffer target {};
			u64 generation = 0uLL;
			// The target's size when taken, so the import and the ranges cannot disagree after a grow.
			u64 targetSize = 0uLL;
			// One past the highest instance written so far, taken with the bytes so a slot is never counted before its data.
			u32 liveCount = 0uL;
		};

		[[nodiscard]] InstanceUploads takeUploads() {
			concurrent::SpinLock guard { _lock };

			auto out = InstanceUploads {
				{},
				{},
				_buffer ? _buffer->vkBuffer() : vk::Buffer {},
				_buffer ? _buffer->generation() : 0uLL,
				_buffer ? liveSize() : 0uLL,
				_liveCount
			};

			/**/

			auto runStart = 0uLL;
			auto runLength = 0uLL;
			const auto flush = [&] {
				if (runLength > 0uLL) {
					out.regions.push_back(BufferRegion { runStart * stride, runLength * stride });
					runLength = 0uLL;
				}
			};

			for (u64 wordIdx = 0uLL; wordIdx < _dirtyBits.size(); ++wordIdx) {
				const auto word = _dirtyBits[wordIdx];
				if (word == 0uLL) {
					flush();
					continue;
				}

				for (u64 bit = 0uLL; bit < 64uLL; ++bit) {
					if (not ((word >> bit) & 1uLL)) {
						flush();
						continue;
					}

					if (runLength == 0uLL) {
						runStart = wordIdx * 64uLL + bit;
					}
					++runLength;
				}
			}

			flush();

			std::ranges::fill(_dirtyBits, 0uLL);

			/**/

			for (const auto& region : out.regions) {
				out.bytes.insert(
					out.bytes.end(),
					_mirror.begin() + region.dstOffset,
					_mirror.begin() + region.dstOffset + region.size
				);
			}

			return out;
		}

		/** Bytes come from the mirror on the next take, so a newer write wins. */
		void requeue(mref<InstanceUploads> uploads_) {
			concurrent::SpinLock guard { _lock };
			for (const auto& region : uploads_.regions) {
				markDirty(region.dstOffset / stride, region.size / stride);
			}
		}

		/** The returned view is invalid after the next grow(); hold an index, not a view. */
		[[nodiscard]] nmpt<SparseBuffer> getPoolView() const {
			return _buffer.get();
		}
	};
}
