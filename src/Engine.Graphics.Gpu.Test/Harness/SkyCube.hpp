#pragma once

#include <Engine.Graphics/vkinc.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Render.Passes;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import std;
#endif

namespace hg::test::gpu {
	using namespace hg;
	using namespace hg::engine;
	using namespace hg::engine::render::graph;

	/** A sampled cube of the given shape (1px, 1 mip by default) filled with one colour, in shader-read layout; owns image, memory and views. */
	struct SkyCube {
		/** Face i gets `faceColour(base, i)` when the constructor's `distinct_` is set, otherwise the plain colour. */
		static std::array<float, 4> faceColour(const std::array<float, 4> base_, const u32 face_) {
			return { base_[0] + 0.1F * static_cast<float>(face_), base_[1] - 0.05F * static_cast<float>(face_), base_[2] + 0.05F * static_cast<float>(face_ % 3uL), 1.F };
		}

		SkyCube(ref<const sptr<graphics::Device>> device_, const std::array<float, 4> colour_, const bool distinct_ = false, const SkyShape shape_ = SkyShape { vk::Format::eR16G16B16A16Sfloat, 1uL, 1uL }) :
			shape(shape_),
			device(device_),
			blocks(device_),
			sizes(device_, [](StringView) { return 0uLL; }) {
			target = TargetExtent { .extent = math::uivec3 { shape.edge, shape.edge, 1 } };
			const ResourceDesc desc = ImageDesc {
				.format = shape.format,
				.extent = ExtentRule { .mode = ExtentRule::Mode::eFixed, .fixed = math::uivec3 { shape.edge, shape.edge, 1 }, .scale = 1.F },
				.layers = 6,
				.mips = shape.mips,
				.samples = vk::SampleCountFlagBits::e1,
				.clear = None,
				.cube = true
			};
			const auto need = sizes.of(desc, target);
			block = blocks.allocate(need.size, need.alignment, need.memoryTypeBits);
			if (not block.has_value()) {
				throw std::runtime_error("SkyCube: no device memory.");
			}

			resource = sizes.create(desc, target);
			const auto vkDev = device->vkDevice();
			vkDev.bindImageMemory(resource.image, block->memory, block->offset);
			views = make_uptr<ViewCache>(device, resource.image, std::get<ImageDesc>(desc), target);
			resource.views = views.get();

			auto pool = graphics::CommandPool { device->graphicsQueue() };
			pool.setup();
			auto cmd = pool.make();
			cmd.begin();
			const auto range = vk::ImageSubresourceRange { vk::ImageAspectFlagBits::eColor, 0uL, shape.mips, 0uL, 6uL };
			const auto transition = [&](const vk::ImageLayout from_, const vk::ImageLayout to_, const vk::AccessFlags2 srcAccess_, const vk::AccessFlags2 dstAccess_) {
				const auto barrier = vk::ImageMemoryBarrier2 {
					vk::PipelineStageFlagBits2::eAllCommands, srcAccess_, vk::PipelineStageFlagBits2::eAllCommands, dstAccess_,
					from_, to_, vk::QueueFamilyIgnored, vk::QueueFamilyIgnored, resource.image, range
				};
				cmd.vkCommandBuffer().pipelineBarrier2(vk::DependencyInfo { {}, 0uL, nullptr, 0uL, nullptr, 1uL, &barrier });
			};
			transition(vk::ImageLayout::eUndefined, vk::ImageLayout::eTransferDstOptimal, {}, vk::AccessFlagBits2::eTransferWrite);
			for (auto face = 0uL; face < 6uL; ++face) {
				const vk::ClearColorValue colour { distinct_ ? faceColour(colour_, face) : colour_ };
				const auto faceRange = vk::ImageSubresourceRange { vk::ImageAspectFlagBits::eColor, 0uL, shape.mips, face, 1uL };
				cmd.vkCommandBuffer().clearColorImage(resource.image, vk::ImageLayout::eTransferDstOptimal, &colour, 1uL, &faceRange);
			}

			transition(
				vk::ImageLayout::eTransferDstOptimal, vk::ImageLayout::eShaderReadOnlyOptimal, vk::AccessFlagBits2::eTransferWrite, vk::AccessFlagBits2::eShaderRead
			);
			cmd.end();
			cmd.submitWait();
			device->graphicsQueue()->vkQueue().waitIdle();
			cmd.release();
			pool.destroy();
		}

		SkyCube(ref<const SkyCube>) = delete;

		~SkyCube() {
			device->vkDevice().waitIdle();
			views.reset();
			sizes.destroy(resource);
			blocks.free(*block);
		}

		SkyShape shape;
		sptr<graphics::Device> device;
		DeviceBlockSource blocks;
		DeviceSizeQuery sizes;
		TargetExtent target {};
		Opt<DeviceBlock> block {};
		DeviceResource resource {};
		uptr<ViewCache> views {};
	};
}
