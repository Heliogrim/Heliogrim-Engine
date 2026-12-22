#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/ExecutorGpu.hpp"
#include "../Harness/FlatImage.hpp"
#include "../Harness/FunctionTarget.hpp"
#include "../Harness/GpuTest.hpp"
#include "../Harness/HostBuffer.hpp"

import Engine.Accel.Command;
import Engine.Accel.Pipeline;
import Engine.Common;
import Engine.Driver.Vulkan;
import Engine.Graphics;
import Engine.Graphics.Render.Command;
import Engine.Graphics.RenderGraph;
import std;

using namespace hg::test::gpu;
using namespace hg::engine::graphics;
using namespace hg::engine::render::cmd;
using namespace hg;

namespace {
	class Commands :
		public GpuTest {};

	inline constexpr static u32 wordCount = 16uL;
	inline constexpr static u32 written = 0xC0FFEEuL;

	// shortcut: precompiled `words[gl_GlobalInvocationID.x] = 0xC0FFEE;` (local_size 1, set 0 binding 0 storage buffer), the harness has no compute compile path; regenerate with glslc if the shader changes
	inline constexpr static std::array<u32, 193> spirv {
		0x07230203, 0x00010600, 0x000d000b, 0x00000019, 0x00000000, 0x00020011,
		0x00000001, 0x0006000b, 0x00000001, 0x4c534c47, 0x6474732e, 0x3035342e,
		0x00000000, 0x0003000e, 0x00000000, 0x00000001, 0x0007000f, 0x00000005,
		0x00000004, 0x6e69616d, 0x00000000, 0x0000000a, 0x0000000f, 0x00060010,
		0x00000004, 0x00000011, 0x00000001, 0x00000001, 0x00000001, 0x00030003,
		0x00000002, 0x000001c2, 0x000a0004, 0x475f4c47, 0x4c474f4f, 0x70635f45,
		0x74735f70, 0x5f656c79, 0x656e696c, 0x7269645f, 0x69746365, 0x00006576,
		0x00080004, 0x475f4c47, 0x4c474f4f, 0x6e695f45, 0x64756c63, 0x69645f65,
		0x74636572, 0x00657669, 0x00040005, 0x00000004, 0x6e69616d, 0x00000000,
		0x00030005, 0x00000008, 0x0074754f, 0x00050006, 0x00000008, 0x00000000,
		0x64726f77, 0x00000073, 0x00030005, 0x0000000a, 0x00000000, 0x00080005,
		0x0000000f, 0x475f6c67, 0x61626f6c, 0x766e496c, 0x7461636f, 0x496e6f69,
		0x00000044, 0x00040047, 0x00000007, 0x00000006, 0x00000004, 0x00030047,
		0x00000008, 0x00000002, 0x00050048, 0x00000008, 0x00000000, 0x00000023,
		0x00000000, 0x00040047, 0x0000000a, 0x00000021, 0x00000000, 0x00040047,
		0x0000000a, 0x00000022, 0x00000000, 0x00040047, 0x0000000f, 0x0000000b,
		0x0000001c, 0x00020013, 0x00000002, 0x00030021, 0x00000003, 0x00000002,
		0x00040015, 0x00000006, 0x00000020, 0x00000000, 0x0003001d, 0x00000007,
		0x00000006, 0x0003001e, 0x00000008, 0x00000007, 0x00040020, 0x00000009,
		0x0000000c, 0x00000008, 0x0004003b, 0x00000009, 0x0000000a, 0x0000000c,
		0x00040015, 0x0000000b, 0x00000020, 0x00000001, 0x0004002b, 0x0000000b,
		0x0000000c, 0x00000000, 0x00040017, 0x0000000d, 0x00000006, 0x00000003,
		0x00040020, 0x0000000e, 0x00000001, 0x0000000d, 0x0004003b, 0x0000000e,
		0x0000000f, 0x00000001, 0x0004002b, 0x00000006, 0x00000010, 0x00000000,
		0x00040020, 0x00000011, 0x00000001, 0x00000006, 0x0004002b, 0x00000006,
		0x00000014, 0x00c0ffee, 0x00040020, 0x00000015, 0x0000000c, 0x00000006,
		0x0004002b, 0x00000006, 0x00000017, 0x00000001, 0x0006002c, 0x0000000d,
		0x00000018, 0x00000017, 0x00000017, 0x00000017, 0x00050036, 0x00000002,
		0x00000004, 0x00000000, 0x00000003, 0x000200f8, 0x00000005, 0x00050041,
		0x00000011, 0x00000012, 0x0000000f, 0x00000010, 0x0004003d, 0x00000006,
		0x00000013, 0x00000012, 0x00060041, 0x00000015, 0x00000016, 0x0000000a,
		0x0000000c, 0x00000013, 0x0003003e, 0x00000016, 0x00000014, 0x000100fd,
		0x00010038
	};

	/**
	 * @details Hand built compute pipeline over one storage buffer; the effect compiler has no compute path yet.
	 */
	struct ComputeRig {
		ComputeRig(ref<const sptr<Device>> device_, const vk::Buffer storage_) :
			device(device_->vkDevice()) {

			module = device.createShaderModule({ {}, spirv.size() * sizeof(u32), spirv.data() });

			const vk::DescriptorSetLayoutBinding binding {
				0uL, vk::DescriptorType::eStorageBuffer, 1uL, vk::ShaderStageFlagBits::eCompute
			};
			setLayout = device.createDescriptorSetLayout({ {}, 1uL, &binding });
			layout = device.createPipelineLayout({ {}, 1uL, &setLayout });

			const vk::DescriptorPoolSize size { vk::DescriptorType::eStorageBuffer, 1uL };
			pool = device.createDescriptorPool({ {}, 1uL, 1uL, &size });
			set = device.allocateDescriptorSets({ pool, 1uL, &setLayout }).front();

			const vk::DescriptorBufferInfo info { storage_, 0uLL, VK_WHOLE_SIZE };
			const vk::WriteDescriptorSet write { set, 0uL, 0uL, 1uL, vk::DescriptorType::eStorageBuffer, nullptr, &info };
			device.updateDescriptorSets(1uL, &write, 0uL, nullptr);

			pipeline = device.createComputePipeline(
				{}, { {}, vk::PipelineShaderStageCreateInfo { {}, vk::ShaderStageFlagBits::eCompute, module, "main" }, layout }
			).value;

			compute = make_smr<engine::accel::VkComputePipeline>(
				smr<const engine::accel::AccelerationEffect> {}, nullptr /* the rig owns and destroys the handles */
			);
			compute->_vkPipeLayout = reinterpret_cast<decltype(compute->_vkPipeLayout)>(static_cast<VkPipelineLayout>(layout));
			compute->_vkPipe = reinterpret_cast<decltype(compute->_vkPipe)>(static_cast<VkPipeline>(pipeline));
		}

		~ComputeRig() {
			device.destroyPipeline(pipeline);
			device.destroyDescriptorPool(pool);
			device.destroyPipelineLayout(layout);
			device.destroyDescriptorSetLayout(setLayout);
			device.destroyShaderModule(module);
		}

		vk::Device device;
		vk::ShaderModule module;
		vk::DescriptorSetLayout setLayout;
		vk::PipelineLayout layout;
		vk::DescriptorPool pool;
		vk::DescriptorSet set;
		vk::Pipeline pipeline;
		smr<engine::accel::VkComputePipeline> compute;

		void bind(ref<RenderCommandBuffer> cmd_) const {
			cmd_.bindComputePipeline(clone(compute).into<engine::accel::ComputePipeline>());
			cmd_.lambda(
				[layout = layout, set = set](ref<engine::accel::AccelCommandBuffer> cmd_) {
					cmd_.vkCommandBuffer().bindDescriptorSets(vk::PipelineBindPoint::eCompute, layout, 0uL, 1uL, &set, 0uL, nullptr);
				}
			);
		}
	};

	/**
	 * @details Vertex-only pipeline with rasterizer discard, so a draw needs no attachment.
	 */
	inline constexpr static std::array<u32, 302> drawVertSpirv = {
		0x07230203, 0x00010600, 0x000d000b, 0x0000002b, 0x00000000, 0x00020011,
		0x00000001, 0x0006000b, 0x00000001, 0x4c534c47, 0x6474732e, 0x3035342e,
		0x00000000, 0x0003000e, 0x00000000, 0x00000001, 0x0007000f, 0x00000000,
		0x00000004, 0x6e69616d, 0x00000000, 0x0000000c, 0x0000001d, 0x00030003,
		0x00000002, 0x000001c2, 0x000a0004, 0x475f4c47, 0x4c474f4f, 0x70635f45,
		0x74735f70, 0x5f656c79, 0x656e696c, 0x7269645f, 0x69746365, 0x00006576,
		0x00080004, 0x475f4c47, 0x4c474f4f, 0x6e695f45, 0x64756c63, 0x69645f65,
		0x74636572, 0x00657669, 0x00040005, 0x00000004, 0x6e69616d, 0x00000000,
		0x00030005, 0x00000009, 0x00000070, 0x00060005, 0x0000000c, 0x565f6c67,
		0x65747265, 0x646e4978, 0x00007865, 0x00060005, 0x0000001b, 0x505f6c67,
		0x65567265, 0x78657472, 0x00000000, 0x00060006, 0x0000001b, 0x00000000,
		0x505f6c67, 0x7469736f, 0x006e6f69, 0x00070006, 0x0000001b, 0x00000001,
		0x505f6c67, 0x746e696f, 0x657a6953, 0x00000000, 0x00070006, 0x0000001b,
		0x00000002, 0x435f6c67, 0x4470696c, 0x61747369, 0x0065636e, 0x00070006,
		0x0000001b, 0x00000003, 0x435f6c67, 0x446c6c75, 0x61747369, 0x0065636e,
		0x00030005, 0x0000001d, 0x00000000, 0x00040047, 0x0000000c, 0x0000000b,
		0x0000002a, 0x00030047, 0x0000001b, 0x00000002, 0x00050048, 0x0000001b,
		0x00000000, 0x0000000b, 0x00000000, 0x00050048, 0x0000001b, 0x00000001,
		0x0000000b, 0x00000001, 0x00050048, 0x0000001b, 0x00000002, 0x0000000b,
		0x00000003, 0x00050048, 0x0000001b, 0x00000003, 0x0000000b, 0x00000004,
		0x00020013, 0x00000002, 0x00030021, 0x00000003, 0x00000002, 0x00030016,
		0x00000006, 0x00000020, 0x00040017, 0x00000007, 0x00000006, 0x00000002,
		0x00040020, 0x00000008, 0x00000007, 0x00000007, 0x00040015, 0x0000000a,
		0x00000020, 0x00000001, 0x00040020, 0x0000000b, 0x00000001, 0x0000000a,
		0x0004003b, 0x0000000b, 0x0000000c, 0x00000001, 0x0004002b, 0x0000000a,
		0x0000000e, 0x00000001, 0x0004002b, 0x0000000a, 0x00000010, 0x00000002,
		0x00040017, 0x00000017, 0x00000006, 0x00000004, 0x00040015, 0x00000018,
		0x00000020, 0x00000000, 0x0004002b, 0x00000018, 0x00000019, 0x00000001,
		0x0004001c, 0x0000001a, 0x00000006, 0x00000019, 0x0006001e, 0x0000001b,
		0x00000017, 0x00000006, 0x0000001a, 0x0000001a, 0x00040020, 0x0000001c,
		0x00000003, 0x0000001b, 0x0004003b, 0x0000001c, 0x0000001d, 0x00000003,
		0x0004002b, 0x0000000a, 0x0000001e, 0x00000000, 0x0004002b, 0x00000006,
		0x00000020, 0x40000000, 0x0004002b, 0x00000006, 0x00000022, 0x3f800000,
		0x0004002b, 0x00000006, 0x00000025, 0x00000000, 0x00040020, 0x00000029,
		0x00000003, 0x00000017, 0x00050036, 0x00000002, 0x00000004, 0x00000000,
		0x00000003, 0x000200f8, 0x00000005, 0x0004003b, 0x00000008, 0x00000009,
		0x00000007, 0x0004003d, 0x0000000a, 0x0000000d, 0x0000000c, 0x000500c4,
		0x0000000a, 0x0000000f, 0x0000000d, 0x0000000e, 0x000500c7, 0x0000000a,
		0x00000011, 0x0000000f, 0x00000010, 0x0004006f, 0x00000006, 0x00000012,
		0x00000011, 0x0004003d, 0x0000000a, 0x00000013, 0x0000000c, 0x000500c7,
		0x0000000a, 0x00000014, 0x00000013, 0x00000010, 0x0004006f, 0x00000006,
		0x00000015, 0x00000014, 0x00050050, 0x00000007, 0x00000016, 0x00000012,
		0x00000015, 0x0003003e, 0x00000009, 0x00000016, 0x0004003d, 0x00000007,
		0x0000001f, 0x00000009, 0x0005008e, 0x00000007, 0x00000021, 0x0000001f,
		0x00000020, 0x00050050, 0x00000007, 0x00000023, 0x00000022, 0x00000022,
		0x00050083, 0x00000007, 0x00000024, 0x00000021, 0x00000023, 0x00050051,
		0x00000006, 0x00000026, 0x00000024, 0x00000000, 0x00050051, 0x00000006,
		0x00000027, 0x00000024, 0x00000001, 0x00070050, 0x00000017, 0x00000028,
		0x00000026, 0x00000027, 0x00000025, 0x00000022, 0x00050041, 0x00000029,
		0x0000002a, 0x0000001d, 0x0000001e, 0x0003003e, 0x0000002a, 0x00000028,
		0x000100fd, 0x00010038
	};

