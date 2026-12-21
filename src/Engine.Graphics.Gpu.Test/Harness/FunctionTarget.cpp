#include "FunctionTarget.hpp"

#include <Engine.Graphics/vkinc.hpp>

import Engine.Accel.Command;
import Engine.Common;
import Engine.Driver.Vulkan;
import Engine.Graphics;
import Engine.Graphics.Render.Command;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import std;

using namespace hg::test::gpu;
using namespace hg::engine::graphics;
using namespace hg;

namespace {
	/** Graph-free tests: every view resolves to the one given attachment. */
	struct FixedViewResolver final :
		driver::vk::VkGraphResolver {
		VkImageView fixed;

		explicit FixedViewResolver(const VkImageView fixed_) noexcept :
			fixed(fixed_) {}

		VkImage image(const engine::render::graph::ResourceHandle) const override { throw std::runtime_error("unused"); }

		VkImageView view(ref<const engine::render::graph::ResourceView>) const override { return fixed; }

		VkBuffer buffer(const engine::render::graph::ResourceHandle) const override { throw std::runtime_error("unused"); }
	};

	[[nodiscard]] vk::ImageSubresourceRange colorRange(u32 layers_);

	void transition(
		ref<const CommandBuffer> cmd_,
		ref<Texture> texture_,
		const vk::ImageLayout from_,
		const vk::ImageLayout to_,
		const vk::AccessFlags srcAccess_,
		const vk::AccessFlags dstAccess_,
		const vk::PipelineStageFlags srcStage_,
		const vk::PipelineStageFlags dstStage_
	);

	[[nodiscard]] bool submitAndWait(ref<const sptr<Device>> device_, const vk::CommandBuffer cmd_);

	template <typename Record_>
	void submit(ref<const sptr<Device>> device_, Record_&& record_);

	// Destroys the readback buffer and frees its memory on every path
	struct Staging {
		Buffer buffer {};

		~Staging() {
			if (buffer.memory && buffer.memory->mapping) {
				buffer.unmap();
			}

			buffer.destroy();
		}
	};
}

FunctionTarget::FunctionTarget(ref<const sptr<Device>> device_, const math::uivec2 extent_, const u32 layers_) :
	_device(device_),
	_extent(extent_),
	_layers(layers_) {

	const auto* const factory = TextureFactory::get();
	auto texture = factory->build(
		{
			math::uivec3 { _extent.x, _extent.y, _layers }, TextureFormat::eR32G32B32A32Sfloat, 1uL,
			_layers > 1uL ? TextureType::e2dArray : TextureType::e2d,
			vk::ImageAspectFlagBits::eColor,
			vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eTransferSrc | vk::ImageUsageFlagBits::eTransferDst,
			vk::MemoryPropertyFlagBits::eDeviceLocal,
			vk::SharingMode::eExclusive
		}
	);
	factory->buildView(
		texture,
		{ .layers = { 0L, static_cast<s32>(_layers) },
		  .type = _layers > 1uL ? TextureType::e2dArray : TextureType::e2d,
		  .mipLevels = { 0L, 1L } }
	);

	_texture = make_smr<Texture>(std::move(texture));
}

// ~Texture destroys the image and view
FunctionTarget::~FunctionTarget() = default;

void FunctionTarget::clear(const math::fvec4 value_) {

	submit(
		_device,
		[this, value_](ref<CommandBuffer> cmd_) {
			auto& texture = *_texture;
			transition(
				cmd_,
				texture,
				vk::ImageLayout::eUndefined,
				vk::ImageLayout::eTransferDstOptimal,
				vk::AccessFlags(),
				vk::AccessFlagBits::eTransferWrite,
				vk::PipelineStageFlagBits::eTopOfPipe,
				vk::PipelineStageFlagBits::eTransfer
			);

			const auto color = vk::ClearColorValue { std::array<f32, 4> { value_.x, value_.y, value_.z, value_.w } };
			const auto range = colorRange(_layers);
			cmd_.vkCommandBuffer().clearColorImage(texture.buffer().image(), vk::ImageLayout::eTransferDstOptimal, &color, 1uL, &range);

			transition(
				cmd_,
				texture,
				vk::ImageLayout::eTransferDstOptimal,
				vk::ImageLayout::eColorAttachmentOptimal,
				vk::AccessFlagBits::eTransferWrite,
				vk::AccessFlagBits::eColorAttachmentRead | vk::AccessFlagBits::eColorAttachmentWrite,
				vk::PipelineStageFlagBits::eTransfer,
				vk::PipelineStageFlagBits::eColorAttachmentOutput
			);
		}
	);
}

