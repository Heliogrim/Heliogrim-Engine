#include "DeviceSizeQuery.hpp"

#include <Engine.Graphics/vkinc.hpp>

import Engine.Graphics;
import std;

using namespace hg::engine::render::graph;
using namespace hg;

namespace {
	// Direct on vk::Format: the engine TextureFormat has no D16S8/D24S8/S8/X8D24, so a translate round trip misses them
	[[nodiscard]] constexpr bool isDepthStencil(const vk::Format format_) noexcept {
		switch (format_) {
			case vk::Format::eD16Unorm:
			case vk::Format::eX8D24UnormPack32:
			case vk::Format::eD32Sfloat:
			case vk::Format::eS8Uint:
			case vk::Format::eD16UnormS8Uint:
			case vk::Format::eD24UnormS8Uint:
			case vk::Format::eD32SfloatS8Uint: return true;
			default: return false;
		}
	}

	// shortcut: usage is the format's supported set, not the declared accesses; upgrade when the extra usage costs memory or bandwidth.
	vk::ImageUsageFlags usageOf(
		const vk::PhysicalDevice physical_,
		const vk::Format format_,
		const vk::SampleCountFlagBits samples_,
		const bool depth_
	) {
		const auto features = physical_.getFormatProperties(format_).optimalTilingFeatures;
		const bool multisample = samples_ != vk::SampleCountFlagBits::e1;
		auto usage = vk::ImageUsageFlags {};
		if (features & vk::FormatFeatureFlagBits::eSampledImage) {
			usage |= vk::ImageUsageFlagBits::eSampled;
		}

		if ((features & vk::FormatFeatureFlagBits::eStorageImage) && (not multisample || physical_.getFeatures().
			shaderStorageImageMultisample)) {
			usage |= vk::ImageUsageFlagBits::eStorage;
		}

		if (features & vk::FormatFeatureFlagBits::eTransferSrc) {
			usage |= vk::ImageUsageFlagBits::eTransferSrc;
		}

		if (features & vk::FormatFeatureFlagBits::eTransferDst) {
			usage |= vk::ImageUsageFlagBits::eTransferDst;
		}

		if (depth_ && (features & vk::FormatFeatureFlagBits::eDepthStencilAttachment)) {
			usage |= vk::ImageUsageFlagBits::eDepthStencilAttachment;
		}

		if (not depth_ && (features & vk::FormatFeatureFlagBits::eColorAttachment)) {
			usage |= vk::ImageUsageFlagBits::eColorAttachment;
		}

		return usage;
	}

	vk::ImageCreateInfo imageInfoOf(const vk::PhysicalDevice physical_, ref<const ImageDesc> desc_, ref<const TargetExtent> target_) {
		const auto extent = resolve(desc_.extent, target_);
		const bool depth = isDepthStencil(desc_.format);
		return vk::ImageCreateInfo {
			desc_.cube ? vk::ImageCreateFlagBits::eCubeCompatible : vk::ImageCreateFlags {},
			extent.z > 1u ? vk::ImageType::e3D : vk::ImageType::e2D,
			desc_.format,
			vk::Extent3D { extent.x, extent.y, extent.z },
			desc_.mips,
			desc_.layers,
			desc_.samples,
			vk::ImageTiling::eOptimal,
			usageOf(physical_, desc_.format, desc_.samples, depth),
			vk::SharingMode::eExclusive
		};
	}

	vk::BufferCreateInfo bufferInfoOf(const u64 size_) {
		return vk::BufferCreateInfo {
			{},
			size_,
			vk::BufferUsageFlagBits::eStorageBuffer | vk::BufferUsageFlagBits::eUniformBuffer | vk::BufferUsageFlagBits::eIndirectBuffer |
			vk::BufferUsageFlagBits::eVertexBuffer | vk::BufferUsageFlagBits::eIndexBuffer | vk::BufferUsageFlagBits::eTransferSrc |
			vk::BufferUsageFlagBits::eTransferDst,
			vk::SharingMode::eExclusive
		};
	}

	u64 alignUp(const u64 value_, const u64 align_) {
		return (value_ + align_ - 1uLL) / align_ * align_;
	}
}

ViewCache::ViewCache(sptr<graphics::Device> device_, const vk::Image image_, ref<const ImageDesc> desc_, ref<const TargetExtent> target_) :
	_device(std::move(device_)),
	_image(image_),
	_format(desc_.format),
	_layers(desc_.layers),
	_mips(desc_.mips),
	_cube(desc_.cube),
	_volume(resolve(desc_.extent, target_).z > 1u) {}

ViewCache::~ViewCache() {
	for (const auto& [key, view] : _views) {
		_device->vkDevice().destroyImageView(view);
	}
	_destroyed.fetch_add(1u);
}

u32 ViewCache::destroyedCount() noexcept {
	return _destroyed.load();
}