	struct DrawRig {
		explicit DrawRig(ref<const sptr<Device>> device_) :
			device(device_->vkDevice()) {

			module = device.createShaderModule({ {}, drawVertSpirv.size() * sizeof(u32), drawVertSpirv.data() });
			layout = device.createPipelineLayout({});

			const vk::PipelineShaderStageCreateInfo stage { {}, vk::ShaderStageFlagBits::eVertex, module, "main" };
			const vk::PipelineVertexInputStateCreateInfo vertexInput {};
			const vk::PipelineInputAssemblyStateCreateInfo assembly { {}, vk::PrimitiveTopology::eTriangleList };
			const vk::PipelineRasterizationStateCreateInfo raster {
				{}, VK_FALSE, VK_TRUE, vk::PolygonMode::eFill, vk::CullModeFlagBits::eNone, vk::FrontFace::eCounterClockwise, VK_FALSE,
				0.F, 0.F, 0.F, 1.F
			};
			const vk::PipelineRenderingCreateInfo rendering {};
			// The v2 BeginRendering sets viewport and scissor, so the pipeline must leave them dynamic.
			const vk::PipelineViewportStateCreateInfo viewport { {}, 1uL, nullptr, 1uL, nullptr };
			const auto dynamics = std::array { vk::DynamicState::eViewport, vk::DynamicState::eScissor };
			const vk::PipelineDynamicStateCreateInfo dynamic { {}, static_cast<u32>(dynamics.size()), dynamics.data() };

			vk::GraphicsPipelineCreateInfo info { {}, 1uL, &stage, &vertexInput, &assembly };
			info.pViewportState = &viewport;
			info.pDynamicState = &dynamic;
			info.pRasterizationState = &raster;
			info.layout = layout;
			info.pNext = &rendering;
			pipeline = device.createGraphicsPipeline({}, info).value;

			graphics = make_smr<engine::accel::VkGraphicsPipeline>(smr<const engine::accel::AccelerationEffect> {}, device_);
			graphics->_vkPipeLayout = reinterpret_cast<decltype(graphics->_vkPipeLayout)>(static_cast<VkPipelineLayout>(layout));
			graphics->_vkPipe = reinterpret_cast<decltype(graphics->_vkPipe)>(static_cast<VkPipeline>(pipeline));
		}

		~DrawRig() {
			// The pipeline wrapper would destroy the raw handles through the engine device; detach them first
			graphics->_vkPipe = {};
			graphics->_vkPipeLayout = {};
			device.destroyPipeline(pipeline);
			device.destroyPipelineLayout(layout);
			device.destroyShaderModule(module);
		}

		vk::Device device;
		vk::ShaderModule module;
		vk::PipelineLayout layout;
		vk::Pipeline pipeline;
		smr<engine::accel::VkGraphicsPipeline> graphics;
	};

	void run(ref<const sptr<Device>> device_, ref<RenderCommandBuffer> cmd_) {
		auto translator = make_uptr<driver::vk::VkRCmdTranslator>();
		auto batch = (*translator)(&cmd_);
		static_cast<ptr<driver::vk::VkNativeBatch>>(batch.get())->commitAndDispose();
		batch.reset();
		device_->graphicsQueue()->vkQueue().waitIdle();
	}

	void orderedCopy(
		ref<Commands> test_,
		const bool withBarrier_,
		ref<const HostBuffer> storage_,
		ref<const HostBuffer> target_
	) {
		RenderCommandBuffer cmd {};
		cmd.begin();
		cmd.lambda(
			[&](ref<engine::accel::AccelCommandBuffer> c_) {
				c_.vkCommandBuffer().fillBuffer(storage_.buffer.buffer, 0uLL, VK_WHOLE_SIZE, written);
			}
		);
		if (withBarrier_) {
			BarrierInfo barriers {};
			barriers.buffers.push_back(
				vk::BufferMemoryBarrier2 {
					vk::PipelineStageFlagBits2::eClear | vk::PipelineStageFlagBits2::eCopy, vk::AccessFlagBits2::eTransferWrite,
					vk::PipelineStageFlagBits2::eCopy, vk::AccessFlagBits2::eTransferRead,
					VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, storage_.buffer.buffer, 0uLL, VK_WHOLE_SIZE
				}
			);
			cmd.barrier(std::move(barriers));
		}

		cmd.lambda(
			[&](ref<engine::accel::AccelCommandBuffer> c_) {
				c_.vkCommandBuffer().copyBuffer(
					storage_.buffer.buffer, target_.buffer.buffer, vk::BufferCopy { 0uLL, 0uLL, wordCount * sizeof(u32) }
				);
			}
		);
		cmd.end();

		run(test_.device(), cmd);
	}
}

TEST_F(Commands, DispatchWritesStorageBuffer) {

	HostBuffer storage { device(), wordCount * sizeof(u32), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT };
	std::ranges::fill(storage.words(), 0uL);

	ComputeRig rig { device(), storage.buffer.buffer };
	RenderCommandBuffer cmd {};
	cmd.begin();
	rig.bind(cmd);
	cmd.dispatch(wordCount, 1uL, 1uL);
	cmd.end();
	run(device(), cmd);

	for (const auto word : storage.words()) {
		ASSERT_EQ(word, written);
	}
}

TEST_F(Commands, IndirectDispatchCountZeroSkipsWork) {

	HostBuffer storage { device(), wordCount * sizeof(u32), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT };
	std::ranges::fill(storage.words(), 0uL);

	HostBuffer args { device(), sizeof(vk::DispatchIndirectCommand), VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT };
	std::ranges::fill(args.words(), 0uL);
	args.words()[1] = 1uL;
	args.words()[2] = 1uL;

	ComputeRig rig { device(), storage.buffer.buffer };
	RenderCommandBuffer cmd {};
	cmd.begin();
	rig.bind(cmd);
	cmd.dispatchIndirect(IndirectBufferView::forDispatch(args.buffer, 0uLL));
	cmd.end();
	run(device(), cmd);

	for (const auto word : storage.words()) {
		ASSERT_EQ(word, 0uL);
	}
}

TEST_F(Commands, BeginRenderingClearsAttachment) {

	const math::uivec2 extent { 8uL, 4uL };
	FunctionTarget target { device(), extent };
	target.clear(math::fvec4 { sentinel });

	const auto texture = target.texture();
	const auto colors = std::array {
		RenderingAttachment {
			engine::render::graph::ResourceView {}, vk::ImageLayout::eColorAttachmentOptimal, vk::AttachmentLoadOp::eClear,
			vk::AttachmentStoreOp::eStore, vk::ClearValue { vk::ClearColorValue { std::array<f32, 4> { 0.25F, 0.5F, 0.75F, 1.F } } }
		}
	};

	RenderCommandBuffer cmd {};
	cmd.begin();
	cmd.beginRendering(RenderingInfo {
		.colors = colors,
		.area = vk::Rect2D { { 0L, 0L }, { extent.x, extent.y } }
	});
	cmd.endRendering();
	cmd.end();
	recordWithView(device(), cmd, texture->vkView());

	const auto raster = target.read();
	for (const auto& texel : raster.texels) {
		ASSERT_EQ(texel, (math::fvec4 { 0.25F, 0.5F, 0.75F, 1.F }));
	}
}

TEST_F(Commands, BarrierCommandOrdersFillThenCopy) {

	HostBuffer storage { device(), wordCount * sizeof(u32), VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT };
	HostBuffer target { device(), wordCount * sizeof(u32), VK_BUFFER_USAGE_TRANSFER_DST_BIT };
	std::ranges::fill(storage.words(), 0uL);
	std::ranges::fill(target.words(), 0uL);

	orderedCopy(*this, true, storage, target);

	for (const auto word : target.words()) {
		ASSERT_EQ(word, written);
	}
}

TEST_F(Commands, HugeBarrierSetRecords) {

	HostBuffer storage { device(), wordCount * sizeof(u32), VK_BUFFER_USAGE_TRANSFER_DST_BIT };

	Vector<vk::BufferMemoryBarrier2> barriers {};
	barriers.resize(
		2000uz,
		vk::BufferMemoryBarrier2 {
			vk::PipelineStageFlagBits2::eCopy, vk::AccessFlagBits2::eTransferWrite,
			vk::PipelineStageFlagBits2::eCopy, vk::AccessFlagBits2::eTransferWrite,
			VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, storage.buffer.buffer, 0uLL, VK_WHOLE_SIZE
		}
	);

	engine::render::RenderAllocator memory {};
	auto bump = engine::render::RecordingBump { memory.frame(0uL) };
	const auto before = engine::memory::snapshot(engine::memory::Tag::eRender);
	RenderCommandBuffer cmd { bump };
	cmd.begin();
	cmd.barrier(std::span<const vk::ImageMemoryBarrier2> {}, std::span<const vk::BufferMemoryBarrier2> { barriers });
	cmd.end();
	run(device(), cmd);

	ptr<const BarrierRCmd> recorded = nullptr;
	for (auto node = cmd.root(); node != nullptr; node = node->next) {
		if (node->kind == engine::render::cmd::indexOf<BarrierRCmd, engine::render::cmd::CommandSet>) {
			recorded = static_cast<ptr<const BarrierRCmd>>(node.get());
		}
	}
	ASSERT_NE(recorded, nullptr);
	EXPECT_EQ(recorded->buffers().size(), 2000uz);
	// beyond a page payload: the bump must have taken a large span
	const auto after = engine::memory::snapshot(engine::memory::Tag::eRender);
	EXPECT_GE(after.usedBytes - before.usedBytes, 2000uz * sizeof(vk::BufferMemoryBarrier2));
}

