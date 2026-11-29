#pragma once

#include <Engine.Graphics/vkinc.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import std;
#endif

namespace hg::test::gpu {
	using namespace hg;
	using namespace hg::engine;
	using namespace hg::engine::render::graph;

	/** A sampled square 2D image (1x1 by default) filled with one colour, in shader-read layout; owns image, memory and view. */
	struct FlatImage {
		FlatImage(
			ref<const sptr<graphics::Device>> device_,
			const std::array<float, 4> colour_,
			const vk::Format format_ = vk::Format::eR16G16B16A16Sfloat,
			const u32 side_ = 1uL
		) :
			device(device_),
			blocks(device_),
			sizes(device_, [](StringView) { return 0uLL; }) {
			target = TargetExtent { .extent = math::uivec3 { side_, side_, 1 } };
			const ResourceDesc desc = ImageDesc {
				.format = format_,
				.extent = ExtentRule { .mode = ExtentRule::Mode::eFixed, .fixed = math::uivec3 { side_, side_, 1 }, .scale = 1.F },
				.layers = 1,
				.mips = 1,
				.samples = vk::SampleCountFlagBits::e1,
				.clear = None,
				.cube = false
			};
			const auto need = sizes.of(desc, target);
			block = blocks.allocate(need.size, need.alignment, need.memoryTypeBits);
			if (not block.has_value()) {
				throw std::runtime_error("FlatImage: no device memory.");
			}

			resource = sizes.create(desc, target);
			device->vkDevice().bindImageMemory(resource.image, block->memory, block->offset);
			views = make_uptr<ViewCache>(device, resource.image, std::get<ImageDesc>(desc), target);

			auto pool = graphics::CommandPool { device->graphicsQueue() };
			pool.setup();
			auto cmd = pool.make();
			cmd.begin();
			const auto range = vk::ImageSubresourceRange { vk::ImageAspectFlagBits::eColor, 0uL, 1uL, 0uL, 1uL };
			const auto transition = [&](const vk::ImageLayout from_, const vk::ImageLayout to_, const vk::AccessFlags2 srcAccess_, const vk::AccessFlags2 dstAccess_) {
				const auto barrier = vk::ImageMemoryBarrier2 {
					vk::PipelineStageFlagBits2::eAllCommands, srcAccess_, vk::PipelineStageFlagBits2::eAllCommands, dstAccess_,
					from_, to_, vk::QueueFamilyIgnored, vk::QueueFamilyIgnored, resource.image, range
				};
				cmd.vkCommandBuffer().pipelineBarrier2(vk::DependencyInfo { {}, 0uL, nullptr, 0uL, nullptr, 1uL, &barrier });
			};
			transition(vk::ImageLayout::eUndefined, vk::ImageLayout::eTransferDstOptimal, {}, vk::AccessFlagBits2::eTransferWrite);
			const vk::ClearColorValue colour { colour_ };
			cmd.vkCommandBuffer().clearColorImage(resource.image, vk::ImageLayout::eTransferDstOptimal, &colour, 1uL, &range);
			transition(
				vk::ImageLayout::eTransferDstOptimal, vk::ImageLayout::eShaderReadOnlyOptimal, vk::AccessFlagBits2::eTransferWrite, vk::AccessFlagBits2::eShaderRead
			);
			cmd.end();
			cmd.submitWait();
			device->graphicsQueue()->vkQueue().waitIdle();
			cmd.release();
			pool.destroy();
		}

		FlatImage(ref<const FlatImage>) = delete;

		~FlatImage() {
			device->vkDevice().waitIdle();
			views.reset();
			sizes.destroy(resource);
			blocks.free(*block);
		}

		/** The raw `VkImageView` of the whole image, as `MaterialTextures` carries it. */
		[[nodiscard]] u64 view() {
			return std::bit_cast<u64>(views->get(ResourceView { ResourceHandle {}, Range { 0uL, 1uL }, Range { 0uL, 1uL }, vk::ImageAspectFlagBits::eColor }));
		}

		sptr<graphics::Device> device;
		DeviceBlockSource blocks;
		DeviceSizeQuery sizes;
		TargetExtent target {};
		Opt<DeviceBlock> block {};
		DeviceResource resource {};
		uptr<ViewCache> views {};
	};
}
