#include "BindlessSet.hpp"

#include "../vkinc.hpp"
#include "../Command/CommandBuffer.hpp"
#include "../Command/CommandPool.hpp"
#include "../Command/CommandQueue.hpp"
#include "../Device/Device.hpp"
#include "../Memory/AllocationResult.hpp"
#include "../Memory/GlobalPooledAllocator.hpp"

import Engine.Asserts;
import Engine.Async;
import Engine.Common;
import std;

using namespace hg::engine::graphics;
using namespace hg;

namespace {
	[[nodiscard]] StringView nameOf(const BindlessClass cls_) noexcept;

	// Update-after-bind limits count every set of a pipeline layout, so a clamped set 0 must leave room for sets 1 and up.
	constexpr u32 reservedSampledImages = 1024uL;
	constexpr u32 reservedSamplers = 16uL;

	// CommandPool does not destroy itself, so a throw would leak it
	struct PoolGuard {
		ref<hg::engine::graphics::CommandPool> pool;

		~PoolGuard() {
			pool.destroy();
		}
	};
}

u32 BindlessCapacity::boundOf(const BindlessClass cls_) const noexcept {
	if (cls_ == BindlessClass::eTexture2D) {
		return texture2D;

	} else if (cls_ == BindlessClass::eTexture2DArray) {
		return texture2DArray;

	} else if (cls_ == BindlessClass::eTextureCube) {
		return textureCube;

	} else if (cls_ == BindlessClass::eTexture3D) {
		return texture3D;

	} else if (cls_ == BindlessClass::eSampler) {
		return samplers;

	} else {
		std::unreachable();
	}
}

Result<BindlessCapacity, String> engine::graphics::clampBindless(
	ref<const BindlessCapacity> wanted_,
	ref<const vk::PhysicalDeviceVulkan12Properties> props_
) noexcept {

	const auto less = [](const u32 value_, const u32 taken_) {
		return value_ - std::min(value_, taken_);
	};

	const auto samplerLimit = std::min(
		props_.maxPerStageDescriptorUpdateAfterBindSamplers,
		props_.maxDescriptorSetUpdateAfterBindSamplers
	);

	/**/

	const auto resources = props_.maxPerStageUpdateAfterBindResources;
	const auto budgetWith = [&](const u32 samplerReserve_) {
		const auto samplers = std::min(wanted_.samplers, less(samplerLimit, samplerReserve_));
		const std::array<std::pair<u32, StringView>, 3> limits {
			{
				{ props_.maxPerStageDescriptorUpdateAfterBindSampledImages, "maxPerStageDescriptorUpdateAfterBindSampledImages" },
				{ props_.maxDescriptorSetUpdateAfterBindSampledImages, "maxDescriptorSetUpdateAfterBindSampledImages" },
				{ less(resources, samplers + samplerReserve_), "maxPerStageUpdateAfterBindResources (less the samplers)" }
			}
		};

		return std::pair { samplers, *std::ranges::min_element(limits, {}, &std::pair<u32, StringView>::first) };
	};

	const auto others = u64 { wanted_.texture2DArray } + wanted_.textureCube + wanted_.texture3D;
	auto [samplers, images] = budgetWith(0uL);
	auto imageReserve = u32 { 0uL };
	if (samplers < wanted_.samplers or others + wanted_.texture2D > images.first) {
		std::tie(samplers, images) = budgetWith(reservedSamplers);
		imageReserve = reservedSampledImages;
	}

	const auto [limit, name] = images;
	const auto budget = less(limit, imageReserve);
	if (samplers == 0uL) {
		const auto samplerName = props_.maxDescriptorSetUpdateAfterBindSamplers < props_.maxPerStageDescriptorUpdateAfterBindSamplers ?
			"maxDescriptorSetUpdateAfterBindSamplers" :
			"maxPerStageDescriptorUpdateAfterBindSamplers";
		return Unexpected<String> {
			std::format(
				"the GPU limit {} = {} leaves no bindless sampler slot after the {}-sampler reserve",
				samplerName,
				samplerLimit,
				reservedSamplers
			)
		};
	}

	auto result = wanted_;
	result.samplers = samplers;
	if (others + wanted_.texture2D <= budget) {
		return Expected<BindlessCapacity> { result };
	}

	if (others >= budget) {
		return Unexpected<String> {
			std::format(
				"the GPU limit {} = {}, less the {}-image reserve, leaves no bindless slot for 2D textures",
				name,
				limit,
				imageReserve
			)
		};
	}

	result.texture2D = static_cast<u32>(budget - others);
	return Expected<BindlessCapacity> { result };
}