TEST_F(Commands, BarrierStorageIsInsideTheCommand) {

	engine::render::RenderAllocator memory {};
	auto bump = engine::render::RecordingBump { memory.frame(0uL) };

	const std::array images {
		vk::ImageMemoryBarrier2 {}, vk::ImageMemoryBarrier2 {}
	};
	const std::array buffers { vk::BufferMemoryBarrier2 {} };

	RenderCommandBuffer cmd { bump };
	cmd.begin();
	cmd.barrier(std::span<const vk::ImageMemoryBarrier2> { images }, std::span<const vk::BufferMemoryBarrier2> { buffers });
	cmd.end();

	ptr<const BarrierRCmd> recorded = nullptr;
	for (auto node = cmd.root(); node != nullptr; node = node->next) {
		if (node->kind == engine::render::cmd::indexOf<BarrierRCmd, engine::render::cmd::CommandSet>) {
			recorded = static_cast<ptr<const BarrierRCmd>>(node.get());
		}
	}
	ASSERT_NE(recorded, nullptr);

	const auto base = reinterpret_cast<std::uintptr_t>(recorded);
	const auto first = reinterpret_cast<std::uintptr_t>(recorded->images().data());
	const auto second = reinterpret_cast<std::uintptr_t>(recorded->buffers().data());
	EXPECT_EQ(recorded->images().size(), 2uz);
	EXPECT_EQ(recorded->buffers().size(), 1uz);
	EXPECT_EQ(first, base + sizeof(BarrierRCmd));
	EXPECT_EQ(second, first + 2uz * sizeof(vk::ImageMemoryBarrier2));
}

namespace {
	/** Opens the protected allocator so `make()` can be called without a command buffer. */
	class ArenaAllocator :
		public RenderCommandAllocator {
	public:
		explicit ArenaAllocator(ref<engine::render::RecordingBump> bump_) noexcept :
			RenderCommandAllocator(bump_) {}
	};

	static_assert(not std::is_constructible_v<BarrierRCmd, u32, u32>);
	static_assert(not std::is_default_constructible_v<BarrierRCmd::Key>);
	static_assert(not std::is_copy_constructible_v<BarrierRCmd> && not std::is_move_constructible_v<BarrierRCmd>);
	static_assert(not std::is_copy_assignable_v<BarrierRCmd> && not std::is_move_assignable_v<BarrierRCmd>);

	static_assert(not std::is_constructible_v<BeginRenderingRCmd, ref<const RenderingInfo>>);
	static_assert(not std::is_default_constructible_v<BeginRenderingRCmd::Key>);
	static_assert(not std::is_copy_constructible_v<BeginRenderingRCmd> && not std::is_move_constructible_v<BeginRenderingRCmd>);
	static_assert(not std::is_copy_assignable_v<BeginRenderingRCmd> && not std::is_move_assignable_v<BeginRenderingRCmd>);
}

TEST_F(Commands, BarrierMakeRoundTrips) {

	engine::render::RenderAllocator memory {};
	auto bump = engine::render::RecordingBump { memory.frame(0uL) };
	auto alloc = ArenaAllocator { bump };

	auto images = std::array { vk::ImageMemoryBarrier2 {}, vk::ImageMemoryBarrier2 {}, vk::ImageMemoryBarrier2 {} };
	auto buffers = std::array { vk::BufferMemoryBarrier2 {}, vk::BufferMemoryBarrier2 {} };
	for (auto idx = 0uz; idx < images.size(); ++idx) {
		images[idx].subresourceRange.baseMipLevel = static_cast<u32>(idx + 1uz);
	}
	for (auto idx = 0uz; idx < buffers.size(); ++idx) {
		buffers[idx].size = 16uLL * (idx + 1uz);
	}

	const auto both = BarrierRCmd::make(alloc, images, buffers);
	ASSERT_EQ(both->images().size(), images.size());
	ASSERT_EQ(both->buffers().size(), buffers.size());
	for (auto idx = 0uz; idx < images.size(); ++idx) {
		EXPECT_EQ(both->images()[idx].subresourceRange.baseMipLevel, images[idx].subresourceRange.baseMipLevel);
	}
	for (auto idx = 0uz; idx < buffers.size(); ++idx) {
		EXPECT_EQ(both->buffers()[idx].size, buffers[idx].size);
	}

	const auto onlyBuffers = BarrierRCmd::make(alloc, {}, buffers);
	EXPECT_TRUE(onlyBuffers->images().empty());
	ASSERT_EQ(onlyBuffers->buffers().size(), buffers.size());
	EXPECT_EQ(onlyBuffers->buffers()[1].size, buffers[1].size);

	const auto onlyImages = BarrierRCmd::make(alloc, images, {});
	EXPECT_TRUE(onlyImages->buffers().empty());
	ASSERT_EQ(onlyImages->images().size(), images.size());
	EXPECT_EQ(onlyImages->images()[2].subresourceRange.baseMipLevel, images[2].subresourceRange.baseMipLevel);
}

TEST_F(Commands, BindUniformDataMakeRoundTrips) {

	engine::render::RenderAllocator memory {};
	auto bump = engine::render::RecordingBump { memory.frame(0uL) };
	auto alloc = ArenaAllocator { bump };

	auto input = std::array<std::byte, 37uz> {};
	for (auto idx = 0uz; idx < input.size(); ++idx) {
		input[idx] = static_cast<std::byte>(idx * 7uz + 3uz);
	}

	const auto cmd = BindUniformDataRCmd::make(alloc, "u_data", input);

	const auto empty = BindUniformDataRCmd::make(alloc, "u_empty", {});
	EXPECT_EQ(empty->id, "u_empty");
	EXPECT_EQ(empty->size, 0u);
	EXPECT_TRUE(empty->bytes().empty());

	EXPECT_EQ(cmd->id, "u_data");
	EXPECT_EQ(cmd->size, input.size());
	EXPECT_TRUE(std::ranges::equal(cmd->bytes(), input));
}

TEST_F(Commands, PushConstantsMakeRoundTrips) {

	engine::render::RenderAllocator memory {};
	auto bump = engine::render::RecordingBump { memory.frame(0uL) };
	auto alloc = ArenaAllocator { bump };

	auto input = std::array<std::byte, 20uz> {};
	for (auto idx = 0uz; idx < input.size(); ++idx) {
		input[idx] = static_cast<std::byte>(idx * 5uz + 1uz);
	}

	const auto cmd = PushConstantsRCmd::make(alloc, 16u, input);

	const auto empty = PushConstantsRCmd::make(alloc, 4u, {});
	EXPECT_EQ(empty->offset, 4u);
	EXPECT_EQ(empty->size, 0u);
	EXPECT_TRUE(empty->bytes().empty());

	EXPECT_EQ(cmd->offset, 16u);
	EXPECT_EQ(cmd->size, input.size());
	EXPECT_TRUE(std::ranges::equal(cmd->bytes(), input));
}

TEST_F(Commands, BeginRenderingMakeRoundTrips) {

	engine::render::RenderAllocator memory {};
	auto bump = engine::render::RecordingBump { memory.frame(0uL) };
	auto alloc = ArenaAllocator { bump };

	const auto colors = std::array {
		RenderingAttachment {
			engine::render::graph::ResourceView {}, vk::ImageLayout::eColorAttachmentOptimal, vk::AttachmentLoadOp::eClear,
			vk::AttachmentStoreOp::eStore
		},
		RenderingAttachment {
			engine::render::graph::ResourceView {}, vk::ImageLayout::eGeneral, vk::AttachmentLoadOp::eLoad,
			vk::AttachmentStoreOp::eDontCare
		}
	};
	const auto area = vk::Rect2D { { 1L, 2L }, { 3uL, 4uL } };

	const auto withColors = BeginRenderingRCmd::make(
		alloc,
		RenderingInfo { .colors = colors, .area = area, .layers = 2uL, .viewMask = 0b11uL }
	);
	ASSERT_EQ(withColors->colors().size(), colors.size());
	for (auto idx = 0uz; idx < colors.size(); ++idx) {
		EXPECT_EQ(withColors->colors()[idx].layout, colors[idx].layout);
		EXPECT_EQ(withColors->colors()[idx].load, colors[idx].load);
		EXPECT_EQ(withColors->colors()[idx].store, colors[idx].store);
	}
	EXPECT_EQ(withColors->area, area);
	EXPECT_EQ(withColors->layers, 2uL);
	EXPECT_EQ(withColors->viewMask, 0b11uL);

	const auto withoutColors = BeginRenderingRCmd::make(alloc, RenderingInfo { .colors = {}, .area = area });
	EXPECT_TRUE(withoutColors->colors().empty());
	EXPECT_EQ(withoutColors->area, area);
}

TEST_F(Commands, BeginRenderingCopiesColors) {

	const math::uivec2 extent { 8uL, 4uL };
	FunctionTarget target { device(), extent };
	target.clear(math::fvec4 { sentinel });

	const auto texture = target.texture();
	auto colors = std::array {
		RenderingAttachment {
			engine::render::graph::ResourceView {}, vk::ImageLayout::eColorAttachmentOptimal, vk::AttachmentLoadOp::eClear,
			vk::AttachmentStoreOp::eStore, vk::ClearValue { vk::ClearColorValue { std::array<f32, 4> { 0.25F, 0.5F, 0.75F, 1.F } } }
		}
	};

	RenderCommandBuffer cmd {};
	cmd.begin();
	cmd.beginRendering(RenderingInfo {
		.colors = colors,
		.area = vk::Rect2D { { 0L, 0L }, { extent.x, extent.y } }
	});
	colors[0].clear = vk::ClearValue { vk::ClearColorValue { std::array<f32, 4> { 0.F, 0.F, 0.F, 0.F } } };
	cmd.endRendering();
	cmd.end();
	recordWithView(device(), cmd, texture->vkView());

	const auto raster = target.read();
	for (const auto& texel : raster.texels) {
		ASSERT_EQ(texel, (math::fvec4 { 0.25F, 0.5F, 0.75F, 1.F }));
	}
}

TEST_F(Commands, MissingBarrierCommandIsReported) {

	HostBuffer storage { device(), wordCount * sizeof(u32), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT };
	HostBuffer target { device(), wordCount * sizeof(u32), VK_BUFFER_USAGE_TRANSFER_DST_BIT };

	const auto expected = validation().expect("SYNC-HAZARD-READ-AFTER-WRITE");
	orderedCopy(*this, false, storage, target);

	const auto errors = expected.messages();
	String joined {};
	for (const auto& m : validation().messages()) { joined.append(m).append(" | "); }

	EXPECT_TRUE(std::ranges::any_of(errors, [](ref<const String> m_) { return m_.contains("SYNC-HAZARD-READ-AFTER-WRITE"); })) << joined;
}

