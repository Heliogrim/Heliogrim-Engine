#include "CommandQueue.hpp"

#include "CommandBatch.hpp"
#include "CommandBuffer.hpp"
#include "CommandPool.hpp"
#include "../vkinc.hpp"
#include "../Device/Device.hpp"

using namespace hg::engine::graphics;
using namespace hg;

CommandQueue::CommandQueue(cref<sptr<Device>> device_, const uint32_t idx_, const uint32_t familyIdx_) :
	_device(device_),
	_idx(idx_),
	_familyIdx(familyIdx_),
	_pool(nullptr) {}

void CommandQueue::setup() {
	assert(!_vkQueue);

	vk::Queue queue {};
	_device->vkDevice().getQueue(_familyIdx, _idx, &queue);
	_vkQueue = queue;
	assert(_vkQueue);

	_pool = new CommandPool(this);
	_pool->setup();
}

void CommandQueue::destroy() {
	if (_pool) {
		_pool->destroy();

		delete _pool;
		_pool = nullptr;
	}

	_vkQueue = nullptr;
}

CommandQueue::operator bool() const {
	return _idx != ~0 && _familyIdx != ~0;
}

void CommandQueue::submit(const CommandBatch& batch_, VkFence fence_) {

	Vector<vk::CommandBuffer> buffers {};
	buffers.resize(batch_.buffers().size());

	for (u32 idx = 0; idx < batch_.buffers().size(); ++idx) {
		buffers[idx] = batch_.buffers()[idx].vkCommandBuffer();
	}

	vk::SubmitInfo info {
		static_cast<u32>(batch_.barriers().size()),
		batch_.barriers().data(),
		batch_.barrierStages().data(),
		static_cast<u32>(buffers.size()),
		buffers.data(),
		static_cast<u32>(batch_.signals().size()),
		batch_.signals().data()
	};

	auto guard = concurrent::SpinLock { _submitMutex };
	[[maybe_unused]] auto res = vkQueue().submit(1, &info, fence_);
}

void CommandQueue::submitWait(const CommandBuffer& buffer_) {

	vk::Fence fence = _device->vkDevice().createFence({});

	vk::SubmitInfo info {
		0,
		nullptr,
		nullptr,
		1,
		&buffer_.vkCommandBuffer(),
		0,
		nullptr
	};

	{
		auto guard = concurrent::SpinLock { _submitMutex };
		[[maybe_unused]] auto submitResult = vkQueue().submit(1, &info, fence);
	}
	[[maybe_unused]] auto waitResult = _device->vkDevice().waitForFences(1, &fence, true, UINT64_MAX);
	_device->vkDevice().destroyFence(fence);
}

cref<sptr<Device>> CommandQueue::device() const noexcept {
	return _device;
}

ref<concurrent::SpinMutex> CommandQueue::submitMutex() noexcept {
	return _submitMutex;
}

u32 CommandQueue::familyIdx() const noexcept {
	return _familyIdx;
}

vk::Queue CommandQueue::vkQueue() const noexcept {
	return _vkQueue;
}

ptr<CommandPool> CommandQueue::pool() const noexcept {
	return _pool;
}
