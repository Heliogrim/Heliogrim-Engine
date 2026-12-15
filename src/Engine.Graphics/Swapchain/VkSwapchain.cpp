#include "VkSwapchain.hpp"

#include "../Command/CommandBuffer.hpp"
#include "../Command/CommandPool.hpp"
#include "../Command/CommandQueue.hpp"
#include "../Texture/TextureFactory.hpp"

import Engine.Asserts;
import Engine.Common;

using namespace hg::engine::graphics;
using namespace hg;

VkSwapchain::VkSwapchain() :
	Swapchain(),
	_rQueue(3uL),
	_pQueue(3uL),
	_desiredImages(2uL) {}

VkSwapchain::~VkSwapchain() {
	destroy();
}

void VkSwapchain::setup(cref<sptr<Device>> device_) {
	/**/
	Swapchain::setup(device_);

	/**/
	assert(_device);

	assert(_extent.x > 0uL && _extent.y > 0uL);
	assert(_format != TextureFormat::eUndefined);
	::hg::assertrt(_desiredImages > 0uL && _desiredImages <= 2uL);

	/**/
	auto* factory { TextureFactory::get() };

	const bool isDepth { isDepthFormat(_format) };
	const bool isStencil { isStencilFormat(_format) };

	vk::ImageAspectFlags iaf {};
	vk::ImageUsageFlags iuf {
		vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eTransferSrc
	};

	if (isDepth && not isStencil) {
		iaf |= vk::ImageAspectFlagBits::eDepth;
		iuf |= vk::ImageUsageFlagBits::eDepthStencilAttachment;

	} else if (not isDepth && isStencil) {
		iaf |= vk::ImageAspectFlagBits::eStencil;
		iuf |= vk::ImageUsageFlagBits::eDepthStencilAttachment;

	} else if (isDepth && isStencil) {
		iaf |= vk::ImageAspectFlagBits::eDepth;
		iaf |= vk::ImageAspectFlagBits::eStencil;
		iuf |= vk::ImageUsageFlagBits::eDepthStencilAttachment;

	} else {
		iaf |= vk::ImageAspectFlagBits::eColor;
		/* transfer-dst: graph v2 clears and blits colour targets */
		iuf |= vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eTransferDst;
	}

	const TextureBuildPayload payload {
		math::uivec3 { _extent.x, _extent.y, 1 },
		_format,
		1uL,
		// TODO: Check whether we want isolated images or texture array
		TextureType::e2d,
		iaf,
		iuf,
		vk::MemoryPropertyFlagBits::eDeviceLocal,
		vk::SharingMode::eExclusive
	};

	_images.resize(_desiredImages);
	for (u32 i { 0uL }; i < _desiredImages; ++i) {

		/**/
		auto instance { factory->build(payload) };
		factory->buildView(instance);

		/**/
		_images[i].image = make_smr<Texture>(std::move(instance));

		/**/
		assert(_images[i].image);
		assert(_images[i].image->vkView());
		assert(_images[i].image->buffer().image());

		/**/
		::hg::assertrt(_rQueue.try_push(i));
	}

	/* consumers import the images resting in eShaderReadOnlyOptimal, so fresh images must start there */
	auto barriers = Vector<vk::ImageMemoryBarrier> {};
	for (auto& entry : _images) {
		barriers.push_back(
			vk::ImageMemoryBarrier {
				vk::AccessFlags {},
				vk::AccessFlagBits::eShaderRead,
				vk::ImageLayout::eUndefined,
				vk::ImageLayout::eShaderReadOnlyOptimal,
				VK_QUEUE_FAMILY_IGNORED,
				VK_QUEUE_FAMILY_IGNORED,
				entry.image->buffer().image(),
				vk::ImageSubresourceRange { iaf, 0uL, entry.image->mipLevels(), 0uL, entry.image->layer() }
			}
		);
	}

	const auto pool = _device->graphicsQueue()->pool();
	const auto lock = std::scoped_lock { pool->lck() };
	auto cmd = pool->make();
	cmd.begin();
	cmd.vkCommandBuffer().pipelineBarrier(
		vk::PipelineStageFlagBits::eTopOfPipe,
		vk::PipelineStageFlagBits::eAllCommands,
		vk::DependencyFlags {},
		0,
		nullptr,
		0,
		nullptr,
		static_cast<u32>(barriers.size()),
		barriers.data()
	);
	cmd.end();
	cmd.submitWait();
	cmd.release();

	// Recorded only once the transition ran, so a throwing submit leaves the tracked layout true.
	for (auto& entry : _images) {
		entry.image->buffer()._vkLayout = vk::ImageLayout::eShaderReadOnlyOptimal;
	}
}