TEST_F(Commands, IndirectDispatchCountWritesEveryWord) {

	HostBuffer storage { device(), wordCount * sizeof(u32), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT };
	std::ranges::fill(storage.words(), 0uL);

	HostBuffer args { device(), sizeof(vk::DispatchIndirectCommand), VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT };
	args.words()[0] = wordCount;
	args.words()[1] = 1uL;
	args.words()[2] = 1uL;

	ComputeRig rig { device(), storage.buffer.buffer };
	RenderCommandBuffer cmd {};
	cmd.begin();
	rig.bind(cmd);
	cmd.dispatchIndirect(IndirectBufferView::forDispatch(args.buffer, 0uLL));
	cmd.end();
	run(device(), cmd);

	for (const auto word : storage.words()) {
		ASSERT_EQ(word, written);
	}
}

TEST_F(Commands, ImageBarrierTransitionsClearThenCopy) {

	const math::uivec2 extent { 8uL, 4uL };
	FunctionTarget target { device(), extent };
	const auto image = target.texture()->buffer().image();

	HostBuffer out { device(), extent.x * extent.y * 4uL * sizeof(f32), VK_BUFFER_USAGE_TRANSFER_DST_BIT };
	std::ranges::fill(out.words(), 0uL);

	const auto range = vk::ImageSubresourceRange { vk::ImageAspectFlagBits::eColor, 0uL, 1uL, 0uL, 1uL };
	const auto transition = [&](
		const vk::ImageLayout from_, const vk::ImageLayout to_, const vk::PipelineStageFlags2 srcStage_,
		const vk::AccessFlags2 srcAccess_, const vk::PipelineStageFlags2 dstStage_, const vk::AccessFlags2 dstAccess_
	) {
		BarrierInfo barriers {};
		barriers.images.push_back(
			vk::ImageMemoryBarrier2 {
				srcStage_, srcAccess_, dstStage_, dstAccess_, from_, to_, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, image, range
			}
		);
		return barriers;
	};

	RenderCommandBuffer cmd {};
	cmd.begin();
	cmd.barrier(
		transition(
			vk::ImageLayout::eUndefined, vk::ImageLayout::eTransferDstOptimal, vk::PipelineStageFlagBits2::eNone, vk::AccessFlagBits2::eNone,
			vk::PipelineStageFlagBits2::eClear, vk::AccessFlagBits2::eTransferWrite
		)
	);
	cmd.lambda(
		[&](ref<engine::accel::AccelCommandBuffer> c_) {
			const auto color = vk::ClearColorValue { std::array<f32, 4> { 0.25F, 0.5F, 0.75F, 1.F } };
			c_.vkCommandBuffer().clearColorImage(image, vk::ImageLayout::eTransferDstOptimal, &color, 1uL, &range);
		}
	);
	cmd.barrier(
		transition(
			vk::ImageLayout::eTransferDstOptimal, vk::ImageLayout::eTransferSrcOptimal, vk::PipelineStageFlagBits2::eClear,
			vk::AccessFlagBits2::eTransferWrite, vk::PipelineStageFlagBits2::eCopy, vk::AccessFlagBits2::eTransferRead
		)
	);
	cmd.lambda(
		[&](ref<engine::accel::AccelCommandBuffer> c_) {
			const auto region = vk::BufferImageCopy {
				0uLL, 0uL, 0uL, vk::ImageSubresourceLayers { vk::ImageAspectFlagBits::eColor, 0uL, 0uL, 1uL },
				vk::Offset3D { 0L, 0L, 0L }, vk::Extent3D { extent.x, extent.y, 1uL }
			};
			c_.vkCommandBuffer().copyImageToBuffer(image, vk::ImageLayout::eTransferSrcOptimal, out.buffer.buffer, region);
		}
	);
	cmd.end();
	run(device(), cmd);

	const auto texels = std::span<const f32> { reinterpret_cast<const f32*>(out.words().data()), out.words().size() };
	for (auto i = 0uz; i < texels.size(); i += 4uz) {
		ASSERT_EQ(texels[i + 0], 0.25F);
		ASSERT_EQ(texels[i + 1], 0.5F);
		ASSERT_EQ(texels[i + 2], 0.75F);
		ASSERT_EQ(texels[i + 3], 1.F);
	}
}

namespace {
	void dispatchThenCopy(ref<Commands> test_, const bool withBarrier_, ref<const HostBuffer> storage_, ref<const HostBuffer> target_) {
		ComputeRig rig { test_.device(), storage_.buffer.buffer };
		RenderCommandBuffer cmd {};
		cmd.begin();
		rig.bind(cmd);
		cmd.dispatch(wordCount, 1uL, 1uL);
		if (withBarrier_) {
			BarrierInfo barriers {};
			barriers.buffers.push_back(
				vk::BufferMemoryBarrier2 {
					vk::PipelineStageFlagBits2::eComputeShader, vk::AccessFlagBits2::eShaderStorageWrite,
					vk::PipelineStageFlagBits2::eCopy, vk::AccessFlagBits2::eTransferRead,
					VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, storage_.buffer.buffer, 0uLL, VK_WHOLE_SIZE
				}
			);
			cmd.barrier(std::move(barriers));
		}

		cmd.lambda(
			[&](ref<engine::accel::AccelCommandBuffer> c_) {
				c_.vkCommandBuffer().copyBuffer(
					storage_.buffer.buffer, target_.buffer.buffer, vk::BufferCopy { 0uLL, 0uLL, wordCount * sizeof(u32) }
				);
			}
		);
		cmd.end();
		run(test_.device(), cmd);
	}
}

TEST_F(Commands, BarrierCommandOrdersComputeThenCopy) {

	HostBuffer storage { device(), wordCount * sizeof(u32), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT };
	HostBuffer target { device(), wordCount * sizeof(u32), VK_BUFFER_USAGE_TRANSFER_DST_BIT };
	std::ranges::fill(storage.words(), 0uL);
	std::ranges::fill(target.words(), 0uL);

	dispatchThenCopy(*this, true, storage, target);

	for (const auto word : target.words()) {
		ASSERT_EQ(word, written);
	}
}

TEST_F(Commands, MissingBarrierAfterComputeIsReported) {

	// shortcut: syncval heuristic does not check dispatch->dispatch WAW (fill->dispatch and dispatch->copy are reported), add a dispatch pair test if a layer update covers it

	HostBuffer storage { device(), wordCount * sizeof(u32), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT };
	HostBuffer target { device(), wordCount * sizeof(u32), VK_BUFFER_USAGE_TRANSFER_DST_BIT };

	const auto expected = validation().expect("SYNC-HAZARD-READ-AFTER-WRITE");
	dispatchThenCopy(*this, false, storage, target);

	EXPECT_TRUE(std::ranges::any_of(expected.messages(), [](ref<const String> m_) { return m_.contains("SYNC-HAZARD-READ-AFTER-WRITE"); }));
}

TEST_F(Commands, BindComputePipelineRecordsBoundState) {

	HostBuffer storage { device(), wordCount * sizeof(u32), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT };
	std::ranges::fill(storage.words(), 0uL);

	ComputeRig rig { device(), storage.buffer.buffer };
	vk::PipelineBindPoint bindPoint = vk::PipelineBindPoint::eGraphics;
	vk::PipelineLayout boundLayout {};

	RenderCommandBuffer cmd {};
	cmd.begin();
	cmd.bindComputePipeline(clone(rig.compute).into<engine::accel::ComputePipeline>());
	cmd.lambda(
		[&](ref<engine::accel::AccelCommandBuffer> c_) {
			bindPoint = c_._pipelineBindPoint;
			boundLayout = c_._pipelineLayout;
		}
	);
	cmd.end();
	run(device(), cmd);

	EXPECT_EQ(bindPoint, vk::PipelineBindPoint::eCompute);
	EXPECT_EQ(boundLayout, rig.layout);
}

TEST_F(Commands, BindDescriptorSpanBindsTheSet) {

	HostBuffer storage { device(), wordCount * sizeof(u32), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT };
	std::ranges::fill(storage.words(), 0uL);

	ComputeRig rig { device(), storage.buffer.buffer };

	RenderCommandBuffer cmd {};
	cmd.begin();
	cmd.bindComputePipeline(clone(rig.compute).into<engine::accel::ComputePipeline>());
	cmd.lambda(
		[set = rig.set](ref<engine::accel::AccelCommandBuffer> c_) {
			c_.bindDescriptor(std::span<const vk::DescriptorSet> { &set, 1uz });
		}
	);
	cmd.dispatch(wordCount, 1uL, 1uL);
	cmd.end();
	run(device(), cmd);

	for (const auto word : storage.words()) {
		ASSERT_EQ(word, written);
	}
}

TEST_F(Commands, DrawIndirectRecordsAndExecutes) {

	HostBuffer args { device(), sizeof(vk::DrawIndirectCommand), VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT };
	args.words()[0] = 3uL;
	args.words()[1] = 1uL;
	args.words()[2] = 0uL;
	args.words()[3] = 0uL;

	DrawRig rig { device() };
	RenderCommandBuffer cmd {};
	cmd.begin();
	cmd.bindGraphicsPipeline(clone(rig.graphics).into<engine::accel::GraphicsPipeline>());
	cmd.beginRendering(RenderingInfo {
		.area = vk::Rect2D { { 0L, 0L }, { 8uL, 8uL } }
	});
	cmd.drawIndirect(IndirectBufferView::forDraw(args.buffer, 0uLL, 1uL));
	cmd.endRendering();
	cmd.end();

	ptr<const DrawDispatchIndirectRCmd> recorded = nullptr;
	for (auto node = cmd.root(); node != nullptr; node = node->next) {
		if (node->kind == engine::render::cmd::indexOf<DrawDispatchIndirectRCmd, engine::render::cmd::CommandSet>) {
			recorded = static_cast<ptr<const DrawDispatchIndirectRCmd>>(node.get());
		}
	}

	ASSERT_NE(recorded, nullptr);
	EXPECT_EQ(recorded->view.buffer, args.buffer.buffer);
	EXPECT_EQ(recorded->view.offset, 0uLL);
	EXPECT_EQ(recorded->view.count, 1uL);
	EXPECT_EQ(recorded->view.stride, IndirectBufferView::drawCommandSize);
	EXPECT_FALSE(recorded->indexedPrimitive);

	// Translation and execution must be validation-clean, which GpuTest enforces
	recordWithView(device(), cmd, VK_NULL_HANDLE);
}

