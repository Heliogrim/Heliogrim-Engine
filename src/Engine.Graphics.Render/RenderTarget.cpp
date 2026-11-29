#include "RenderTarget.hpp"

#include <Engine.Common/__macro.hpp>
#include <Engine.Graphics.Render/RenderPass.hpp>
#include <Engine.Graphics/API/VkTranslate.hpp>

import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Render.Predefined;
import Engine.Graphics.Scene;
import Engine.Logging;

using namespace hg::engine::render::legacy;
using namespace hg::engine::render;
using namespace hg::engine::graphics;
using namespace hg;

/**/

[[nodiscard]] constexpr static auto next_index_from(u8 syncIdx_) noexcept {
	return 1 - syncIdx_;
}

[[nodiscard]] constexpr static auto sync_index_from(u8 syncIdx_) noexcept {
	return syncIdx_;
}

/**/

RenderTarget::RenderTarget(mref<sptr<Device>> device_, const nmpt<const render::legacy::Renderer> renderer_) :
	_device(std::move(device_)),
	_renderer(renderer_),
	_driver(nullptr),
	_driving(),
	_presentSignals(),
	_swapchainSerial(0uLL),
	_frames(0uLL),
	_sceneView(),
	_renderPasses(),
	_previousSceneView(),
	_sceneViewPending(false),
	_chainSceneViewMask(0u),
	_swapchain(nullptr),
	_surface(nullptr),
	_previousSwapchain(),
	_swapchainPending(false),
	_chainSwapChainMask(0u),
	_otfImage(),
	_otfFinish(),
	_otfCpuGpu(),
	_enforceCpuGpuSync(true),
	_onTheFlight(true),
	_syncIdx(0uL),
	_swapIdx(~0uL),
	_swapSignal(),
	_active(false) {}

RenderTarget::RenderTarget(mref<sptr<Device>> device_, mref<smr<render::FrameDriver>> driver_) :
	RenderTarget(std::move(device_), nmpt<const render::legacy::Renderer> { nullptr }) {
	_driver = std::move(driver_);
}