Raster FunctionTarget::read(const u32 layer_) {

	const auto texelCount = static_cast<size_t>(_extent.x) * _extent.y;
	const auto byteSize = static_cast<vk::DeviceSize>(texelCount * sizeof(math::fvec4));

	Staging staging {};
	auto& buffer = staging.buffer;
	buffer.device = _device->vkDevice();
	buffer.size = byteSize;
	buffer.usageFlags = vk::BufferUsageFlagBits::eTransferDst;
	buffer.buffer = _device->vkDevice().createBuffer(
		{ {}, byteSize, vk::BufferUsageFlagBits::eTransferDst, vk::SharingMode::eExclusive }
	);

	const auto result = memory::allocate(
		*_device->allocator(),
		_device,
		vk::Buffer { buffer.buffer },
		MemoryProperty::eHostVisible | MemoryProperty::eHostCoherent,
		buffer.memory
	);
	if (result != memory::AllocationResult::eSuccess) {
		throw std::runtime_error("readback buffer allocation failed");
	}

	buffer.bind();

	/**/

	submit(
		_device,
		[this, &buffer, layer_](ref<CommandBuffer> cmd_) {
			auto& texture = *_texture;
			transition(
				cmd_,
				texture,
				vk::ImageLayout::eColorAttachmentOptimal,
				vk::ImageLayout::eTransferSrcOptimal,
				vk::AccessFlagBits::eColorAttachmentWrite,
				vk::AccessFlagBits::eTransferRead,
				vk::PipelineStageFlagBits::eColorAttachmentOutput,
				vk::PipelineStageFlagBits::eTransfer
			);

			// Zero row length and image height select tightly packed rows
			const auto region = vk::BufferImageCopy {
				0uLL, 0uL, 0uL, vk::ImageSubresourceLayers { vk::ImageAspectFlagBits::eColor, 0uL, layer_, 1uL },
				vk::Offset3D { 0L, 0L, 0L }, vk::Extent3D { _extent.x, _extent.y, 1uL }
			};
			cmd_.copyImageToBuffer(texture.buffer(), buffer, region);

			const auto hostBarrier = vk::BufferMemoryBarrier {
				vk::AccessFlagBits::eTransferWrite, vk::AccessFlagBits::eHostRead, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED,
				buffer.buffer, 0uLL, VK_WHOLE_SIZE
			};
			cmd_.vkCommandBuffer().pipelineBarrier(
				vk::PipelineStageFlagBits::eTransfer,
				vk::PipelineStageFlagBits::eHost,
				vk::DependencyFlags(),
				0uL,
				nullptr,
				1uL,
				&hostBarrier,
				0uL,
				nullptr
			);

			transition(
				cmd_,
				texture,
				vk::ImageLayout::eTransferSrcOptimal,
				vk::ImageLayout::eColorAttachmentOptimal,
				vk::AccessFlagBits::eTransferRead,
				vk::AccessFlagBits::eColorAttachmentRead | vk::AccessFlagBits::eColorAttachmentWrite,
				vk::PipelineStageFlagBits::eTransfer,
				vk::PipelineStageFlagBits::eColorAttachmentOutput
			);
		}
	);

	/**/

	Raster raster { .extent = _extent, .texels = Vector<math::fvec4>(texelCount) };

	buffer.map(byteSize);
	std::memcpy(raster.texels.data(), buffer.memory->mapping, byteSize);

	return raster;
}

smr<Texture> FunctionTarget::texture() const {
	return clone(_texture);
}

math::uivec2 FunctionTarget::extent() const {
	return _extent;
}

/**/

namespace {
	[[nodiscard]] vk::ImageSubresourceRange colorRange(const u32 layers_) {
		return vk::ImageSubresourceRange { vk::ImageAspectFlagBits::eColor, 0uL, 1uL, 0uL, layers_ };
	}