TEST_F(Commands, DrawIndexedIndirectRecordsAndExecutes) {

	HostBuffer args { device(), sizeof(vk::DrawIndexedIndirectCommand), VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT };
	args.words()[0] = 3uL;
	args.words()[1] = 1uL;
	args.words()[2] = 0uL;
	args.words()[3] = 0uL;
	args.words()[4] = 0uL;

	HostBuffer indices { device(), 3uz * sizeof(u32), VK_BUFFER_USAGE_INDEX_BUFFER_BIT };
	indices.words()[0] = 0uL;
	indices.words()[1] = 1uL;
	indices.words()[2] = 2uL;

	DrawRig rig { device() };
	RenderCommandBuffer cmd {};
	cmd.begin();
	cmd.bindGraphicsPipeline(clone(rig.graphics).into<engine::accel::GraphicsPipeline>());
	cmd.beginRendering(RenderingInfo {
		.area = vk::Rect2D { { 0L, 0L }, { 8uL, 8uL } }
	});
	cmd.lambda(
		[buffer = indices.buffer.buffer](ref<engine::accel::AccelCommandBuffer> c_) {
			c_.vkCommandBuffer().bindIndexBuffer(buffer, 0uLL, vk::IndexType::eUint32);
		}
	);
	cmd.drawIndexedIndirect(IndirectBufferView::forDrawIndexed(args.buffer, 0uLL, 1uL));
	cmd.endRendering();
	cmd.end();

	ptr<const DrawDispatchIndirectRCmd> recorded = nullptr;
	for (auto node = cmd.root(); node != nullptr; node = node->next) {
		if (node->kind == engine::render::cmd::indexOf<DrawDispatchIndirectRCmd, engine::render::cmd::CommandSet>) {
			recorded = static_cast<ptr<const DrawDispatchIndirectRCmd>>(node.get());
		}
	}

	ASSERT_NE(recorded, nullptr);
	EXPECT_EQ(recorded->view.buffer, args.buffer.buffer);
	EXPECT_EQ(recorded->view.offset, 0uLL);
	EXPECT_EQ(recorded->view.count, 1uL);
	EXPECT_TRUE(recorded->indexedPrimitive);
	EXPECT_EQ(recorded->view.stride, IndirectBufferView::drawIndexedCommandSize);
	EXPECT_EQ(recorded->view.commandSize, IndirectBufferView::drawIndexedCommandSize);

	// Translation and execution must be validation-clean, which GpuTest enforces
	recordWithView(device(), cmd, VK_NULL_HANDLE);
}

namespace {
	class CommandGpu :
		public ExecutorGpu {};

	constexpr rg::TargetExtent graphTarget { math::uivec3 { 256, 256, 1 } };

	// shortcut: precompiled fullscreen triangle (`gl_VertexIndex` bits) and `color = vec4(0, 1, 0, 1)`; regenerate with glslc if the shaders change
	inline constexpr static std::array<u32, 213> triangleVertSpirv {
		0x07230203, 0x00010600, 0x000d000b, 0x0000002c, 0x00000000, 0x00020011,
		0x00000001, 0x0006000b, 0x00000001, 0x4c534c47, 0x6474732e, 0x3035342e,
		0x00000000, 0x0003000e, 0x00000000, 0x00000001, 0x0007000f, 0x00000000,
		0x00000004, 0x6e69616d, 0x00000000, 0x0000000c, 0x0000001d, 0x00040047,
		0x0000000c, 0x0000000b, 0x0000002a, 0x00030047, 0x0000001b, 0x00000002,
		0x00050048, 0x0000001b, 0x00000000, 0x0000000b, 0x00000000, 0x00050048,
		0x0000001b, 0x00000001, 0x0000000b, 0x00000001, 0x00050048, 0x0000001b,
		0x00000002, 0x0000000b, 0x00000003, 0x00050048, 0x0000001b, 0x00000003,
		0x0000000b, 0x00000004, 0x00020013, 0x00000002, 0x00030021, 0x00000003,
		0x00000002, 0x00030016, 0x00000006, 0x00000020, 0x00040017, 0x00000007,
		0x00000006, 0x00000002, 0x00040015, 0x0000000a, 0x00000020, 0x00000001,
		0x00040020, 0x0000000b, 0x00000001, 0x0000000a, 0x0004003b, 0x0000000b,
		0x0000000c, 0x00000001, 0x0004002b, 0x0000000a, 0x0000000e, 0x00000001,
		0x0004002b, 0x0000000a, 0x00000010, 0x00000002, 0x00040017, 0x00000017,
		0x00000006, 0x00000004, 0x00040015, 0x00000018, 0x00000020, 0x00000000,
		0x0004002b, 0x00000018, 0x00000019, 0x00000001, 0x0004001c, 0x0000001a,
		0x00000006, 0x00000019, 0x0006001e, 0x0000001b, 0x00000017, 0x00000006,
		0x0000001a, 0x0000001a, 0x00040020, 0x0000001c, 0x00000003, 0x0000001b,
		0x0004003b, 0x0000001c, 0x0000001d, 0x00000003, 0x0004002b, 0x0000000a,
		0x0000001e, 0x00000000, 0x0004002b, 0x00000006, 0x00000020, 0x40000000,
		0x0004002b, 0x00000006, 0x00000022, 0x3f800000, 0x0004002b, 0x00000006,
		0x00000025, 0x00000000, 0x00040020, 0x00000029, 0x00000003, 0x00000017,
		0x0005002c, 0x00000007, 0x0000002b, 0x00000022, 0x00000022, 0x00050036,
		0x00000002, 0x00000004, 0x00000000, 0x00000003, 0x000200f8, 0x00000005,
		0x0004003d, 0x0000000a, 0x0000000d, 0x0000000c, 0x000500c4, 0x0000000a,
		0x0000000f, 0x0000000d, 0x0000000e, 0x000500c7, 0x0000000a, 0x00000011,
		0x0000000f, 0x00000010, 0x0004006f, 0x00000006, 0x00000012, 0x00000011,
		0x000500c7, 0x0000000a, 0x00000014, 0x0000000d, 0x00000010, 0x0004006f,
		0x00000006, 0x00000015, 0x00000014, 0x00050050, 0x00000007, 0x00000016,
		0x00000012, 0x00000015, 0x0005008e, 0x00000007, 0x00000021, 0x00000016,
		0x00000020, 0x00050083, 0x00000007, 0x00000024, 0x00000021, 0x0000002b,
		0x00050051, 0x00000006, 0x00000026, 0x00000024, 0x00000000, 0x00050051,
		0x00000006, 0x00000027, 0x00000024, 0x00000001, 0x00070050, 0x00000017,
		0x00000028, 0x00000026, 0x00000027, 0x00000025, 0x00000022, 0x00050041,
		0x00000029, 0x0000002a, 0x0000001d, 0x0000001e, 0x0003003e, 0x0000002a,
		0x00000028, 0x000100fd, 0x00010038
	};

	inline constexpr static std::array<u32, 76> greenFragSpirv {
		0x07230203, 0x00010600, 0x000d000b, 0x0000000d, 0x00000000, 0x00020011,
		0x00000001, 0x0006000b, 0x00000001, 0x4c534c47, 0x6474732e, 0x3035342e,
		0x00000000, 0x0003000e, 0x00000000, 0x00000001, 0x0006000f, 0x00000004,
		0x00000004, 0x6e69616d, 0x00000000, 0x00000009, 0x00030010, 0x00000004,
		0x00000007, 0x00040047, 0x00000009, 0x0000001e, 0x00000000, 0x00020013,
		0x00000002, 0x00030021, 0x00000003, 0x00000002, 0x00030016, 0x00000006,
		0x00000020, 0x00040017, 0x00000007, 0x00000006, 0x00000004, 0x00040020,
		0x00000008, 0x00000003, 0x00000007, 0x0004003b, 0x00000008, 0x00000009,
		0x00000003, 0x0004002b, 0x00000006, 0x0000000a, 0x00000000, 0x0004002b,
		0x00000006, 0x0000000b, 0x3f800000, 0x0007002c, 0x00000007, 0x0000000c,
		0x0000000a, 0x0000000b, 0x0000000a, 0x0000000b, 0x00050036, 0x00000002,
		0x00000004, 0x00000000, 0x00000003, 0x000200f8, 0x00000005, 0x0003003e,
		0x00000009, 0x0000000c, 0x000100fd, 0x00010038
	};

	[[nodiscard]] rg::ImageDesc flatImage(const vk::Format format_, const u32 side_) {
		return rg::ImageDesc {
			.format = format_,
			.extent = rg::ExtentRule { .mode = rg::ExtentRule::Mode::eFixed, .fixed = math::uivec3 { side_, side_, 1 }, .scale = 1.F },
			.layers = 1,
			.mips = 1,
			.samples = vk::SampleCountFlagBits::e1,
			.clear = None
		};
	}

	[[nodiscard]] std::array<RenderingAttachment, 1uz> clearInto(const rg::ResourceHandle image_, const std::array<f32, 4> color_) {
		return {
			RenderingAttachment {
				rg::whole(image_), vk::ImageLayout::eColorAttachmentOptimal, vk::AttachmentLoadOp::eClear, vk::AttachmentStoreOp::eStore,
				vk::ClearValue { vk::ClearColorValue { color_ } }
			}
		};
	}

	[[nodiscard]] RenderingInfo infoOf(const std::span<const RenderingAttachment> colors_, const u32 side_) {
		RenderingInfo info {};
		info.colors = colors_;
		info.area = vk::Rect2D { { 0L, 0L }, { side_, side_ } };
		return info;
	}

	/** Solid green over the whole viewport; viewport and scissor are dynamic, as the translator sets them. */
	struct GreenPipeline {
		explicit GreenPipeline(const vk::Device device_, const vk::Format format_) :
			device(device_) {
			vert = device.createShaderModule({ {}, triangleVertSpirv.size() * sizeof(u32), triangleVertSpirv.data() });
			frag = device.createShaderModule({ {}, greenFragSpirv.size() * sizeof(u32), greenFragSpirv.data() });
			layout = device.createPipelineLayout({});

			const auto stages = std::array {
				vk::PipelineShaderStageCreateInfo { {}, vk::ShaderStageFlagBits::eVertex, vert, "main" },
				vk::PipelineShaderStageCreateInfo { {}, vk::ShaderStageFlagBits::eFragment, frag, "main" }
			};
			const vk::PipelineVertexInputStateCreateInfo vertexInput {};
			const vk::PipelineInputAssemblyStateCreateInfo assembly { {}, vk::PrimitiveTopology::eTriangleList };
			const vk::PipelineViewportStateCreateInfo viewportState { {}, 1uL, nullptr, 1uL, nullptr };
			const vk::PipelineRasterizationStateCreateInfo raster {
				{}, false, false, vk::PolygonMode::eFill, vk::CullModeFlagBits::eNone, vk::FrontFace::eCounterClockwise, false, 0.F, 0.F, 0.F, 1.F
			};
			const vk::PipelineMultisampleStateCreateInfo multisample { {}, vk::SampleCountFlagBits::e1 };
			const vk::PipelineColorBlendAttachmentState attachment {
				false, vk::BlendFactor::eOne, vk::BlendFactor::eZero, vk::BlendOp::eAdd, vk::BlendFactor::eOne, vk::BlendFactor::eZero,
				vk::BlendOp::eAdd,
				vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG | vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA
			};
			const vk::PipelineColorBlendStateCreateInfo blend { {}, false, vk::LogicOp::eCopy, 1uL, &attachment };
			const auto dynamics = std::array { vk::DynamicState::eViewport, vk::DynamicState::eScissor };
			const vk::PipelineDynamicStateCreateInfo dynamic { {}, static_cast<u32>(dynamics.size()), dynamics.data() };
			const vk::PipelineRenderingCreateInfo rendering { 0uL, 1uL, &format_ };
			vk::GraphicsPipelineCreateInfo info {
				{}, 2uL, stages.data(), &vertexInput, &assembly, nullptr, &viewportState, &raster, &multisample, nullptr, &blend, &dynamic, layout
			};
			info.pNext = &rendering;
			pipeline = device.createGraphicsPipeline({}, info).value;
		}