void VkSwapchain::destroy() {

	/**
	 *
	 */
	for (auto& entry : _images) {

		/**/
		entry.image->destroy();

		/**/
		if (entry.readySignal) {
			_device->vkDevice().destroySemaphore(entry.readySignal);
			entry.readySignal = VK_NULL_HANDLE;
		}
	}

	_images.clear();

	/**/
	u64 tmp {};
	while (_rQueue.try_pop(tmp)) {}
	while (_pQueue.try_pop(tmp)) {}
}

bool VkSwapchain::acquireNext(ref<s64> idx_, ref<smr<Texture>> image_, ref<vk::Semaphore> signal_) {

	u64 ridx { ~0uLL };
	if (!_rQueue.try_pop(ridx)) {
		return false;
	}

	/**
	 *
	 */
	_images[ridx].presentWaits.clear();

	/**
	 * Resolve
	 */
	idx_ = ridx;
	image_ = clone(_images[ridx].image);
	signal_ = (_images[ridx].readySignal) ? _images[ridx].readySignal : VK_NULL_HANDLE;

	return true;
}

vk::Result VkSwapchain::presentNext(u64 idx_) {

	ref<SwapchainImage> image { _images[idx_] };

	u64 tmp { idx_ };
	if (!_pQueue.try_push(std::move(tmp))) {
		return vk::Result::eErrorUnknown;
	}

	return vk::Result::eSuccess;
}

vk::Result VkSwapchain::presentNext(u64 idx_, cref<Vector<vk::Semaphore>> waits_) {

	ref<SwapchainImage> image { _images[idx_] };

	/**/

	image.presentWaits.insert(
		image.presentWaits.begin(),
		waits_.begin(),
		waits_.end()
	);

	/**/

	u64 tmp { idx_ };
	if (!_pQueue.try_push(std::move(tmp))) {
		return vk::Result::eErrorUnknown;
	}

	return vk::Result::eSuccess;
}

bool VkSwapchain::consumeNext(
	ref<smr<Texture>> image_,
	ref<vk::Semaphore> signal_,
	ref<Vector<vk::Semaphore>> waits_
) {

	u64 pidx { ~0uLL };
	if (!_pQueue.try_pop(pidx)) {
		return false;
	}

	/**
	 * Ensure signal
	 */
	if (not _images[pidx].readySignal) {
		_images[pidx].readySignal = nextSignal();
	}

	/**
	 * Resolve
	 */
	image_ = clone(_images[pidx].image);
	signal_ = _images[pidx].readySignal;
	waits_ = _images[pidx].presentWaits;

	/**
	 * Rebind
	 */
	// setup pushes at most capacity - 1 = 2 indices, so at most two circulate and the one just popped from _pQueue always fits
	const bool rebound = _rQueue.try_push(u64 { pidx });
	::hg::assertrt(rebound);

	return true;
}

void VkSwapchain::setExtent(cref<math::uivec2> extent_) {
	_extent = extent_;
}

void VkSwapchain::setFormat(TextureFormat format_) {
	_format = format_;
}

s64 VkSwapchain::imageCount() const noexcept {
	return _images.size();
}

void VkSwapchain::setDesiredImages(const u32 desired_) {
	::hg::assertrt(desired_ > 0uL && desired_ <= 2uL);
	_desiredImages = desired_;
}

vk::Semaphore VkSwapchain::nextSignal() {
	const vk::SemaphoreCreateInfo info {};
	const auto signal { _device->vkDevice().createSemaphore(info) };
	return signal;
}