	void transition(
		ref<const CommandBuffer> cmd_,
		ref<Texture> texture_,
		const vk::ImageLayout from_,
		const vk::ImageLayout to_,
		const vk::AccessFlags srcAccess_,
		const vk::AccessFlags dstAccess_,
		const vk::PipelineStageFlags srcStage_,
		const vk::PipelineStageFlags dstStage_
	) {
		const auto barrier = vk::ImageMemoryBarrier {
			srcAccess_, dstAccess_, from_, to_, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, texture_.buffer().image(), colorRange(texture_.layer())
		};
		cmd_.vkCommandBuffer().pipelineBarrier(srcStage_, dstStage_, vk::DependencyFlags(), 0uL, nullptr, 0uL, nullptr, 1uL, &barrier);
		texture_.buffer()._vkLayout = to_;
	}

	/** Submits under the queue's lock so timeline values reach it in order, then waits for that value (no waitIdle, no fence). */
	[[nodiscard]] bool submitAndWait(ref<const sptr<Device>> device_, const vk::CommandBuffer cmd_) {
		const auto queue = device_->graphicsQueue();
		auto& timeline = queue->timeline();
		const auto infos = std::array { vk::CommandBufferSubmitInfo { cmd_ } };

		const auto value = withLock(
			queue->submitMutex(),
			[&] {
				const auto next = timeline.signal();
				const auto signals = std::array {
					vk::SemaphoreSubmitInfo { timeline.semaphore(), next, vk::PipelineStageFlagBits2::eAllCommands }
				};
				driver::vk::submit2(queue->vkQueue(), infos, {}, signals);
				return next;
			}
		);

		// vulkan-hpp's waitSemaphores throws vk::SystemError on failure; the raw call reports the result instead.
		const auto semaphore = vk::Semaphore { timeline.semaphore() };
		const auto waitInfo = vk::SemaphoreWaitInfo { {}, 1uL, &semaphore, &value };
		const auto device = device_->vkDevice();
		return ::vkWaitSemaphores(static_cast<VkDevice>(device), reinterpret_cast<const VkSemaphoreWaitInfo*>(&waitInfo), ~0uLL) == VkResult::VK_SUCCESS;
	}

	template <typename Record_>
	void submit(ref<const sptr<Device>> device_, Record_&& record_) {
		const auto queue = device_->graphicsQueue();
		// Frees the command buffer on every path, including throws from recording or submission
		struct Recording {
			CommandBuffer cmd;

			~Recording() {
				cmd.release();
			}
		} recording { queue->pool()->make() };

		recording.cmd.begin();
		std::forward<Record_>(record_)(recording.cmd);
		recording.cmd.end();
		if (not submitAndWait(device_, recording.cmd.vkCommandBuffer())) {
			// unwinding would free a command buffer the GPU may still use
			::hg::panic("timeline wait failed");
		}
	}
}

namespace hg::test::gpu {
	/** Records via the v2 path with `view_` as the only resolvable view, submits and waits on a timeline value. */
	void recordWithView(ref<const sptr<engine::graphics::Device>> device_, ref<engine::render::cmd::RenderCommandBuffer> cmd_, const VkImageView view_) {
		using namespace engine::render::graph;
		CommandPools pools { device_ };
		auto& pool = pools.acquire(0uL);
		engine::accel::AccelCommandBuffer cmd { pool.make() };
		// The recorded Begin/End commands open and close the buffer; it must not be begun beforehand.
		auto translator = make_uptr<driver::vk::VkRCmdTranslator>();
		const auto resolver = FixedViewResolver { view_ };
		auto descriptors = driver::vk::VkDescriptorArena { device_->vkDevice() };
		auto uploads = driver::vk::VkUploadArena { device_->vkPhysicalDevice(), device_->vkDevice() };
		auto target = driver::vk::VkTarget { cmd, resolver, descriptors, uploads, *device_ };
		translator->record(&cmd_, target);

		// A throw would unwind the arenas and pools while the GPU may still use them.
		if (not submitAndWait(device_, cmd.vkCommandBuffer())) {
			::hg::panic("timeline wait failed");
		}
	}
}