		~GreenPipeline() {
			device.destroyPipeline(pipeline);
			device.destroyPipelineLayout(layout);
			device.destroyShaderModule(frag);
			device.destroyShaderModule(vert);
		}

		vk::Device device;
		vk::ShaderModule vert;
		vk::ShaderModule frag;
		vk::PipelineLayout layout;
		vk::Pipeline pipeline;
	};
}

TEST_F(CommandGpu, BlitConvertsFormat) {
	constexpr auto side = 4uL;
	constexpr auto bytes = static_cast<u64>(side) * side * 4uLL;

	rg::Declaration decl {};
	rg::BlockBuilder builder { decl };
	const auto src = builder.resource("src", flatImage(vk::Format::eR16G16B16A16Sfloat, side), rg::Lifetime::eTransient, rg::Unwritten::eClear);
	const auto dst = builder.resource("dst", flatImage(vk::Format::eB8G8R8A8Unorm, side), rg::Lifetime::eTransient, rg::Unwritten::eClear);
	const auto staging = builder.resource(
		"staging", rg::BufferDesc { .size = rg::SizeRule { .mode = rg::SizeRule::Mode::eFixed, .bytes = bytes } }, rg::Lifetime::eTransient,
		rg::Unwritten::eClear
	);
	builder.pass<NoBody>("clear").kind(rg::PassKind::eGraphics).writes(src, rg::Access::eColorWrite);
	builder.pass<NoBody>("blit").kind(rg::PassKind::eTransfer).reads(src, rg::Access::eTransferSrc).writes(dst, rg::Access::eTransferDst);
	builder.pass<NoBody>("copy").kind(rg::PassKind::eTransfer).reads(dst, rg::Access::eTransferSrc).writes(staging, rg::Access::eTransferDst);
	builder.pass<NoBody>("readback").kind(rg::PassKind::eTransfer).reads(staging, rg::Access::eTransferSrc);
	auto compiled = compile(std::move(decl));
	ASSERT_EQ(compiled->passes().size(), 4uz);

	rg::DeviceBlockSource blockSource { device() };
	rg::ResourcePool pool { blockSource };
	rg::FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, graphTarget };
	state.activate();
	const auto stagingBuffer = state.resource(staging)->buffer;
	HostBuffer out { device(), bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT };

	LambdaBody clearBody {
		[&](ref<rg::PassContext> c_) {
			const auto colors = clearInto(src, { 1.F, 0.5F, 0.F, 1.F });
			c_.beginRendering(infoOf(colors, side));
			c_.commands().endRendering();
		}
	};
	LambdaBody blitBody { [&](ref<rg::PassContext> c_) { c_.commands().blit(rg::whole(src), rg::whole(dst)); } };
	LambdaBody copyBody { [&](ref<rg::PassContext> c_) { c_.commands().copy(rg::whole(dst), staging, side, side, 1uL); } };
	LambdaBody readbackBody {
		[&](ref<rg::PassContext> c_) {
			c_.commands().lambda(
				[=, target = out.buffer.buffer](ref<engine::accel::AccelCommandBuffer> cmd_) {
					cmd_.vkCommandBuffer().copyBuffer(stagingBuffer, target, vk::BufferCopy { 0uLL, 0uLL, bytes });
				}
			);
		}
	};

	const auto all = std::array<ptr<rg::PassBody>, 4> { &clearBody, &blitBody, &copyBody, &readbackBody };
	std::array<ptr<rg::PassBody>, 4> bodies {};
	for (auto i = 0uz; i < 4uz; ++i) { bodies[i] = all[compiled->passes()[i].index]; }

	rg::CommandPools pools { device() };
	rg::Executor executor { device(), *_scheduler, pools, nullptr, make_uptr<driver::vk::VkRCmdTranslator>() };
	driver::vk::VkTimeline timeline { device()->vkDevice() };
	const auto outcome = runFrame(executor, *compiled, state, timeline, {}, bodies);
	EXPECT_FALSE(outcome.threw);
	timeline.shutdown();
	EXPECT_TRUE(eventually(_finished, _spawned.load()));
	device()->graphicsQueue()->vkQueue().waitIdle();
	ASSERT_TRUE(outcome.finished);

	const auto texels = std::span<const u8> { reinterpret_cast<const u8*>(out.words().data()), bytes };
	constexpr auto expected = std::array<u8, 4> { 0x00, 0x80, 0xFF, 0xFF };
	for (auto i = 0uz; i < texels.size(); ++i) {
		ASSERT_LE(std::abs(static_cast<s32>(texels[i]) - static_cast<s32>(expected[i % 4uz])), 1) << "byte " << i;
	}

	executor.retire(0uL, timeline);
	EXPECT_TRUE(validation().messages().empty());
}

TEST_F(CommandGpu, BlitTargetsTheViewsMip) {
	constexpr auto side = 4uL;
	constexpr auto bytes = static_cast<u64>(side) * side * 4uLL;

	rg::Declaration decl {};
	rg::BlockBuilder builder { decl };
	const auto src = builder.resource("src", flatImage(vk::Format::eR16G16B16A16Sfloat, side), rg::Lifetime::eTransient, rg::Unwritten::eClear);
	// dst is twice as wide with two mips, so its mip 1 matches src; a blit to its mip 0 extent would overrun the region
	auto dstDesc = flatImage(vk::Format::eB8G8R8A8Unorm, side * 2uL);
	dstDesc.mips = 2;
	const auto dst = builder.resource("dst", dstDesc, rg::Lifetime::eTransient, rg::Unwritten::eClear);
	auto dstMip = rg::whole(dst);
	dstMip.mips = rg::Range { 1u, 1u };
	const auto staging = builder.resource(
		"staging", rg::BufferDesc { .size = rg::SizeRule { .mode = rg::SizeRule::Mode::eFixed, .bytes = bytes } }, rg::Lifetime::eTransient,
		rg::Unwritten::eClear
	);
	builder.pass<NoBody>("clear").kind(rg::PassKind::eGraphics).writes(src, rg::Access::eColorWrite);
	builder.pass<NoBody>("blit").kind(rg::PassKind::eTransfer).reads(src, rg::Access::eTransferSrc).writes(dstMip, rg::Access::eTransferDst);
	builder.pass<NoBody>("copy").kind(rg::PassKind::eTransfer).reads(dstMip, rg::Access::eTransferSrc).writes(staging, rg::Access::eTransferDst);
	builder.pass<NoBody>("readback").kind(rg::PassKind::eTransfer).reads(staging, rg::Access::eTransferSrc);
	auto compiled = compile(std::move(decl));
	ASSERT_EQ(compiled->passes().size(), 4uz);

	rg::DeviceBlockSource blockSource { device() };
	rg::ResourcePool pool { blockSource };
	rg::FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, graphTarget };
	state.activate();
	const auto stagingBuffer = state.resource(staging)->buffer;
	HostBuffer out { device(), bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT };

	LambdaBody clearBody {
		[&](ref<rg::PassContext> c_) {
			const auto colors = clearInto(src, { 1.F, 0.5F, 0.F, 1.F });
			c_.beginRendering(infoOf(colors, side));
			c_.commands().endRendering();
		}
	};
	LambdaBody blitBody { [&](ref<rg::PassContext> c_) { c_.commands().blit(rg::whole(src), dstMip); } };
	LambdaBody copyBody { [&](ref<rg::PassContext> c_) { c_.commands().copy(dstMip, staging, side, side, 1uL); } };
	LambdaBody readbackBody {
		[&](ref<rg::PassContext> c_) {
			c_.commands().lambda(
				[=, target = out.buffer.buffer](ref<engine::accel::AccelCommandBuffer> cmd_) {
					cmd_.vkCommandBuffer().copyBuffer(stagingBuffer, target, vk::BufferCopy { 0uLL, 0uLL, bytes });
				}
			);
		}
	};

	const auto all = std::array<ptr<rg::PassBody>, 4> { &clearBody, &blitBody, &copyBody, &readbackBody };
	std::array<ptr<rg::PassBody>, 4> bodies {};
	for (auto i = 0uz; i < 4uz; ++i) { bodies[i] = all[compiled->passes()[i].index]; }

	rg::CommandPools pools { device() };
	rg::Executor executor { device(), *_scheduler, pools, nullptr, make_uptr<driver::vk::VkRCmdTranslator>() };
	driver::vk::VkTimeline timeline { device()->vkDevice() };
	const auto outcome = runFrame(executor, *compiled, state, timeline, {}, bodies);
	EXPECT_FALSE(outcome.threw);
	timeline.shutdown();
	EXPECT_TRUE(eventually(_finished, _spawned.load()));
	device()->graphicsQueue()->vkQueue().waitIdle();
	ASSERT_TRUE(outcome.finished);

	const auto texels = std::span<const u8> { reinterpret_cast<const u8*>(out.words().data()), bytes };
	constexpr auto expected = std::array<u8, 4> { 0x00, 0x80, 0xFF, 0xFF };
	for (auto i = 0uz; i < texels.size(); ++i) {
		ASSERT_LE(std::abs(static_cast<s32>(texels[i]) - static_cast<s32>(expected[i % 4uz])), 1) << "byte " << i;
	}

	executor.retire(0uL, timeline);
	EXPECT_TRUE(validation().messages().empty());
}