RenderTarget::~RenderTarget() {
	tidy();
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

bool RenderTarget::driven() const noexcept {
	return _driver != nullptr;
}

u64 RenderTarget::nextFrame() noexcept {
	return _frames.fetch_add(1uLL, std::memory_order::relaxed);
}

void RenderTarget::tidy() {

	// Graph path (or never set up) has no legacy passes to release
	const auto req { std::min<std::size_t>(_onTheFlight ? 2uL : 1uL, _renderPasses.size()) };

	// Frames this target submitted may still be on the GPU; the resources below must outlive them.
	for (const auto& renderPass : _renderPasses) {
		auto cpuGpuSync { renderPass->unsafeSync() };
		if (cpuGpuSync) {
			[[maybe_unused]] auto result { _device->vkDevice().waitForFences(1, &cpuGpuSync, VK_TRUE, UINT64_MAX) };
			::hg::assertd(result == vk::Result::eSuccess);
		}
	}
	for (const auto& fence : _otfCpuGpu) {
		if (fence) {
			[[maybe_unused]] auto result { _device->vkDevice().waitForFences(1, &fence, VK_TRUE, UINT64_MAX) };
			::hg::assertd(result == vk::Result::eSuccess);
		}
	}

	/**/

	for (u32 i = 0; i < req; ++i) {

		auto& renderPass = *_renderPasses[i];

		// Release bound Render Targets
		// renderPass.unbindTarget(<<symbol>>);
		auto storedSceneColor = renderPass.unbindTarget(makeSceneColorSymbol());
		::hg::discard(::hg::move(storedSceneColor));

		// Release bound Scene View
		//renderPass.changeSceneView(clone(sceneView_));
		renderPass.unbindSceneView();
	}

	for (auto&& renderPass : _renderPasses) {
		_renderer->free(std::move(renderPass));
	}
	_renderPasses.clear();

	/**
	 *
	 */
	for (u32 i = 0; i < _otfImage.size(); ++i) {
		_device->vkDevice().destroy(_otfImage[i]);
		_otfImage[i] = nullptr;

		//_device->vkDevice().destroy(_otfFinish[i]);
		//_otfFinish[i] = nullptr;

		_device->vkDevice().destroy(_otfCpuGpu[i]);
		_otfCpuGpu[i] = nullptr;
	}

	_otfImage.clear();
	//_otfFinish.clear();
	_otfCpuGpu.clear();
}

sptr<Device> RenderTarget::device() const noexcept {
	return _device;
}

nmpt<const Renderer> RenderTarget::getRenderer() const noexcept {
	return _renderer;
}

void RenderTarget::transitionToSceneView(
	mref<smr<const scene::SceneView>> sceneView_
) {

	assert(!_sceneViewPending);
	assert(_sceneView.get() != sceneView_.get());

	_chainSceneViewMask = 0u;
	for (u8 i = static_cast<u8>(_renderPasses.size()); i > 0u; --i) {
		_chainSceneViewMask |= (0x1u << (i - 1u));
	}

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
	u8 fullSwapChainMask = 0u;
	for (u8 i = static_cast<u8>(_renderPasses.size()); i > 0u; --i) {
		fullSwapChainMask |= (0x1u << (i - 1u));
	}

	// Refuse before transitionFn_ destroys the current swapchain, so the caller can retry once the pending one is consumed.
	if (_swapchainPending && _chainSwapChainMask != fullSwapChainMask) {
		return tl::make_unexpected(std::runtime_error("Failed to override transition state."));
	}

	/**
	 * Block render passes
	 */
	if (_enforceCpuGpuSync) {

		const auto condOtfCount = std::min<u8>(_onTheFlight ? 2u : 1u, _renderPasses.size());
		for (auto i = 0u; i < condOtfCount; ++i) {

			auto cpuGpuSync { _renderPasses[i]->unsafeSync() };
			if (cpuGpuSync) {
				auto result { _device->vkDevice().waitForFences(1, &cpuGpuSync, VK_TRUE, UINT64_MAX) };
				// Might fail when one was submitted or pipeline gets dumped/error state
				assert(result == vk::Result::eSuccess);
			}
		}
	}

	/**/

	_surface = nullptr;
	if (_driver) {
		// frames of the old swapchain may still read its images; the transition destroys them
		_device->vkDevice().waitIdle();
	}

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
		_chainSwapChainMask = fullSwapChainMask;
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

	u8 fullSwapChainMask = 0u;
	for (u8 i = static_cast<u8>(_renderPasses.size()); i > 0u; --i) {
		fullSwapChainMask |= (0x1u << (i - 1u));
	}

	if (_swapchainPending) {

		/* Check for possible forceful override of untouched transition */
		if (_chainSwapChainMask != fullSwapChainMask) {
			IM_CORE_WARN("Tried to override ongoing transition at render target.");
			return tl::make_unexpected(std::runtime_error("Failed to override transition state."));
		}

		_swapchain = std::move(nextSwapchain_);
		++_swapchainSerial;
		_surface = nullptr;

		return TransitionResult { _swapchain };
	}

	/**/

	_chainSwapChainMask = fullSwapChainMask;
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

void RenderTarget::flipRenderSync() {
	// Fast flip-flop idx
	_syncIdx = 1u - _syncIdx;
}

bool RenderTarget::ready() const noexcept {
	return _device && _swapchain && (_driver || (_renderer && not _renderPasses.empty()));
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

	if (_driver) {
		// the driver owns its per-frame state; passes and otf sync are legacy only
		return;
	}

	assert(_renderer);
	assert(_renderPasses.empty());

	/**/

	const auto otfCount = _onTheFlight ? 2u : 1u;

	if (_onTheFlight) {
		_otfImage.resize(otfCount);
		//_otfFinish.resize(req);
		_otfCpuGpu.resize(otfCount);

		const vk::SemaphoreCreateInfo sci {};
		const vk::FenceCreateInfo fci { vk::FenceCreateFlagBits::eSignaled };

		for (auto i = 0u; i < otfCount; ++i) {

			_otfImage[i] = _device->vkDevice().createSemaphore(sci);
			//_otfFinish[i] = _device->vkDevice().createSemaphore(sci);
			_otfCpuGpu[i] = _device->vkDevice().createFence(fci);

			assert(_otfImage[i]);
			//assert(_otfFinish[i]);
			assert(_otfCpuGpu[i]);
		}
	}

	/**/

	_renderPasses.reserve(otfCount);

	for (auto i = 0u; i < otfCount; ++i) {

		// TODO: Use contextual allocation
		_renderPasses.emplace_back(_renderer->allocate());
		auto& renderPass = *_renderPasses.back();

		// Store Scene View
		renderPass.changeSceneView(clone(_sceneView));

		// Store Render Targets
		// renderPass.bindTarget(<<symbol>>, <<texture>>);
		const auto bindResult = renderPass.bindTarget(makeSceneColorSymbol(), clone(_swapchain->at(i)));
		assert(bindResult);
	}

	/**/

	_sceneViewPending = false;
	_previousSceneView.reset();

	_swapchainPending = false;
	_previousSwapchain.reset();
}

void RenderTarget::transitionImmediately() {

	const auto otfCount = _onTheFlight ? 2u : 1u;

	/**
	 * Block render passes
	 */
	if (_enforceCpuGpuSync) {

		for (auto i = 0u; i < otfCount; ++i) {

			auto cpuGpuSync { _renderPasses[i]->unsafeSync() };
			if (cpuGpuSync) {
				auto result { _device->vkDevice().waitForFences(1, &cpuGpuSync, VK_TRUE, UINT64_MAX) };
				// Might fail when one was submitted or pipeline gets dumped/error state
				assert(result == vk::Result::eSuccess);
			}
		}
	}

	/**/

	for (auto i = 0u; i < otfCount; ++i) {

		auto renderPass = std::move(_renderPasses[i]);

		// Conditional Update Scene View
		if (_sceneViewPending) {
			renderPass->changeSceneView(clone(_sceneView));
		}

		// Conditional Update Render Targets
		if (_swapchainPending) {
			// renderPass.bindTarget(<<symbol>>, <<texture>>);
			const auto previous = renderPass->unbindTarget(makeSceneColorSymbol());
			const auto bindResult = renderPass->bindTarget(makeSceneColorSymbol(), clone(_swapchain->at(i)));
			assert(bindResult);
		}

		_renderPasses[i] = _renderer->reallocate(std::move(renderPass)).first;
		assert(_renderPasses[i]);
	}

	/**/

	_sceneViewPending = false;
	_previousSceneView.reset();

	_swapchainPending = false;
	_previousSwapchain.reset();
}

nmpt<RenderPass> RenderTarget::next() {
	/**
	 * Check for enforced sync behaviour
	 */
	if (_enforceCpuGpuSync) {
		auto cpuGpuSync { _renderPasses[sync_index_from(_syncIdx)]->unsafeSync() };

		if (cpuGpuSync) {
			auto result { _device->vkDevice().waitForFences(1, &cpuGpuSync, VK_TRUE, UINT64_MAX) };
			assert(result == vk::Result::eSuccess);
		}
	}

	/**
	 * Next Swapchain Image
	 */
	s64 nextSwapIdx = -1;
	smr<Texture> nextImage {};
	vk::Semaphore nextSignal {};

	const auto nextResult = _swapchain->acquireNext(nextSwapIdx, nextImage, nextSignal);

	/**
	 * Ensure swapchain complies our expectations
	 */
	if (not nextResult) {
		return nullptr;
	}

	if (!_onTheFlight) {
		/**
		 * Get Invocation / Await Last Render
		 */
		const auto& pass = _renderPasses[sync_index_from(_syncIdx)];
		if (!pass->await()) {
			IM_CORE_WARN("Failed to validate await state of render invocation.");
		}
	}

	_swapSignal = nextSignal;
	_swapIdx = static_cast<u8>(nextSwapIdx);

	/**/

	const auto nextRenderIdx = next_index_from(_syncIdx);
	auto* const renderPass = _renderPasses[nextRenderIdx].get();

	// Conditional Scene View Update
	if (_chainSceneViewMask & (1u << nextRenderIdx)) {
		renderPass->changeSceneView(clone(_sceneView));
		_chainSceneViewMask &= ~(1u << nextRenderIdx);
	}

	// Conditional Target Update
	if (_chainSwapChainMask & (1u << nextRenderIdx)) {
		// renderPass.bindTarget(<<symbol>>, <<texture>>);
		const auto previous = renderPass->unbindTarget(makeSceneColorSymbol());
		const auto bindResult = renderPass->bindTarget(makeSceneColorSymbol(), clone(_swapchain->at(nextSwapIdx)));
		assert(bindResult);
	}

	/**/

	return renderPass;
}

void RenderTarget::update() {

	const auto renderIdx = next_index_from(_syncIdx);
	auto& renderPass = _renderPasses[renderIdx];

	/**/

	if (_chainSwapChainMask & (1u << renderIdx)) {
		renderPass->clearTargetWaitSignals(makeSceneColorSymbol());
		_chainSwapChainMask &= ~(1u << renderIdx);
	}

	/**/

	if (_onTheFlight && _swapSignal) {
		renderPass->clearTargetWaitSignals(makeSceneColorSymbol());
		renderPass->addTargetWaitSignal(makeSceneColorSymbol(), _swapSignal);
	}

	if (_onTheFlight) {
		/*
		renderPass->getTargetReadySignals().clear();
		renderPass->getTargetReadySignals().push_back(_otfFinish[_syncIdx]);
		*/
	}

	auto updated = _renderer->update(std::move(renderPass));
	(*updated)();
	_renderPasses[renderIdx] = std::move(updated);

	/**/

	if (_sceneViewPending && _chainSceneViewMask == 0u) {
		_sceneViewPending = false;
		_previousSceneView.reset();
	}

	if (_swapchainPending && _chainSwapChainMask == 0u) {
		_swapchainPending = false;
		_previousSwapchain.reset();
	}
}

RenderEnqueueResult RenderTarget::finish(
	cref<Vector<vk::Semaphore>> waits_/* , cref<Vector<vk::Semaphore>> signals_ */
) {
	/**
	 * Combine Semaphores
	 */
	Vector<vk::Semaphore> waits {};
	waits.insert(waits.end(), waits_.begin(), waits_.end());

	if (_onTheFlight) {
		//waits.push_back(_otfFinish[_syncIdx]);
		const auto renderIdx = next_index_from(_syncIdx);
		_renderPasses[renderIdx]->enumerateTargetReadySignals(waits);
	}

	/*
	Vector<vk::Semaphore> signals {};
	signals.insert(signals.end(), signals_.begin(), signals_.end());
	 */

	/**
	 *
	 */
	const auto vkResult { _swapchain->presentNext(_swapIdx, waits) };
	RenderEnqueueResult result {};

	if (vkResult == vk::Result::eSuboptimalKHR || vkResult == vk::Result::eErrorOutOfDateKHR) {
		result = RenderEnqueueResult::eFailedChanged;
	} else if (vkResult != vk::Result::eSuccess) {
		result = RenderEnqueueResult::eFailed;
	}

	/**
	 *
	 */
	flipRenderSync();
	return result;
}
