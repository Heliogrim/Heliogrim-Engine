#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/ExecutorGpu.hpp"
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
	/*
	 * layout(location = 0) out flat uint inst;
	 * void main() {
	 *     const vec2 corners[4] = vec2[](vec2(0, 0), vec2(1, 0), vec2(0, 1), vec2(1, 1));
	 *     const vec2 p = vec2(-1.0 + 0.3 * gl_InstanceIndex, -0.5) + corners[gl_VertexIndex] * vec2(0.6, 1.0);
	 *     gl_Position = vec4(p, 0.9 - 0.15 * gl_InstanceIndex, 1.0);
	 *     inst = gl_InstanceIndex;
	 * }
	 */
	// shortcut: precompiled SPIR-V, regenerate with glslc if the shaders change
	constexpr u32 quadVertSpirv[] {
		0x07230203,0x00010000,0x000d000b,0x00000040,
		0x00000000,0x00020011,0x00000001,0x0006000b,
		0x00000001,0x4c534c47,0x6474732e,0x3035342e,
		0x00000000,0x0003000e,0x00000000,0x00000001,
		0x0009000f,0x00000000,0x00000004,0x6e69616d,
		0x00000000,0x0000000e,0x0000001f,0x0000002e,
		0x0000003d,0x00040047,0x0000000e,0x0000000b,
		0x0000002b,0x00040047,0x0000001f,0x0000000b,
		0x0000002a,0x00030047,0x0000002c,0x00000002,
		0x00050048,0x0000002c,0x00000000,0x0000000b,
		0x00000000,0x00050048,0x0000002c,0x00000001,
		0x0000000b,0x00000001,0x00050048,0x0000002c,
		0x00000002,0x0000000b,0x00000003,0x00050048,
		0x0000002c,0x00000003,0x0000000b,0x00000004,
		0x00030047,0x0000003d,0x0000000e,0x00040047,
		0x0000003d,0x0000001e,0x00000000,0x00020013,
		0x00000002,0x00030021,0x00000003,0x00000002,
		0x00030016,0x00000006,0x00000020,0x00040017,
		0x00000007,0x00000006,0x00000002,0x00040020,
		0x00000008,0x00000007,0x00000007,0x0004002b,
		0x00000006,0x0000000a,0xbf800000,0x0004002b,
		0x00000006,0x0000000b,0x3e99999a,0x00040015,
		0x0000000c,0x00000020,0x00000001,0x00040020,
		0x0000000d,0x00000001,0x0000000c,0x0004003b,
		0x0000000d,0x0000000e,0x00000001,0x0004002b,
		0x00000006,0x00000013,0xbf000000,0x00040015,
		0x00000015,0x00000020,0x00000000,0x0004002b,
		0x00000015,0x00000016,0x00000004,0x0004001c,
		0x00000017,0x00000007,0x00000016,0x0004002b,
		0x00000006,0x00000018,0x00000000,0x0005002c,
		0x00000007,0x00000019,0x00000018,0x00000018,
		0x0004002b,0x00000006,0x0000001a,0x3f800000,
		0x0005002c,0x00000007,0x0000001b,0x0000001a,
		0x00000018,0x0005002c,0x00000007,0x0000001c,
		0x00000018,0x0000001a,0x0005002c,0x00000007,
		0x0000001d,0x0000001a,0x0000001a,0x0007002c,
		0x00000017,0x0000001e,0x00000019,0x0000001b,
		0x0000001c,0x0000001d,0x0004003b,0x0000000d,
		0x0000001f,0x00000001,0x00040020,0x00000021,
		0x00000007,0x00000017,0x0004002b,0x00000006,
		0x00000025,0x3f19999a,0x0005002c,0x00000007,
		0x00000026,0x00000025,0x0000001a,0x00040017,
		0x00000029,0x00000006,0x00000004,0x0004002b,
		0x00000015,0x0000002a,0x00000001,0x0004001c,
		0x0000002b,0x00000006,0x0000002a,0x0006001e,
		0x0000002c,0x00000029,0x00000006,0x0000002b,
		0x0000002b,0x00040020,0x0000002d,0x00000003,
		0x0000002c,0x0004003b,0x0000002d,0x0000002e,
		0x00000003,0x0004002b,0x0000000c,0x0000002f,
		0x00000000,0x0004002b,0x00000006,0x00000031,
		0x3f666666,0x0004002b,0x00000006,0x00000032,
		0x3e19999a,0x00040020,0x0000003a,0x00000003,
		0x00000029,0x00040020,0x0000003c,0x00000003,
		0x00000015,0x0004003b,0x0000003c,0x0000003d,
		0x00000003,0x00050036,0x00000002,0x00000004,
		0x00000000,0x00000003,0x000200f8,0x00000005,
		0x0004003b,0x00000021,0x00000022,0x00000007,
		0x0004003d,0x0000000c,0x0000000f,0x0000000e,
		0x0004006f,0x00000006,0x00000010,0x0000000f,
		0x00050085,0x00000006,0x00000011,0x0000000b,
		0x00000010,0x00050081,0x00000006,0x00000012,
		0x0000000a,0x00000011,0x00050050,0x00000007,
		0x00000014,0x00000012,0x00000013,0x0004003d,
		0x0000000c,0x00000020,0x0000001f,0x0003003e,
		0x00000022,0x0000001e,0x00050041,0x00000008,
		0x00000023,0x00000022,0x00000020,0x0004003d,
		0x00000007,0x00000024,0x00000023,0x00050085,
		0x00000007,0x00000027,0x00000024,0x00000026,
		0x00050081,0x00000007,0x00000028,0x00000014,
		0x00000027,0x00050085,0x00000006,0x00000035,
		0x00000032,0x00000010,0x00050083,0x00000006,
		0x00000036,0x00000031,0x00000035,0x00050051,
		0x00000006,0x00000037,0x00000028,0x00000000,
		0x00050051,0x00000006,0x00000038,0x00000028,
		0x00000001,0x00070050,0x00000029,0x00000039,
		0x00000037,0x00000038,0x00000036,0x0000001a,
		0x00050041,0x0000003a,0x0000003b,0x0000002e,
		0x0000002f,0x0003003e,0x0000003b,0x00000039,
		0x0004007c,0x00000015,0x0000003f,0x0000000f,
		0x0003003e,0x0000003d,0x0000003f,0x000100fd,
		0x00010038,
	};

	/*
	 * layout(location = 0) in flat uint inst;
	 * layout(location = 0) out vec4 color;
	 * void main() { color = vec4(float(inst) / 5.0, 1.0 - float(inst) / 5.0, 0.5, 1.0); }
	 */
	constexpr u32 quadFragSpirv[] {
		0x07230203,0x00010000,0x000d000b,0x00000019,
		0x00000000,0x00020011,0x00000001,0x0006000b,
		0x00000001,0x4c534c47,0x6474732e,0x3035342e,
		0x00000000,0x0003000e,0x00000000,0x00000001,
		0x0007000f,0x00000004,0x00000004,0x6e69616d,
		0x00000000,0x00000009,0x0000000c,0x00030010,
		0x00000004,0x00000007,0x00040047,0x00000009,
		0x0000001e,0x00000000,0x00030047,0x0000000c,
		0x0000000e,0x00040047,0x0000000c,0x0000001e,
		0x00000000,0x00020013,0x00000002,0x00030021,
		0x00000003,0x00000002,0x00030016,0x00000006,
		0x00000020,0x00040017,0x00000007,0x00000006,
		0x00000004,0x00040020,0x00000008,0x00000003,
		0x00000007,0x0004003b,0x00000008,0x00000009,
		0x00000003,0x00040015,0x0000000a,0x00000020,
		0x00000000,0x00040020,0x0000000b,0x00000001,
		0x0000000a,0x0004003b,0x0000000b,0x0000000c,
		0x00000001,0x0004002b,0x00000006,0x00000011,
		0x3f800000,0x0004002b,0x00000006,0x00000016,
		0x3f000000,0x0004002b,0x00000006,0x00000018,
		0x3e4ccccd,0x00050036,0x00000002,0x00000004,
		0x00000000,0x00000003,0x000200f8,0x00000005,
		0x0004003d,0x0000000a,0x0000000d,0x0000000c,
		0x00040070,0x00000006,0x0000000e,0x0000000d,
		0x00050085,0x00000006,0x00000010,0x0000000e,
		0x00000018,0x00050083,0x00000006,0x00000015,
		0x00000011,0x00000010,0x00070050,0x00000007,
		0x00000017,0x00000010,0x00000015,0x00000016,
		0x00000011,0x0003003e,0x00000009,0x00000017,
		0x000100fd,0x00010038,
	};

	constexpr auto side = 32uL;
	constexpr auto pixels = side * side;
	constexpr auto recordCount = 6uL;
	constexpr auto recordStride = 20uL;

	/** Depth-tested quads, one per instance; no vertex input, viewport and scissor dynamic. */
	struct QuadPipeline {
	public:
		explicit QuadPipeline(ref<const sptr<Device>> device_) :
			device(device_->vkDevice()) {
			vert = device.createShaderModule({ {}, sizeof(quadVertSpirv), quadVertSpirv });
			frag = device.createShaderModule({ {}, sizeof(quadFragSpirv), quadFragSpirv });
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
			const vk::PipelineDepthStencilStateCreateInfo depth { {}, true, true, vk::CompareOp::eLess };
			const vk::PipelineColorBlendAttachmentState attachment {
				false, vk::BlendFactor::eOne, vk::BlendFactor::eZero, vk::BlendOp::eAdd, vk::BlendFactor::eOne, vk::BlendFactor::eZero,
				vk::BlendOp::eAdd,
				vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG | vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA
			};
			const vk::PipelineColorBlendStateCreateInfo blend { {}, false, vk::LogicOp::eCopy, 1uL, &attachment };
			const auto dynamics = std::array { vk::DynamicState::eViewport, vk::DynamicState::eScissor };
			const vk::PipelineDynamicStateCreateInfo dynamic { {}, static_cast<u32>(dynamics.size()), dynamics.data() };
			const auto colorFormat = vk::Format::eR8G8B8A8Unorm;
			const vk::PipelineRenderingCreateInfo rendering { 0uL, 1uL, &colorFormat, vk::Format::eD32Sfloat };
			vk::GraphicsPipelineCreateInfo info {
				{}, 2uL, stages.data(), &vertexInput, &assembly, nullptr, &viewportState, &raster, &multisample, &depth, &blend, &dynamic, layout
			};
			info.pNext = &rendering;
			pipeline = device.createGraphicsPipeline({}, info).value;

			// the v2 draw needs a bound engine pipeline; an empty effect binds no sets
			wrapper = make_smr<engine::accel::VkGraphicsPipeline>(smr<const engine::accel::AccelerationEffect> {}, device_);
			wrapper->_vkPipeLayout = reinterpret_cast<decltype(wrapper->_vkPipeLayout)>(static_cast<VkPipelineLayout>(layout));
			wrapper->_vkPipe = reinterpret_cast<decltype(wrapper->_vkPipe)>(static_cast<VkPipeline>(pipeline));
		}

		~QuadPipeline() {
			// the wrapper would destroy the raw handles through the engine device; detach them first
			wrapper->_vkPipe = {};
			wrapper->_vkPipeLayout = {};
			device.destroyPipeline(pipeline);
			device.destroyPipelineLayout(layout);
			device.destroyShaderModule(frag);
			device.destroyShaderModule(vert);
		}

	public:
		vk::Device device;
		vk::ShaderModule vert;
		vk::ShaderModule frag;
		vk::PipelineLayout layout;
		vk::Pipeline pipeline;
		smr<engine::accel::VkGraphicsPipeline> wrapper;
	};

	[[nodiscard]] rg::ImageDesc targetImage(const vk::Format format_) {
		return rg::ImageDesc {
			.format = format_,
			.extent = rg::ExtentRule { .mode = rg::ExtentRule::Mode::eFixed, .fixed = math::uivec3 { side, side, 1 }, .scale = 1.F },
			.layers = 1,
			.mips = 1,
			.samples = vk::SampleCountFlagBits::e1,
			.clear = None
		};
	}

	/** Colour words followed by depth words. */
	using Frame = std::vector<u32>;

	class IndirectCount :
		public ExecutorGpu {
	protected:
		/** Records 0..5 draw one quad each at instance `i`; an empty `counts_` draws the `direct_` records one by one. */
		[[nodiscard]] Frame render(ref<const std::vector<u32>> counts_, const u32 drawCountLimit_, ref<const std::vector<u32>> direct_) {
			HostBuffer records { device(), recordCount * recordStride, VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT };
			for (auto i = 0uL; i < recordCount; ++i) {
				const auto words = records.words().subspan(i * 5uz, 5uz);
				words[0] = 6uL;
				words[1] = 1uL;
				words[2] = 0uL;
				words[3] = 0uL;
				words[4] = i;
			}

			HostBuffer indices { device(), 6uz * sizeof(u32), VK_BUFFER_USAGE_INDEX_BUFFER_BIT };
			std::ranges::copy(std::array<u32, 6> { 0uL, 1uL, 2uL, 2uL, 1uL, 3uL }, indices.words().begin());

			constexpr auto countBytes = 3uz * sizeof(u32);
			rg::Declaration decl {};
			rg::BlockBuilder builder { decl };
			const auto color = builder.resource("color", targetImage(vk::Format::eR8G8B8A8Unorm), rg::Lifetime::eTransient, rg::Unwritten::eClear);
			const auto depth = builder.resource("depth", targetImage(vk::Format::eD32Sfloat), rg::Lifetime::eTransient, rg::Unwritten::eClear);
			const auto counts = builder.resource(
				"counts", rg::BufferDesc { .size = rg::SizeRule { .mode = rg::SizeRule::Mode::eFixed, .bytes = countBytes } }, rg::Lifetime::eTransient,
				rg::Unwritten::eClear
			);
			builder.pass<NoBody>("counts").kind(rg::PassKind::eTransfer).writes(counts, rg::Access::eTransferDst);
			builder.pass<NoBody>("draw").kind(rg::PassKind::eGraphics).reads(counts, rg::Access::eIndirectRead)
				.writes(color, rg::Access::eColorWrite).pass().writes(depth, rg::Access::eDepthWrite);
			builder.pass<NoBody>("copy").kind(rg::PassKind::eTransfer).reads(color, rg::Access::eTransferSrc).reads(depth, rg::Access::eTransferSrc);
			auto compiled = compile(std::move(decl));

			rg::DeviceBlockSource blockSource { device() };
			rg::ResourcePool pool { blockSource };
			constexpr rg::TargetExtent graphTarget { math::uivec3 { 256, 256, 1 } };
			rg::FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, graphTarget };
			state.activate();
			const auto countsBuffer = static_cast<VkBuffer>(state.resource(counts)->buffer);
			const auto colorImage = state.resource(color)->image;
			const auto depthImage = state.resource(depth)->image;

			HostBuffer out { device(), 2uz * pixels * sizeof(u32), VK_BUFFER_USAGE_TRANSFER_DST_BIT };
			const QuadPipeline quads { device() };

			LambdaBody countsBody {
				[&](ref<rg::PassContext> c_) {
					for (auto i = 0uz; i < counts_.size(); ++i) {
						c_.commands().fillBuffer(counts, i * sizeof(u32), sizeof(u32), counts_[i]);
					}
				}
			};
			LambdaBody drawBody {
				[&](ref<rg::PassContext> c_) {
					const auto colors = std::array {
						RenderingAttachment {
							rg::whole(color), vk::ImageLayout::eColorAttachmentOptimal, vk::AttachmentLoadOp::eClear, vk::AttachmentStoreOp::eStore,
							vk::ClearValue { vk::ClearColorValue { std::array { 0.F, 0.F, 0.F, 1.F } } }
						}
					};
					RenderingInfo info {};
					info.colors = colors;
					info.depth = RenderingAttachment {
						rg::whole(depth), vk::ImageLayout::eDepthAttachmentOptimal, vk::AttachmentLoadOp::eClear, vk::AttachmentStoreOp::eStore,
						vk::ClearValue { vk::ClearDepthStencilValue { 1.F, 0uL } }
					};
					info.area = vk::Rect2D { { 0L, 0L }, { side, side } };
					c_.beginRendering(info);
					c_.commands().bindPipeline(quads.wrapper.get());
					c_.commands().lambda(
						[buffer = indices.buffer.buffer](ref<engine::accel::AccelCommandBuffer> cmd_) {
							cmd_.vkCommandBuffer().bindIndexBuffer(buffer, 0uLL, vk::IndexType::eUint32);
						}
					);

					if (counts_.empty()) {
						for (const auto i : direct_) {
							c_.commands().drawIndexedIndirect(
								IndirectBufferView::forDrawIndexed(records.buffer.buffer, recordCount * recordStride, i * recordStride, 1uL)
							);
						}
					} else {
						const auto deviceMax = device()->limits().maxDrawIndirectCount;
						c_.commands().drawIndexedIndirectCount(
							IndirectCountView::forDrawIndexedCount(
								records.buffer.buffer, recordCount * recordStride, 0uLL, recordCount, recordStride,
								countsBuffer, countBytes, 0uLL, drawCountLimit_ == 0uL ? deviceMax : drawCountLimit_, deviceMax
							)
						);
					}

					c_.commands().endRendering();
				}
			};
			LambdaBody copyBody {
				[&](ref<rg::PassContext> c_) {
					c_.commands().lambda(
						[=, target = out.buffer.buffer](ref<engine::accel::AccelCommandBuffer> cmd_) {
							const auto region = [](const vk::ImageAspectFlagBits aspect_, const u64 offset_) {
								return vk::BufferImageCopy { offset_, 0uL, 0uL, { aspect_, 0uL, 0uL, 1uL }, {}, { side, side, 1uL } };
							};
							cmd_.vkCommandBuffer().copyImageToBuffer(
								colorImage, vk::ImageLayout::eTransferSrcOptimal, target, region(vk::ImageAspectFlagBits::eColor, 0uLL)
							);
							cmd_.vkCommandBuffer().copyImageToBuffer(
								depthImage, vk::ImageLayout::eTransferSrcOptimal, target, region(vk::ImageAspectFlagBits::eDepth, pixels * sizeof(u32))
							);
						}
					);
				}
			};

			const auto all = std::array<ptr<rg::PassBody>, 3> { &countsBody, &drawBody, &copyBody };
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
			EXPECT_TRUE(outcome.finished);
			executor.retire(0uL, timeline);
			EXPECT_TRUE(validation().messages().empty());

			const auto words = out.words();
			return Frame { words.begin(), words.end() };
		}
	};

	/** Row 16; instance `i` alone covers columns left of its right neighbour. */
	constexpr auto instanceTwoPixel = 16uL * side + 16uL;
}

TEST_F(IndirectCount, DrawIndexedIndirectCountMatchesDirectDraws) {
	const auto reference = render({}, 0uL, { 0uL, 1uL, 2uL });
	const auto counted = render({ 3uL }, 0uL, {});

	ASSERT_NE(reference[instanceTwoPixel], 0xFF000000uL) << "the reference frame drew nothing";
	EXPECT_EQ(counted, reference);
}

TEST_F(IndirectCount, ForcedSplitMatches) {
	const auto reference = render({}, 0uL, { 0uL, 1uL, 2uL, 4uL });
	const auto split = render({ 2uL, 1uL, 1uL }, 2uL, {});

	ASSERT_NE(reference[instanceTwoPixel], 0xFF000000uL) << "the reference frame drew nothing";
	EXPECT_EQ(split, reference);
}