BindlessSet::BindlessSet(ref<Device> device_, ref<const BindlessCapacity> wanted_) :
	_device(&device_) {

	const auto props = device_.vkPhysicalDevice().getProperties2<
		vk::PhysicalDeviceProperties2, vk::PhysicalDeviceVulkan12Properties>();
	const auto clamped = clampBindless(wanted_, props.get<vk::PhysicalDeviceVulkan12Properties>());
	if (not clamped.has_value()) {
		::hg::panic(std::format("BindlessSet: {}", clamped.error()));
	}

	_bounds = clamped.value();

	try {
		createSet();
		createFallbacks();
	} catch (...) {
		destroyResources();
		throw;
	}
}

BindlessSet::~BindlessSet() {
	destroyResources();
}

u32 BindlessSet::add(const BindlessClass cls_, const VkImageView view_) {

	::hg::assertrt(cls_ != BindlessClass::eSampler);
	return withLock(
		_mtx,
		[&] {
			const auto slot = acquire(cls_);
			write(cls_, slot, view_, nullptr);
			return slot;
		}
	);
}

u32 BindlessSet::add(const VkSampler sampler_) {
	return withLock(
		_mtx,
		[&] {
			const auto slot = acquire(BindlessClass::eSampler);
			write(BindlessClass::eSampler, slot, nullptr, sampler_);
			return slot;
		}
	);
}

void BindlessSet::free(const BindlessClass cls_, const u32 slot_, const RetireTag tag_, const VkImageView ownedView_) {
	withLock(
		_mtx,
		[&] {
			const auto idx = std::to_underlying(cls_);
			::hg::assertrt(slot_ < _highWater[idx]);

			// a second free would hand one slot to two adds
			if (std::ranges::contains(_free[idx], slot_)) {
				::hg::panic(std::format("BindlessSet: {} slot {} is already recycled", nameOf(cls_), slot_));
			}

			if (std::ranges::any_of(_pending, [&](ref<const Pending> entry_) { return entry_.cls == cls_ && entry_.slot == slot_; })) {
				::hg::panic(std::format("BindlessSet: {} slot {} is still pending", nameOf(cls_), slot_));
			}

			_pending.push_back(Pending { cls_, slot_, tag_, ownedView_ });
		}
	);
}

u32 BindlessSet::collect() {
	return withLock(
		_mtx,
		[&] {
			const auto collected = std::erase_if(
				_pending,
				[this](ref<const Pending> entry_) {
					if (entry_.tag.timeline->completed() < entry_.tag.value) {
						return false;
					}

					const auto isSampler = entry_.cls == BindlessClass::eSampler;
					write(
						entry_.cls,
						entry_.slot,
						isSampler ? nullptr : _fallbacks[std::to_underlying(entry_.cls)].view,
						isSampler ? _fallbackSampler : nullptr
					);

					if (entry_.ownedView) {
						_device->vkDevice().destroyImageView(entry_.ownedView);
					}
					_free[std::to_underlying(entry_.cls)].push_back(entry_.slot);

					return true;
				}
			);

			return static_cast<u32>(collected);
		}
	);
}

VkDescriptorSetLayout BindlessSet::layout() const noexcept {
	return _layout;
}

VkDescriptorSet BindlessSet::set() const noexcept {
	return _set;
}

