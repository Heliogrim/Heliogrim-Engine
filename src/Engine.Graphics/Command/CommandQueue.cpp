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

	// Ruled: only the graphics queue gets a timeline; compute and transfer none.
	if (this == _device->graphicsQueue()) {
		_timeline = make_uptr<driver::vk::VkTimeline>(_device->vkDevice());
	}
}

void CommandQueue::destroy() {
	// Device idle by contract: close first so a racing defer runs at once, then run everything.
	// A throwing item must not skip the shutdown below; the first exception is rethrown at the end.
	std::exception_ptr err {};
	try {
		_retire->close();
		_retire->drain();
	} catch (...) {
		err = std::current_exception();
	}

	if (_timeline) {
		_timeline->shutdown();
		_timeline.reset();
	}

	if (_pool) {
		_pool->destroy();

		delete _pool;
		_pool = nullptr;
	}

	_vkQueue = nullptr;

	if (err) {
		std::rethrow_exception(err);
	}
}

ref<driver::vk::VkTimeline> CommandQueue::timeline() noexcept {
	::hg::assertrt(_timeline != nullptr);
	return *_timeline;
}

sptr<RetireQueue> CommandQueue::retire() const noexcept {
	return _retire;
}

void CommandQueue::extract() {
	// Only the graphics queue is extracted (Q-8).
	::hg::assertrt(_timeline != nullptr);
	_retire->publishAll();
	_retire->extract([&]() { return _timeline->reserved(); }, _timeline->completed());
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