TEST_F(CommandGpu, ScissorClipsClear) {
	constexpr auto side = 8uL;
	constexpr auto bytes = static_cast<u64>(side) * side * 4uLL;
	constexpr auto format = vk::Format::eR8G8B8A8Unorm;

	rg::Declaration decl {};
	rg::BlockBuilder builder { decl };
	const auto color = builder.resource("color", flatImage(format, side), rg::Lifetime::eTransient, rg::Unwritten::eClear);
	const auto staging = builder.resource(
		"staging", rg::BufferDesc { .size = rg::SizeRule { .mode = rg::SizeRule::Mode::eFixed, .bytes = bytes } }, rg::Lifetime::eTransient,
		rg::Unwritten::eClear
	);
	builder.pass<NoBody>("draw").kind(rg::PassKind::eGraphics).writes(color, rg::Access::eColorWrite);
	builder.pass<NoBody>("copy").kind(rg::PassKind::eTransfer).reads(color, rg::Access::eTransferSrc).writes(staging, rg::Access::eTransferDst);
	builder.pass<NoBody>("readback").kind(rg::PassKind::eTransfer).reads(staging, rg::Access::eTransferSrc);
	auto compiled = compile(std::move(decl));
	ASSERT_EQ(compiled->passes().size(), 3uz);

	rg::DeviceBlockSource blockSource { device() };
	rg::ResourcePool pool { blockSource };
	rg::FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, graphTarget };
	state.activate();
	const auto stagingBuffer = state.resource(staging)->buffer;
	HostBuffer out { device(), bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT };
	const GreenPipeline green { device()->vkDevice(), format };

	LambdaBody drawBody {
		[&](ref<rg::PassContext> c_) {
			const auto colors = clearInto(color, { 1.F, 0.F, 0.F, 1.F });
			c_.beginRendering(infoOf(colors, side));
			c_.commands().scissor(vk::Rect2D { { 0L, 0L }, { 4uL, side } });
			c_.commands().lambda(
				[pipeline = green.pipeline](ref<engine::accel::AccelCommandBuffer> cmd_) {
					cmd_.vkCommandBuffer().bindPipeline(vk::PipelineBindPoint::eGraphics, pipeline);
					cmd_.vkCommandBuffer().draw(3uL, 1uL, 0uL, 0uL);
				}
			);
			c_.commands().endRendering();
		}
	};
	LambdaBody copyBody { [&](ref<rg::PassContext> c_) { c_.commands().copy(rg::whole(color), staging, side, side, 1uL); } };
	LambdaBody readbackBody {
		[&](ref<rg::PassContext> c_) {
			c_.commands().lambda(
				[=, target = out.buffer.buffer](ref<engine::accel::AccelCommandBuffer> cmd_) {
					cmd_.vkCommandBuffer().copyBuffer(stagingBuffer, target, vk::BufferCopy { 0uLL, 0uLL, bytes });
				}
			);
		}
	};

	const auto all = std::array<ptr<rg::PassBody>, 3> { &drawBody, &copyBody, &readbackBody };
	std::array<ptr<rg::PassBody>, 3> bodies {};
	for (auto i = 0uz; i < 3uz; ++i) { bodies[i] = all[compiled->passes()[i].index]; }

	rg::CommandPools pools { device() };
	rg::Executor executor { device(), *_scheduler, pools, nullptr, make_uptr<driver::vk::VkRCmdTranslator>() };
	driver::vk::VkTimeline timeline { device()->vkDevice() };
	const auto outcome = runFrame(executor, *compiled, state, timeline, {}, bodies);
	EXPECT_FALSE(outcome.threw);
	timeline.shutdown();
	EXPECT_TRUE(eventually(_finished, _spawned.load()));
	device()->graphicsQueue()->vkQueue().waitIdle();
	ASSERT_TRUE(outcome.finished);

	// RGBA8 little endian: red 0xFF0000FF, green 0xFF00FF00
	const auto words = out.words();
	for (u32 y = 0uL; y < side; ++y) {
		ASSERT_EQ(words[y * side + 1uL], 0xFF00FF00uL) << "drawn column, row " << y;
		ASSERT_EQ(words[y * side + 5uL], 0xFF0000FFuL) << "clipped column, row " << y;
	}

	executor.retire(0uL, timeline);
	EXPECT_TRUE(validation().messages().empty());
}

TEST_F(CommandGpu, FillBufferZeroesRangeAndKeepsNeighbours) {
	constexpr auto bytes = 64uLL;

	rg::Declaration decl {};
	rg::BlockBuilder builder { decl };
	const auto outHandle = builder.import(
		"out", rg::BufferDesc { .size = rg::SizeRule { .mode = rg::SizeRule::Mode::eFixed, .bytes = bytes } },
		rg::RestingState { vk::ImageLayout::eUndefined, rg::Access::eHostRead }
	);
	builder.pass<NoBody>("fill").kind(rg::PassKind::eTransfer).writes(outHandle, rg::Access::eTransferDst);
	auto compiled = compile(std::move(decl));
	ASSERT_EQ(compiled->passes().size(), 1uz);

	rg::DeviceBlockSource blockSource { device() };
	rg::ResourcePool pool { blockSource };
	rg::FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, graphTarget };
	state.activate();
	HostBuffer out { device(), bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT };
	std::ranges::fill(out.words(), 0uL);

	LambdaBody fillBody {
		[&](ref<rg::PassContext> c_) {
			c_.commands().fillBuffer(outHandle, 0uLL, bytes, 0xA5A5A5A5uL);
			const auto barriers = std::array {
				vk::BufferMemoryBarrier2 {
					vk::PipelineStageFlagBits2::eClear, vk::AccessFlagBits2::eTransferWrite,
					vk::PipelineStageFlagBits2::eClear, vk::AccessFlagBits2::eTransferWrite,
					VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, vk::Buffer { out.buffer.buffer }, 0uLL, VK_WHOLE_SIZE
				}
			};
			c_.commands().barrier(std::span<const vk::ImageMemoryBarrier2> {}, std::span<const vk::BufferMemoryBarrier2> { barriers });
			c_.commands().fillBuffer(outHandle, 16uLL, 32uLL, 0uL);
		}
	};
	const auto bodies = std::array<ptr<rg::PassBody>, 1> { &fillBody };

	const rg::Executor::ResolveFn resolve = [&](const rg::ResourceHandle handle_) -> Opt<rg::DeviceResource> {
		if (handle_ != outHandle) {
			return {};
		}

		return SomeVal<rg::DeviceResource>(rg::DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { out.buffer.buffer }, .size = bytes });
	};

	rg::CommandPools pools { device() };
	rg::Executor executor { device(), *_scheduler, pools, nullptr, make_uptr<driver::vk::VkRCmdTranslator>() };
	driver::vk::VkTimeline timeline { device()->vkDevice() };
	awaitOnFiber(
		[&] {
			const auto value = executor.execute(*compiled, state, 0uL, {}, bodies, timeline, 0uLL, {}, resolve);
			timeline.waitable(value)->wait();
			executor.retire(0uL, timeline);
		}
	);

	const auto words = out.words();
	for (u32 idx = 0uL; idx < bytes / sizeof(u32); ++idx) {
		ASSERT_EQ(words[idx], idx >= 4uL && idx < 12uL ? 0uL : 0xA5A5A5A5uL) << "word " << idx;
	}

	timeline.shutdown();
	EXPECT_TRUE(validation().messages().empty());
}

namespace {
	// GLSL source: #version 450, GL_EXT_samplerless_texture_functions, local_size_x = 1, texture2D textures[4] at set 0 binding 0, writeonly buffer Out { vec4 sum; } at binding 1, main sums texelFetch(textures[0..3], ivec2(0), 0) into outBuf.sum.
	// shortcut: precompiled glslc output of a compute shader that texelFetches textures[0..3] (constant indices, set 0 binding 0, texture2D[4]) into a storage buffer (binding 1); regenerate with glslc if it changes
	constexpr std::array<u32, 313> arraySpirv {
		0x07230203, 0x00010000, 0x000d000b, 0x0000002d, 0x00000000, 0x00020011, 0x00000001, 0x0006000b,
		0x00000001, 0x4c534c47, 0x6474732e, 0x3035342e, 0x00000000, 0x0003000e, 0x00000000, 0x00000001,
		0x0005000f, 0x00000005, 0x00000004, 0x6e69616d, 0x00000000, 0x00060010, 0x00000004, 0x00000011,
		0x00000001, 0x00000001, 0x00000001, 0x00030003, 0x00000002, 0x000001c2, 0x000b0004, 0x455f4c47,
		0x735f5458, 0x6c706d61, 0x656c7265, 0x745f7373, 0x75747865, 0x665f6572, 0x74636e75, 0x736e6f69,
		0x00000000, 0x000a0004, 0x475f4c47, 0x4c474f4f, 0x70635f45, 0x74735f70, 0x5f656c79, 0x656e696c,
		0x7269645f, 0x69746365, 0x00006576, 0x00080004, 0x475f4c47, 0x4c474f4f, 0x6e695f45, 0x64756c63,
		0x69645f65, 0x74636572, 0x00657669, 0x00040005, 0x00000004, 0x6e69616d, 0x00000000, 0x00030005,
		0x00000008, 0x0074754f, 0x00040006, 0x00000008, 0x00000000, 0x006d7573, 0x00040005, 0x0000000a,
		0x4274756f, 0x00006675, 0x00050005, 0x00000012, 0x74786574, 0x73657275, 0x00000000, 0x00030047,
		0x00000008, 0x00000003, 0x00040048, 0x00000008, 0x00000000, 0x00000019, 0x00050048, 0x00000008,
		0x00000000, 0x00000023, 0x00000000, 0x00030047, 0x0000000a, 0x00000019, 0x00040047, 0x0000000a,
		0x00000021, 0x00000001, 0x00040047, 0x0000000a, 0x00000022, 0x00000000, 0x00040047, 0x00000012,
		0x00000021, 0x00000000, 0x00040047, 0x00000012, 0x00000022, 0x00000000, 0x00040047, 0x0000002c,
		0x0000000b, 0x00000019, 0x00020013, 0x00000002, 0x00030021, 0x00000003, 0x00000002, 0x00030016,
		0x00000006, 0x00000020, 0x00040017, 0x00000007, 0x00000006, 0x00000004, 0x0003001e, 0x00000008,
		0x00000007, 0x00040020, 0x00000009, 0x00000002, 0x00000008, 0x0004003b, 0x00000009, 0x0000000a,
		0x00000002, 0x00040015, 0x0000000b, 0x00000020, 0x00000001, 0x0004002b, 0x0000000b, 0x0000000c,
		0x00000000, 0x00090019, 0x0000000d, 0x00000006, 0x00000001, 0x00000000, 0x00000000, 0x00000000,
		0x00000001, 0x00000000, 0x00040015, 0x0000000e, 0x00000020, 0x00000000, 0x0004002b, 0x0000000e,
		0x0000000f, 0x00000004, 0x0004001c, 0x00000010, 0x0000000d, 0x0000000f, 0x00040020, 0x00000011,
		0x00000000, 0x00000010, 0x0004003b, 0x00000011, 0x00000012, 0x00000000, 0x00040020, 0x00000013,
		0x00000000, 0x0000000d, 0x00040017, 0x00000016, 0x0000000b, 0x00000002, 0x0005002c, 0x00000016,
		0x00000017, 0x0000000c, 0x0000000c, 0x0004002b, 0x0000000b, 0x00000019, 0x00000001, 0x0004002b,
		0x0000000b, 0x0000001e, 0x00000002, 0x0004002b, 0x0000000b, 0x00000023, 0x00000003, 0x00040020,
		0x00000028, 0x00000002, 0x00000007, 0x00040017, 0x0000002a, 0x0000000e, 0x00000003, 0x0004002b,
		0x0000000e, 0x0000002b, 0x00000001, 0x0006002c, 0x0000002a, 0x0000002c, 0x0000002b, 0x0000002b,
		0x0000002b, 0x00050036, 0x00000002, 0x00000004, 0x00000000, 0x00000003, 0x000200f8, 0x00000005,
		0x00050041, 0x00000013, 0x00000014, 0x00000012, 0x0000000c, 0x0004003d, 0x0000000d, 0x00000015,
		0x00000014, 0x0007005f, 0x00000007, 0x00000018, 0x00000015, 0x00000017, 0x00000002, 0x0000000c,
		0x00050041, 0x00000013, 0x0000001a, 0x00000012, 0x00000019, 0x0004003d, 0x0000000d, 0x0000001b,
		0x0000001a, 0x0007005f, 0x00000007, 0x0000001c, 0x0000001b, 0x00000017, 0x00000002, 0x0000000c,
		0x00050081, 0x00000007, 0x0000001d, 0x00000018, 0x0000001c, 0x00050041, 0x00000013, 0x0000001f,
		0x00000012, 0x0000001e, 0x0004003d, 0x0000000d, 0x00000020, 0x0000001f, 0x0007005f, 0x00000007,
		0x00000021, 0x00000020, 0x00000017, 0x00000002, 0x0000000c, 0x00050081, 0x00000007, 0x00000022,
		0x0000001d, 0x00000021, 0x00050041, 0x00000013, 0x00000024, 0x00000012, 0x00000023, 0x0004003d,
		0x0000000d, 0x00000025, 0x00000024, 0x0007005f, 0x00000007, 0x00000026, 0x00000025, 0x00000017,
		0x00000002, 0x0000000c, 0x00050081, 0x00000007, 0x00000027, 0x00000022, 0x00000026, 0x00050041,
		0x00000028, 0x00000029, 0x0000000a, 0x0000000c, 0x0003003e, 0x00000029, 0x00000027, 0x000100fd,
		0x00010038
	};