ref<const BindlessCapacity> BindlessSet::bounds() const noexcept {
	return _bounds;
}

void BindlessSet::createSet() {

	const auto device = _device->vkDevice();

	std::array<vk::DescriptorSetLayoutBinding, classCount> bindings {};
	std::array<vk::DescriptorBindingFlags, classCount> flags {};
	std::array<vk::DescriptorPoolSize, classCount> sizes {};

	for (u32 i = 0uL; i < classCount; ++i) {
		const auto cls = static_cast<BindlessClass>(i);
		const auto type = cls == BindlessClass::eSampler ? vk::DescriptorType::eSampler : vk::DescriptorType::eSampledImage;
		bindings[i] = vk::DescriptorSetLayoutBinding { i, type, _bounds.boundOf(cls), vk::ShaderStageFlagBits::eAll };
		flags[i] = vk::DescriptorBindingFlagBits::ePartiallyBound |
			vk::DescriptorBindingFlagBits::eUpdateAfterBind |
			vk::DescriptorBindingFlagBits::eUpdateUnusedWhilePending;
		sizes[i] = vk::DescriptorPoolSize { type, _bounds.boundOf(cls) };
	}

	const auto flagsInfo = vk::DescriptorSetLayoutBindingFlagsCreateInfo { classCount, flags.data() };
	const auto layout = device.createDescriptorSetLayout(
		vk::DescriptorSetLayoutCreateInfo {
			vk::DescriptorSetLayoutCreateFlagBits::eUpdateAfterBindPool, classCount, bindings.data(), &flagsInfo
		}
	);
	_layout = layout;

	const auto pool = device.createDescriptorPool(
		vk::DescriptorPoolCreateInfo { vk::DescriptorPoolCreateFlagBits::eUpdateAfterBind, 1uL, classCount, sizes.data() }
	);
	_pool = pool;
	_set = device.allocateDescriptorSets(vk::DescriptorSetAllocateInfo { pool, 1uL, &layout }).front();
}

void BindlessSet::createFallbacks() {

	const auto device = _device->vkDevice();
	const auto owner = _device->shared_from_this();
	const auto format = vk::Format::eR8G8B8A8Unorm;

	auto pool = CommandPool { _device->graphicsQueue() };
	PoolGuard poolGuard { pool };
	pool.setup();
	auto cmd = pool.make();
	cmd.begin();

	for (u32 i = 0uL; i < textureClassCount; ++i) {

		const auto cls = static_cast<BindlessClass>(i);
		const auto cube = cls == BindlessClass::eTextureCube;
		const auto layers = cube ? 6uL : 1uL;
		auto& fallback = _fallbacks[i];

		const auto image = device.createImage(
			vk::ImageCreateInfo {
				cube ? vk::ImageCreateFlagBits::eCubeCompatible : vk::ImageCreateFlags {},
				cls == BindlessClass::eTexture3D ? vk::ImageType::e3D : vk::ImageType::e2D,
				format,
				vk::Extent3D { 1uL, 1uL, 1uL },
				1uL,
				layers,
				vk::SampleCountFlagBits::e1,
				vk::ImageTiling::eOptimal,
				vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eTransferDst
			}
		);
		fallback.image = image;

		const auto allocated = memory::allocate(
			*_device->allocator(), owner, image, MemoryProperty::eDeviceLocal, fallback.memory
		);
		if (allocated != memory::AllocationResult::eSuccess) {
			::hg::panic("BindlessSet: no device memory for a fallback image.");
		}

		device.bindImageMemory(image, fallback.memory->vkMemory, fallback.memory->offset);

		const auto range = vk::ImageSubresourceRange { vk::ImageAspectFlagBits::eColor, 0uL, 1uL, 0uL, layers };
		const auto transition = [&](
			const vk::ImageLayout from_,
			const vk::ImageLayout to_,
			const vk::AccessFlags2 srcAccess_,
			const vk::AccessFlags2 dstAccess_
		) {
			const auto barrier = vk::ImageMemoryBarrier2 {
				vk::PipelineStageFlagBits2::eAllCommands, srcAccess_, vk::PipelineStageFlagBits2::eAllCommands, dstAccess_,
				from_, to_, vk::QueueFamilyIgnored, vk::QueueFamilyIgnored, image, range
			};
			cmd.vkCommandBuffer().pipelineBarrier2(vk::DependencyInfo { {}, 0uL, nullptr, 0uL, nullptr, 1uL, &barrier });
		};

		transition(vk::ImageLayout::eUndefined, vk::ImageLayout::eTransferDstOptimal, {}, vk::AccessFlagBits2::eTransferWrite);
		const auto zero = vk::ClearColorValue {};
		cmd.vkCommandBuffer().clearColorImage(image, vk::ImageLayout::eTransferDstOptimal, &zero, 1uL, &range);
		transition(
			vk::ImageLayout::eTransferDstOptimal,
			vk::ImageLayout::eShaderReadOnlyOptimal,
			vk::AccessFlagBits2::eTransferWrite,
			vk::AccessFlagBits2::eShaderRead
		);

		constexpr std::array<vk::ImageViewType, textureClassCount> viewTypes {
			vk::ImageViewType::e2D, vk::ImageViewType::e2DArray, vk::ImageViewType::eCube, vk::ImageViewType::e3D
		};
		fallback.view = device.createImageView(
			vk::ImageViewCreateInfo { {}, image, viewTypes[i], format, {}, range }
		);
	}

	cmd.end();
	cmd.submitWait();
	cmd.release();

	_fallbackSampler = _device->sampler(SamplerDesc {});
}