vk::ImageView ViewCache::get(ref<const ResourceView> view_) {
	if (view_.mips.first >= _mips || view_.layers.first >= _layers) {
		throw std::invalid_argument("View starts outside the image.");
	}

	const auto layerCount = view_.layers.count == Range::remaining ? _layers - view_.layers.first : view_.layers.count;
	// whole() requests every aspect; a view may only carry the aspects the format has.
	vk::ImageAspectFlags aspect = view_.aspect;
	if (not isDepthStencil(_format)) {
		aspect &= vk::ImageAspectFlagBits::eColor;
	} else if (_format == vk::Format::eS8Uint) {
		aspect &= vk::ImageAspectFlagBits::eStencil;
	} else if (view_.aspect & vk::ImageAspectFlagBits::eColor) {
		// whole() of a depth+stencil format: depth only, so the view can be sampled
		aspect &= vk::ImageAspectFlagBits::eDepth;
	} else {
		aspect &= vk::ImageAspectFlagBits::eDepth | vk::ImageAspectFlagBits::eStencil;
	}
	if (not aspect) {
		throw std::invalid_argument("View aspect does not exist in the image format.");
	}

	// A mip subset of a cube is an array view, the plain attachment form; validation also accepts a cube-typed attachment view.
	// shortcut: no sampled cube view of a mip subset of a multi-mip cube, upgrade when a pass needs one.
	const auto wholeChain = view_.mips.first == 0u && (view_.mips.count == Range::remaining || view_.mips.count == _mips);
	const auto key = std::array<u32, 5> {
		view_.mips.first, view_.mips.count, view_.layers.first, view_.layers.count,
		static_cast<u32>(static_cast<VkImageAspectFlags>(aspect))
	};

	concurrent::SpinLock guard { _lock };
	if (const auto found = _views.find(key); found != _views.end()) {
		return found->second;
	}

	const vk::ImageViewCreateInfo info {
		{},
		_image,
		_volume ?
		vk::ImageViewType::e3D :
		(_cube && layerCount == 6uL && wholeChain ?
			vk::ImageViewType::eCube :
			layerCount == 1uL ?
			vk::ImageViewType::e2D :
			vk::ImageViewType::e2DArray),
		_format,
		vk::ComponentMapping {},
		vk::ImageSubresourceRange {
			aspect,
			view_.mips.first,
			view_.mips.count == Range::remaining ? _mips - view_.mips.first : view_.mips.count,
			view_.layers.first,
			layerCount
		}
	};
	const auto created = _device->vkDevice().createImageView(info);
	try {
		return _views.emplace(key, created).first->second;
	} catch (...) {
		_device->vkDevice().destroyImageView(created);
		throw;
	}
}

DeviceSizeQuery::DeviceSizeQuery(sptr<graphics::Device> device_, SceneCounts counts_) :
	_device(std::move(device_)),
	_counts(std::move(counts_)) {}

u64 DeviceSizeQuery::countOf(ref<const SizeRule> rule_, ref<const TargetExtent> target_) const {
	if (rule_.mode == SizeRule::Mode::eSceneCount) {
		return _counts ? _counts(rule_.countName) : 0uLL;
	}
	return static_cast<u64>(target_.extent.x) * target_.extent.y;
}

MemoryRequirement DeviceSizeQuery::of(ref<const ResourceDesc> desc_, ref<const TargetExtent> target_) {
	const auto device = _device->vkDevice();
	// Images and buffers may share a block, so both start and end sit on the granularity.
	const auto granularity = _device->vkPhysicalDevice().getProperties().limits.bufferImageGranularity;

	vk::MemoryRequirements need {};
	if (const auto* image = std::get_if<ImageDesc>(&desc_)) {
		const auto info = imageInfoOf(_device->vkPhysicalDevice(), *image, target_);
		need = device.getImageMemoryRequirements(vk::DeviceImageMemoryRequirements { &info }).memoryRequirements;
	} else if (const auto* buffer = std::get_if<BufferDesc>(&desc_)) {
		const auto info = bufferInfoOf(std::max<u64>(resolve(buffer->size, countOf(buffer->size, target_)), 1uLL));
		need = device.getBufferMemoryRequirements(vk::DeviceBufferMemoryRequirements { &info }).memoryRequirements;
	} else {
		// shortcut: sets and acceleration structures take no heap bytes yet, upgrade with the acceleration structure task.
		return MemoryRequirement { 0uLL, 1uLL, ~0u };
	}

	return MemoryRequirement {
		alignUp(need.size, granularity),
		std::max<u64>(need.alignment, granularity),
		need.memoryTypeBits
	};
}

DeviceResource DeviceSizeQuery::create(ref<const ResourceDesc> desc_, ref<const TargetExtent> target_) const {
	const auto device = _device->vkDevice();
	if (const auto* image = std::get_if<ImageDesc>(&desc_)) {
		return DeviceResource { device.createImage(imageInfoOf(_device->vkPhysicalDevice(), *image, target_)), {} };
	}
	if (const auto* buffer = std::get_if<BufferDesc>(&desc_)) {
		const auto size = std::max<u64>(resolve(buffer->size, countOf(buffer->size, target_)), 1uLL);
		return DeviceResource { {}, device.createBuffer(bufferInfoOf(size)), nullptr, size };
	}
	return {};
}

void DeviceSizeQuery::destroy(ref<DeviceResource> resource_) const {
	const auto device = _device->vkDevice();
	if (resource_.image) {
		device.destroyImage(resource_.image);
	}
	if (resource_.buffer) {
		device.destroyBuffer(resource_.buffer);
	}
	resource_ = {};
}