	// shortcut: same as arraySpirv with texture2D[20], summing textures[0], [17], [18], [19]; source:
	//   layout(set = 0, binding = 0) uniform texture2D textures[20]; (rest as above, indices 0, 17, 18, 19)
	constexpr std::array<u32, 313> wideArraySpirv {
		0x07230203, 0x00010000, 0x000d000b, 0x0000002d, 0x00000000, 0x00020011, 0x00000001, 0x0006000b,
		0x00000001, 0x4c534c47, 0x6474732e, 0x3035342e, 0x00000000, 0x0003000e, 0x00000000, 0x00000001,
		0x0005000f, 0x00000005, 0x00000004, 0x6e69616d, 0x00000000, 0x00060010, 0x00000004, 0x00000011,
		0x00000001, 0x00000001, 0x00000001, 0x00030003, 0x00000002, 0x000001c2, 0x000b0004, 0x455f4c47,
		0x735f5458, 0x6c706d61, 0x656c7265, 0x745f7373, 0x75747865, 0x665f6572, 0x74636e75, 0x736e6f69,
		0x00000000, 0x000a0004, 0x475f4c47, 0x4c474f4f, 0x70635f45, 0x74735f70, 0x5f656c79, 0x656e696c,
		0x7269645f, 0x69746365, 0x00006576, 0x00080004, 0x475f4c47, 0x4c474f4f, 0x6e695f45, 0x64756c63,
		0x69645f65, 0x74636572, 0x00657669, 0x00040005, 0x00000004, 0x6e69616d, 0x00000000, 0x00030005,
		0x00000008, 0x0074754f, 0x00040006, 0x00000008, 0x00000000, 0x006d7573, 0x00040005, 0x0000000a,
		0x4274756f, 0x00006675, 0x00050005, 0x00000012, 0x74786574, 0x73657275, 0x00000000, 0x00030047,
		0x00000008, 0x00000003, 0x00040048, 0x00000008, 0x00000000, 0x00000019, 0x00050048, 0x00000008,
		0x00000000, 0x00000023, 0x00000000, 0x00030047, 0x0000000a, 0x00000019, 0x00040047, 0x0000000a,
		0x00000021, 0x00000001, 0x00040047, 0x0000000a, 0x00000022, 0x00000000, 0x00040047, 0x00000012,
		0x00000021, 0x00000000, 0x00040047, 0x00000012, 0x00000022, 0x00000000, 0x00040047, 0x0000002c,
		0x0000000b, 0x00000019, 0x00020013, 0x00000002, 0x00030021, 0x00000003, 0x00000002, 0x00030016,
		0x00000006, 0x00000020, 0x00040017, 0x00000007, 0x00000006, 0x00000004, 0x0003001e, 0x00000008,
		0x00000007, 0x00040020, 0x00000009, 0x00000002, 0x00000008, 0x0004003b, 0x00000009, 0x0000000a,
		0x00000002, 0x00040015, 0x0000000b, 0x00000020, 0x00000001, 0x0004002b, 0x0000000b, 0x0000000c,
		0x00000000, 0x00090019, 0x0000000d, 0x00000006, 0x00000001, 0x00000000, 0x00000000, 0x00000000,
		0x00000001, 0x00000000, 0x00040015, 0x0000000e, 0x00000020, 0x00000000, 0x0004002b, 0x0000000e,
		0x0000000f, 0x00000014, 0x0004001c, 0x00000010, 0x0000000d, 0x0000000f, 0x00040020, 0x00000011,
		0x00000000, 0x00000010, 0x0004003b, 0x00000011, 0x00000012, 0x00000000, 0x00040020, 0x00000013,
		0x00000000, 0x0000000d, 0x00040017, 0x00000016, 0x0000000b, 0x00000002, 0x0005002c, 0x00000016,
		0x00000017, 0x0000000c, 0x0000000c, 0x0004002b, 0x0000000b, 0x00000019, 0x00000011, 0x0004002b,
		0x0000000b, 0x0000001e, 0x00000012, 0x0004002b, 0x0000000b, 0x00000023, 0x00000013, 0x00040020,
		0x00000028, 0x00000002, 0x00000007, 0x00040017, 0x0000002a, 0x0000000e, 0x00000003, 0x0004002b,
		0x0000000e, 0x0000002b, 0x00000001, 0x0006002c, 0x0000002a, 0x0000002c, 0x0000002b, 0x0000002b,
		0x0000002b, 0x00050036, 0x00000002, 0x00000004, 0x00000000, 0x00000003, 0x000200f8, 0x00000005,
		0x00050041, 0x00000013, 0x00000014, 0x00000012, 0x0000000c, 0x0004003d, 0x0000000d, 0x00000015,
		0x00000014, 0x0007005f, 0x00000007, 0x00000018, 0x00000015, 0x00000017, 0x00000002, 0x0000000c,
		0x00050041, 0x00000013, 0x0000001a, 0x00000012, 0x00000019, 0x0004003d, 0x0000000d, 0x0000001b,
		0x0000001a, 0x0007005f, 0x00000007, 0x0000001c, 0x0000001b, 0x00000017, 0x00000002, 0x0000000c,
		0x00050081, 0x00000007, 0x0000001d, 0x00000018, 0x0000001c, 0x00050041, 0x00000013, 0x0000001f,
		0x00000012, 0x0000001e, 0x0004003d, 0x0000000d, 0x00000020, 0x0000001f, 0x0007005f, 0x00000007,
		0x00000021, 0x00000020, 0x00000017, 0x00000002, 0x0000000c, 0x00050081, 0x00000007, 0x00000022,
		0x0000001d, 0x00000021, 0x00050041, 0x00000013, 0x00000024, 0x00000012, 0x00000023, 0x0004003d,
		0x0000000d, 0x00000025, 0x00000024, 0x0007005f, 0x00000007, 0x00000026, 0x00000025, 0x00000017,
		0x00000002, 0x0000000c, 0x00050081, 0x00000007, 0x00000027, 0x00000022, 0x00000026, 0x00050041,
		0x00000028, 0x00000029, 0x0000000a, 0x0000000c, 0x0003003e, 0x00000029, 0x00000027, 0x000100fd,
		0x00010038
	};

	void bindArrayRig(ref<Commands> test_, const std::span<const u32> spirv_, const u32 count_, const u32 viewCount_) {
		const auto& device = test_.device();
		const auto dev = device->vkDevice();
		const auto module = dev.createShaderModule({ {}, spirv_.size() * sizeof(u32), spirv_.data() });
		const auto bindings = std::array {
			vk::DescriptorSetLayoutBinding { 0uL, vk::DescriptorType::eSampledImage, count_, vk::ShaderStageFlagBits::eCompute },
			vk::DescriptorSetLayoutBinding { 1uL, vk::DescriptorType::eStorageBuffer, 1uL, vk::ShaderStageFlagBits::eCompute }
		};
		const auto setLayout = dev.createDescriptorSetLayout({ {}, static_cast<u32>(bindings.size()), bindings.data() });
		const auto layout = dev.createPipelineLayout({ {}, 1uL, &setLayout });
		const auto pipe = dev.createComputePipeline(
			{}, { {}, vk::PipelineShaderStageCreateInfo { {}, vk::ShaderStageFlagBits::eCompute, module, "main" }, layout }
		).value;

		engine::accel::BindGroup group {};
		group.drvAux = reinterpret_cast<ptr<void>>(static_cast<VkDescriptorSetLayout>(setLayout));
		group.elements.push_back({ String { "gpu-test.textures" }, engine::accel::BindType::eTexture, count_ });
		group.elements.push_back({ String { "gpu-test.out" }, engine::accel::BindType::eStorageBuffer });
		engine::accel::BindLayout bindLayout {};
		bindLayout.groups.push_back(std::move(group));
		auto compute = make_smr<engine::accel::VkComputePipeline>(smr<const engine::accel::AccelerationEffect> {}, nullptr);
		compute->_vkPipeLayout = reinterpret_cast<decltype(compute->_vkPipeLayout)>(static_cast<VkPipelineLayout>(layout));
		compute->_vkPipe = reinterpret_cast<decltype(compute->_vkPipe)>(static_cast<VkPipeline>(pipe));
		compute->setBindingLayout(std::move(bindLayout));

		{
			auto images = std::deque<FlatImage> {};
			auto views = Vector<u64> {};
			for (auto i = 0uL; i < viewCount_; ++i) {
				images.emplace_back(device, std::array { 1.F, 0.F, 0.F, 1.F });
				views.push_back(images.back().view());
			}
			const auto out = std::array<std::byte, 16> {};

			RenderCommandBuffer cmd {};
			cmd.begin();
			cmd.bindComputePipeline(clone(compute).into<engine::accel::ComputePipeline>());
			cmd.bindMaterialImages(StringView { "gpu-test.textures" }, views);
			cmd.bindData(StringView { "gpu-test.out" }, out);
			cmd.dispatch(1uL, 1uL, 1uL);
			cmd.end();
			if (viewCount_ == count_) {
				recordWithView(device, cmd, VK_NULL_HANDLE);
			} else {
				try {
					recordWithView(device, cmd, VK_NULL_HANDLE);
					ADD_FAILURE() << "expected the view count mismatch to throw";
				} catch (const std::runtime_error& error) {
					EXPECT_NE(std::string_view { error.what() }.find(viewCount_ < count_ ? "the array binding has" : "views bound for"), std::string_view::npos);
				}
			}
		}

		dev.destroyPipeline(pipe);
		dev.destroyPipelineLayout(layout);
		dev.destroyDescriptorSetLayout(setLayout);
		dev.destroyShaderModule(module);
		EXPECT_TRUE(test_.validation().messages().empty());
	}
}

TEST_F(Commands, BindMaterialImagesWritesEveryElement) {
	bindArrayRig(*this, arraySpirv, 4uL, 4uL);
}

TEST_F(Commands, BindMaterialImagesBeyondSixteenElements) {
	bindArrayRig(*this, wideArraySpirv, 20uL, 20uL);
}

TEST_F(Commands, BindMaterialImagesRejectsFewerViewsThanTheArray) {
	bindArrayRig(*this, arraySpirv, 4uL, 3uL);
}

TEST_F(Commands, BindMaterialImagesRejectsMoreViewsThanTheArray) {
	bindArrayRig(*this, arraySpirv, 4uL, 5uL);
}

TEST_F(Commands, BindMaterialImagesIgnoresAnEmptySpan) {
	RenderCommandBuffer cmd {};
	cmd.begin();
	cmd.bindMaterialImages(StringView { "gpu-test.textures" }, std::span<const u64> {});

	ASSERT_NE(cmd.root(), nullptr);
	EXPECT_EQ(cmd.root()->next, nullptr);
}
