#include "FallbackImage.hpp"

import Engine.Graphics.RenderGraph.Device;

using namespace hg::engine::render::graph;
using namespace hg::engine;
using namespace hg;

FallbackImage::FallbackImage(sptr<graphics::Device> device_, const vk::ClearColorValue color_) :
	_device(std::move(device_)),
	_blocks(_device),
	_sizes(_device, [](StringView) { return 0uLL; }) {
	_target = TargetExtent { .extent = math::uivec3 { 1uL, 1uL, 1uL } };
	const auto desc = ResourceDesc {
		ImageDesc {
			.format = vk::Format::eR8G8B8A8Unorm,
			.extent = ExtentRule { .mode = ExtentRule::Mode::eFixed, .fixed = math::uivec3 { 1uL, 1uL, 1uL }, .scale = 1.F },
			.layers = 1,
			.mips = 1,
			.samples = vk::SampleCountFlagBits::e1,
			.clear = None,
			.cube = false
		}
	};

	const auto need = _sizes.of(desc, _target);
	_block = _blocks.allocate(need.size, need.alignment, need.memoryTypeBits);
	if (not _block.has_value()) {
		throw std::runtime_error("The fallback image could not be allocated.");
	}

	auto pool = graphics::CommandPool { _device->graphicsQueue() };
	try {
		_resource = _sizes.create(desc, _target);
		_device->vkDevice().bindImageMemory(_resource.image, _block->memory, _block->offset);
		_views = make_uptr<ViewCache>(_device, _resource.image, std::get<ImageDesc>(desc), _target);

		pool.setup();
		auto cmd = pool.make();
		cmd.begin();
		const auto range = vk::ImageSubresourceRange { vk::ImageAspectFlagBits::eColor, 0uL, 1uL, 0uL, 1uL };
		const auto transition = [&](
			const vk::ImageLayout from_,
			const vk::ImageLayout to_,
			const vk::AccessFlags2 srcAccess_,
			const vk::AccessFlags2 dstAccess_
		) {
			const auto barrier = vk::ImageMemoryBarrier2 {
				vk::PipelineStageFlagBits2::eAllCommands, srcAccess_, vk::PipelineStageFlagBits2::eAllCommands, dstAccess_,
				from_, to_, vk::QueueFamilyIgnored, vk::QueueFamilyIgnored, _resource.image, range
			};
			cmd.vkCommandBuffer().pipelineBarrier2(vk::DependencyInfo { {}, 0uL, nullptr, 0uL, nullptr, 1uL, &barrier });
		};
		transition(vk::ImageLayout::eUndefined, vk::ImageLayout::eTransferDstOptimal, {}, vk::AccessFlagBits2::eTransferWrite);
		cmd.vkCommandBuffer().clearColorImage(_resource.image, vk::ImageLayout::eTransferDstOptimal, &color_, 1uL, &range);
		transition(
			vk::ImageLayout::eTransferDstOptimal,
			vk::ImageLayout::eShaderReadOnlyOptimal,
			vk::AccessFlagBits2::eTransferWrite,
			vk::AccessFlagBits2::eShaderRead
		);
		cmd.end();
		cmd.submitWait();
		cmd.release();
		pool.destroy();

		_view = std::bit_cast<u64>(
			_views->get(ResourceView { ResourceHandle {}, Range { 0uL, 1uL }, Range { 0uL, 1uL }, vk::ImageAspectFlagBits::eColor })
		);
	} catch (...) {
		// the destructor never runs for a throwing constructor, so release the pool, block and image here
		pool.destroy();
		_views.reset();
		if (_resource.image) {
			_sizes.destroy(_resource);
		}

		_blocks.free(*_block);
		throw;
	}
}

FallbackImage::~FallbackImage() {
	_device->vkDevice().waitIdle();
	_views.reset();
	_sizes.destroy(_resource);
	_blocks.free(*_block);
}
