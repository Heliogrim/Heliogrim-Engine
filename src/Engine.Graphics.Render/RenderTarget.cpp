#include "RenderTarget.hpp"

#include <Engine.Common/__macro.hpp>
#include <Engine.Graphics/API/VkTranslate.hpp>

import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Scene;
import Engine.Logging;

using namespace hg::engine::render;
using namespace hg::engine::graphics;
using namespace hg;

/**/

RenderTarget::RenderTarget(mref<sptr<Device>> device_, mref<smr<render::FrameDriver>> driver_) :
	_device(std::move(device_)),
	_driver(std::move(driver_)),
	_driving(),
	_presentSignals(),
	_swapchainSerial(0uLL),
	_frames(0uLL),
	_sceneView(),
	_previousSceneView(),
	_sceneViewPending(false),
	_swapchain(nullptr),
	_surface(nullptr),
	_previousSwapchain(),
	_swapchainPending(false),
	_onTheFlight(true),
	_active(false) {}

RenderTarget::~RenderTarget() {
	if (_driver) {
		try {
			_driver->release(reinterpret_cast<u64>(this));
		} catch (const std::exception& e) {
			IM_CORE_ERRORF("Failed to release the frame driver of a render target: {}", e.what());
		} catch (...) {
			IM_CORE_ERROR("Failed to release the frame driver of a render target: unknown exception");
		}
	}

	if (not _presentSignals.empty() || not _retiredSignals.empty()) {
		// a present may still wait on them
		_device->vkDevice().waitIdle();
		for (const auto semaphore : _presentSignals) {
			_device->vkDevice().destroySemaphore(semaphore);
		}
		for (const auto semaphore : _retiredSignals) {
			_device->vkDevice().destroySemaphore(semaphore);
		}
	}
}

bool RenderTarget::drive(const u64 frame_) {

	if (not _driver || not _swapchain || _driving.test_and_set(std::memory_order::acquire)) {
		return false;
	}

	try {
		auto idx = s64 { -1LL };
		auto image = smr<Texture> {};
		auto acquired = vk::Semaphore {};
		if (not _swapchain->acquireNext(idx, image, acquired)) {
			_driving.clear(std::memory_order::release);
			return false;
		}

		::hg::assertd(_swapchain->imageCount() <= (1LL << targetIdentityIndexBits));
		if (_presentSignalsSerial != _swapchainSerial) {
			_retiredSignals.append_range(_presentSignals);
			_presentSignals.clear();
			_presentSignalsSerial = _swapchainSerial;
		}

		while (std::cmp_less(_presentSignals.size(), _swapchain->imageCount())) {
			_presentSignals.push_back(_device->vkDevice().createSemaphore(vk::SemaphoreCreateInfo {}));
		}

		auto request = FrameRequest {
			.targetKey = reinterpret_cast<u64>(this),
			.extent = _swapchain->extent(),
			.frame = frame_,
			.targetImage = image->buffer().image(),
			.targetView = image->vkView(),
			.targetFormat = api::vkTranslateFormat(image->format()),
			.targetLayout = _surface ? vk::ImageLayout::ePresentSrcKHR : vk::ImageLayout::eShaderReadOnlyOptimal,
			.targetIdentity = (_swapchainSerial << targetIdentityIndexBits) | static_cast<u64>(idx),
			.sceneView = _sceneView.get(),
			.waits = {},
			.signals = { _presentSignals[static_cast<u64>(idx)] }
		};
		if (acquired) {
			request.waits.push_back(acquired);
		}
		const auto presentWaits = request.signals;

		auto rendered = false;
		try {
			rendered = _driver->frame(request);
		} catch (...) {
			// the driver consumes the request sync on every path; an unpresented image would stall a later acquire
			(void)_swapchain->presentNext(static_cast<u64>(idx), presentWaits);
			throw;
		}

		const auto presented = _swapchain->presentNext(static_cast<u64>(idx), presentWaits);

		_driving.clear(std::memory_order::release);
		// shortcut: an out-of-date or suboptimal swapchain only returns false, driven targets have no resize path yet; recreate here once the surface owner reacts
		return rendered && presented == vk::Result::eSuccess;
	} catch (...) {
		_driving.clear(std::memory_order::release);
		throw;
	}
}