void BindlessSet::destroyResources() noexcept {

	const auto device = _device->vkDevice();

	for (const auto& entry : _pending) {
		if (entry.ownedView) {
			device.destroyImageView(entry.ownedView);
		}
	}

	device.destroyDescriptorPool(_pool);
	device.destroyDescriptorSetLayout(_layout);

	for (auto& fallback : _fallbacks) {
		device.destroyImageView(fallback.view);
		device.destroyImage(fallback.image);
		if (fallback.memory) {
			memory::AllocatedMemory::free(std::move(fallback.memory));
		}
	}
}

u32 BindlessSet::acquire(const BindlessClass cls_) {

	const auto idx = std::to_underlying(cls_);
	if (not _free[idx].empty()) {
		const auto slot = _free[idx].front();
		_free[idx].pop_front();
		return slot;
	}

	const auto bound = _bounds.boundOf(cls_);
	if (_highWater[idx] >= bound) {
		::hg::panic(std::format("BindlessSet: {} is full ({} slots)", nameOf(cls_), bound));
	}

	return _highWater[idx]++;
}

void BindlessSet::write(const BindlessClass cls_, const u32 slot_, const VkImageView view_, const VkSampler sampler_) {

	const auto info = vk::DescriptorImageInfo {
		sampler_, view_, view_ ? vk::ImageLayout::eShaderReadOnlyOptimal : vk::ImageLayout::eUndefined
	};
	const auto type = cls_ == BindlessClass::eSampler ? vk::DescriptorType::eSampler : vk::DescriptorType::eSampledImage;
	_device->vkDevice().updateDescriptorSets(
		vk::WriteDescriptorSet { _set, std::to_underlying(cls_), slot_, 1uL, type, &info },
		{}
	);
}

/**/

namespace {
	StringView nameOf(const BindlessClass cls_) noexcept {
		if (cls_ == BindlessClass::eTexture2D) {
			return "Texture2D";

		} else if (cls_ == BindlessClass::eTexture2DArray) {
			return "Texture2DArray";

		} else if (cls_ == BindlessClass::eTextureCube) {
			return "TextureCube";

		} else if (cls_ == BindlessClass::eTexture3D) {
			return "Texture3D";

		} else if (cls_ == BindlessClass::eSampler) {
			return "Sampler";

		} else {
			std::unreachable();
		}
	}
}