u64 RenderTarget::nextFrame() noexcept {
	return _frames.fetch_add(1uLL, std::memory_order::relaxed);
}

sptr<Device> RenderTarget::device() const noexcept {
	return _device;
}

void RenderTarget::transitionToSceneView(
	mref<smr<const scene::SceneView>> sceneView_
) {

	assert(!_sceneViewPending);
	assert(_sceneView.get() != sceneView_.get());

	_sceneViewPending = true;
	_previousSceneView = clone(_sceneView);

	/**/

	_sceneView = std::move(sceneView_);
}

smr<const scene::SceneView> RenderTarget::getSceneView() const noexcept {
	return clone(_sceneView);
}

Result<TransitionResult, std::runtime_error> RenderTarget::transitionToTarget(
	ref<Surface> surface_,
	FnRef<smr<Swapchain>(mref<smr<Swapchain>> prev_)> transitionFn_
) {
	_surface = nullptr;
	// frames of the old swapchain may still read its images; the transition destroys them
	_device->vkDevice().waitIdle();

	auto nextSwapchain = transitionFn_(::hg::move(_swapchain));
	::hg::assertd(static_cast<bool>(nextSwapchain));

	const auto reqImg = _onTheFlight ? 1uL : 2uL;
	if (nextSwapchain->imageCount() < reqImg) {
		IM_CORE_WARNF(
			"Tried to use render target with unsupported swapchain. (min. Img. `{}`, provided `{}`)",
			reqImg,
			nextSwapchain->imageCount()
		);
		return tl::make_unexpected(std::runtime_error("Failed to transition with unsupported swapchain."));
	}

	/**/

	if (not _swapchainPending) {
		_swapchainPending = true;
	}

	/**/

	_swapchain = std::move(nextSwapchain);
	++_swapchainSerial;
	_surface = std::addressof(surface_);

	return TransitionResult { _swapchain };
}

Result<TransitionResult, std::runtime_error> RenderTarget::transitionToTarget(mref<smr<Swapchain>> nextSwapchain_) {

	::hg::assertd(static_cast<bool>(nextSwapchain_) && _swapchain != nextSwapchain_);

	const auto reqImg = _onTheFlight ? 1uL : 2uL;
	if (nextSwapchain_->imageCount() < reqImg) {
		IM_CORE_WARNF(
			"Tried to use render target with unsupported swapchain. (min. Img. `{}`, provided `{}`)",
			reqImg,
			nextSwapchain_->imageCount()
		);
		return tl::make_unexpected(std::runtime_error("Failed to transition with unsupported swapchain."));
	}

	/**/

	if (_swapchainPending) {
		_swapchain = std::move(nextSwapchain_);
		++_swapchainSerial;
		_surface = nullptr;

		return TransitionResult { _swapchain };
	}

	/**/

	_swapchainPending = true;
	_previousSwapchain = clone(_swapchain);

	/**/

	_swapchain = std::move(nextSwapchain_);
	++_swapchainSerial;
	_surface = nullptr;

	return TransitionResult { _swapchain };
}

smr<Swapchain> RenderTarget::getSwapChain() const noexcept {
	return clone(_swapchain);
}

u8 RenderTarget::supportedFramesAhead() const noexcept {
	if (_onTheFlight) {
		// Use 2 Sync Sets -> (1 Current + 1 Ahead) | (1 Previous + 1 Current)
		return 1u;
	}

	return 0u;
}

bool RenderTarget::ready() const noexcept {
	return _device && _swapchain && _driver;
}

bool RenderTarget::active() const noexcept {
	return _active.load(std::memory_order_relaxed);
}

bool RenderTarget::setActive(const bool active_) {
	return _active.exchange(active_, std::memory_order_relaxed) != active_;
}

void RenderTarget::setup() {

	assert(_device);
	assert(_sceneView);
	assert(_swapchain);

	// the driver owns its per-frame state
}
