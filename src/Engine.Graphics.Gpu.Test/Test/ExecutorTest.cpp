#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/ExecutorGpu.hpp"
#include "../Harness/FlatImage.hpp"
#include "../Harness/GpuTest.hpp"
#include "../Harness/HostBuffer.hpp"

import Engine.Accel.Command;
import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Accel.Pipeline;
import Engine.Common;
import Engine.Core;
import Engine.Driver.Vulkan;
import Engine.Graphics;
import Engine.Graphics.Render.Command;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import Engine.Memory;
import Engine.Scheduler;
import std;

using namespace hg::test::gpu;
using namespace hg::engine::render::graph;
using namespace hg::engine::graphics;
using namespace hg;

namespace {
	constexpr TargetExtent target { math::uivec3 { 256, 256, 1 } };
	inline constexpr static u32 side = 16uL;

	inline constexpr static std::array<u32, 278> fillSpirv = {
		0x07230203, 0x00010600, 0x000d000b, 0x0000002d, 0x00000000, 0x00020011,
		0x00000001, 0x0006000b, 0x00000001, 0x4c534c47, 0x6474732e, 0x3035342e,
		0x00000000, 0x0003000e, 0x00000000, 0x00000001, 0x0007000f, 0x00000005,
		0x00000004, 0x6e69616d, 0x00000000, 0x0000000d, 0x00000015, 0x00060010,
		0x00000004, 0x00000011, 0x00000004, 0x00000004, 0x00000001, 0x00030003,
		0x00000002, 0x000001c2, 0x000a0004, 0x475f4c47, 0x4c474f4f, 0x70635f45,
		0x74735f70, 0x5f656c79, 0x656e696c, 0x7269645f, 0x69746365, 0x00006576,
		0x00080004, 0x475f4c47, 0x4c474f4f, 0x6e695f45, 0x64756c63, 0x69645f65,
		0x74636572, 0x00657669, 0x00040005, 0x00000004, 0x6e69616d, 0x00000000,
		0x00030005, 0x00000009, 0x00000070, 0x00080005, 0x0000000d, 0x475f6c67,
		0x61626f6c, 0x766e496c, 0x7461636f, 0x496e6f69, 0x00000044, 0x00030005,
		0x00000015, 0x00676d69, 0x00040047, 0x0000000d, 0x0000000b, 0x0000001c,
		0x00030047, 0x00000015, 0x00000019, 0x00040047, 0x00000015, 0x00000021,
		0x00000000, 0x00040047, 0x00000015, 0x00000022, 0x00000000, 0x00020013,
		0x00000002, 0x00030021, 0x00000003, 0x00000002, 0x00040015, 0x00000006,
		0x00000020, 0x00000001, 0x00040017, 0x00000007, 0x00000006, 0x00000002,
		0x00040020, 0x00000008, 0x00000007, 0x00000007, 0x00040015, 0x0000000a,
		0x00000020, 0x00000000, 0x00040017, 0x0000000b, 0x0000000a, 0x00000003,
		0x00040020, 0x0000000c, 0x00000001, 0x0000000b, 0x0004003b, 0x0000000c,
		0x0000000d, 0x00000001, 0x00040017, 0x0000000e, 0x0000000a, 0x00000002,
		0x00030016, 0x00000012, 0x00000020, 0x00090019, 0x00000013, 0x00000012,
		0x00000001, 0x00000000, 0x00000000, 0x00000000, 0x00000002, 0x00000004,
		0x00040020, 0x00000014, 0x00000000, 0x00000013, 0x0004003b, 0x00000014,
		0x00000015, 0x00000000, 0x0004002b, 0x0000000a, 0x00000018, 0x00000000,
		0x00040020, 0x00000019, 0x00000007, 0x00000006, 0x0004002b, 0x00000006,
		0x0000001c, 0x00000010, 0x0004002b, 0x00000012, 0x0000001f, 0x437f0000,
		0x0004002b, 0x0000000a, 0x00000021, 0x00000001, 0x0004002b, 0x00000012,
		0x00000027, 0x00000000, 0x0004002b, 0x00000012, 0x00000028, 0x3f800000,
		0x00040017, 0x00000029, 0x00000012, 0x00000004, 0x0004002b, 0x0000000a,
		0x0000002b, 0x00000004, 0x0006002c, 0x0000000b, 0x0000002c, 0x0000002b,
		0x0000002b, 0x00000021, 0x00050036, 0x00000002, 0x00000004, 0x00000000,
		0x00000003, 0x000200f8, 0x00000005, 0x0004003b, 0x00000008, 0x00000009,
		0x00000007, 0x0004003d, 0x0000000b, 0x0000000f, 0x0000000d, 0x0007004f,
		0x0000000e, 0x00000010, 0x0000000f, 0x0000000f, 0x00000000, 0x00000001,
		0x0004007c, 0x00000007, 0x00000011, 0x00000010, 0x0003003e, 0x00000009,
		0x00000011, 0x0004003d, 0x00000013, 0x00000016, 0x00000015, 0x0004003d,
		0x00000007, 0x00000017, 0x00000009, 0x00050041, 0x00000019, 0x0000001a,
		0x00000009, 0x00000018, 0x0004003d, 0x00000006, 0x0000001b, 0x0000001a,
		0x00050084, 0x00000006, 0x0000001d, 0x0000001b, 0x0000001c, 0x0004006f,
		0x00000012, 0x0000001e, 0x0000001d, 0x00050088, 0x00000012, 0x00000020,
		0x0000001e, 0x0000001f, 0x00050041, 0x00000019, 0x00000022, 0x00000009,
		0x00000021, 0x0004003d, 0x00000006, 0x00000023, 0x00000022, 0x00050084,
		0x00000006, 0x00000024, 0x00000023, 0x0000001c, 0x0004006f, 0x00000012,
		0x00000025, 0x00000024, 0x00050088, 0x00000012, 0x00000026, 0x00000025,
		0x0000001f, 0x00070050, 0x00000029, 0x0000002a, 0x00000020, 0x00000026,
		0x00000027, 0x00000028, 0x00040063, 0x00000016, 0x00000017, 0x0000002a,
		0x000100fd, 0x00010038
	};

	inline constexpr static std::array<u32, 302> quadVertSpirv = {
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

	inline constexpr static std::array<u32, 187> quadFragSpirv = {
		0x07230203, 0x00010600, 0x000d000b, 0x0000001a, 0x00000000, 0x00020011,
		0x00000001, 0x0006000b, 0x00000001, 0x4c534c47, 0x6474732e, 0x3035342e,
		0x00000000, 0x0003000e, 0x00000000, 0x00000001, 0x0008000f, 0x00000004,
		0x00000004, 0x6e69616d, 0x00000000, 0x00000009, 0x0000000d, 0x00000010,
		0x00030010, 0x00000004, 0x00000007, 0x00030003, 0x00000002, 0x000001c2,
		0x000a0004, 0x475f4c47, 0x4c474f4f, 0x70635f45, 0x74735f70, 0x5f656c79,
		0x656e696c, 0x7269645f, 0x69746365, 0x00006576, 0x00080004, 0x475f4c47,
		0x4c474f4f, 0x6e695f45, 0x64756c63, 0x69645f65, 0x74636572, 0x00657669,
		0x00040005, 0x00000004, 0x6e69616d, 0x00000000, 0x00040005, 0x00000009,
		0x6f6c6f63, 0x00000072, 0x00030005, 0x0000000d, 0x00786574, 0x00060005,
		0x00000010, 0x465f6c67, 0x43676172, 0x64726f6f, 0x00000000, 0x00040047,
		0x00000009, 0x0000001e, 0x00000000, 0x00040047, 0x0000000d, 0x00000021,
		0x00000000, 0x00040047, 0x0000000d, 0x00000022, 0x00000000, 0x00040047,
		0x00000010, 0x0000000b, 0x0000000f, 0x00020013, 0x00000002, 0x00030021,
		0x00000003, 0x00000002, 0x00030016, 0x00000006, 0x00000020, 0x00040017,
		0x00000007, 0x00000006, 0x00000004, 0x00040020, 0x00000008, 0x00000003,
		0x00000007, 0x0004003b, 0x00000008, 0x00000009, 0x00000003, 0x00090019,
		0x0000000a, 0x00000006, 0x00000001, 0x00000000, 0x00000000, 0x00000000,
		0x00000001, 0x00000000, 0x0003001b, 0x0000000b, 0x0000000a, 0x00040020,
		0x0000000c, 0x00000000, 0x0000000b, 0x0004003b, 0x0000000c, 0x0000000d,
		0x00000000, 0x00040020, 0x0000000f, 0x00000001, 0x00000007, 0x0004003b,
		0x0000000f, 0x00000010, 0x00000001, 0x00040017, 0x00000011, 0x00000006,
		0x00000002, 0x00040015, 0x00000014, 0x00000020, 0x00000001, 0x00040017,
		0x00000015, 0x00000014, 0x00000002, 0x0004002b, 0x00000014, 0x00000017,
		0x00000000, 0x00050036, 0x00000002, 0x00000004, 0x00000000, 0x00000003,
		0x000200f8, 0x00000005, 0x0004003d, 0x0000000b, 0x0000000e, 0x0000000d,
		0x0004003d, 0x00000007, 0x00000012, 0x00000010, 0x0007004f, 0x00000011,
		0x00000013, 0x00000012, 0x00000012, 0x00000000, 0x00000001, 0x0004006e,
		0x00000015, 0x00000016, 0x00000013, 0x00040064, 0x0000000a, 0x00000018,
		0x0000000e, 0x0007005f, 0x00000007, 0x00000019, 0x00000018, 0x00000016,
		0x00000002, 0x00000017, 0x0003003e, 0x00000009, 0x00000019, 0x000100fd,
		0x00010038
	};


	[[nodiscard]] ImageDesc squareImage() {
		return ImageDesc {
			.format = vk::Format::eR8G8B8A8Unorm,
			.extent = ExtentRule { .mode = ExtentRule::Mode::eFixed, .fixed = math::uivec3 { side, side, 1 }, .scale = 1.F },
			.layers = 1,
			.mips = 1,
			.samples = vk::SampleCountFlagBits::e1,
			.clear = None
		};
	}

	// Runs the teardown on every exit path (failed ASSERT, rethrow); `fire` runs it once, early, so validation sees the destroys.
	struct Teardown {
		std::function<void()> fn;

		void fire() {
			if (auto f = std::exchange(fn, nullptr)) {
				f();
			}
		}

		~Teardown() {
			fire();
		}
	};
}

TEST_F(ExecutorGpu, ComputeThenGraphicsReadbackMatches) {
	Declaration decl {};
	BlockBuilder builder { decl };
	const auto storage = builder.resource("storage", squareImage(), Lifetime::eTransient, Unwritten::eClear);
	const auto color = builder.resource("color", squareImage(), Lifetime::eTransient, Unwritten::eClear);
	builder.pass<NoBody>("fill").kind(PassKind::eCompute).writes(storage, Access::eStorageWrite);
	builder.pass<NoBody>("draw").kind(PassKind::eGraphics).reads(storage, Access::eSampled).writes(color, Access::eColorWrite);
	const auto outHandle = builder.import(
		"out",
		BufferDesc { .size = SizeRule { .mode = SizeRule::Mode::eFixed, .bytes = side * side * 4uLL } },
		RestingState { vk::ImageLayout::eUndefined, Access::eHostRead }
	);
	builder.pass<NoBody>("copy").kind(PassKind::eTransfer).reads(color, Access::eTransferSrc).writes(outHandle, Access::eTransferDst);
	auto compiled = compile(std::move(decl));
	ASSERT_EQ(compiled->passes().size(), 3uz);
	ASSERT_EQ(compiled->barriers().frameEnd.buffers.size(), 1uz);
	EXPECT_EQ(compiled->barriers().frameEnd.buffers[0].dstStage, vk::PipelineStageFlagBits2::eHost);
	EXPECT_EQ(compiled->barriers().frameEnd.buffers[0].dstAccess, vk::AccessFlagBits2::eHostRead);
	EXPECT_EQ(compiled->barriers().frameEnd.buffers[0].view.handle, outHandle);
	EXPECT_EQ(compiled->barriers().frameEnd.buffers[0].srcStage, vk::PipelineStageFlagBits2::eTransfer);
	EXPECT_EQ(compiled->barriers().frameEnd.buffers[0].srcAccess, vk::AccessFlagBits2::eTransferWrite);

	DeviceBlockSource source { device() };
	ResourcePool pool { source };
	FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, target };
	state.activate();
	const auto storageImage = state.resource(storage)->image;
	const auto colorImage = state.resource(color)->image;

	auto vkDev = device()->vkDevice();
	const auto subresource = vk::ImageSubresourceRange { vk::ImageAspectFlagBits::eColor, 0uL, 1uL, 0uL, 1uL };
	const auto storageView = vkDev.createImageView(
		{ {}, storageImage, vk::ImageViewType::e2D, vk::Format::eR8G8B8A8Unorm, {}, subresource }
	);
	const auto colorView = vkDev.createImageView(
		{ {}, colorImage, vk::ImageViewType::e2D, vk::Format::eR8G8B8A8Unorm, {}, subresource }
	);
	const auto sampler = vkDev.createSampler(
		vk::SamplerCreateInfo {
			{}, vk::Filter::eNearest, vk::Filter::eNearest, vk::SamplerMipmapMode::eNearest,
			vk::SamplerAddressMode::eClampToEdge, vk::SamplerAddressMode::eClampToEdge, vk::SamplerAddressMode::eClampToEdge
		}
	);

	// compute: storage image
	const auto fillModule = vkDev.createShaderModule({ {}, fillSpirv.size() * sizeof(u32), fillSpirv.data() });
	const vk::DescriptorSetLayoutBinding storageBinding {
		0uL, vk::DescriptorType::eStorageImage, 1uL, vk::ShaderStageFlagBits::eCompute
	};
	const auto storageSetLayout = vkDev.createDescriptorSetLayout({ {}, 1uL, &storageBinding });
	const auto computeLayout = vkDev.createPipelineLayout({ {}, 1uL, &storageSetLayout });
	const auto computePipe = vkDev.createComputePipeline(
		{}, { {}, vk::PipelineShaderStageCreateInfo { {}, vk::ShaderStageFlagBits::eCompute, fillModule, "main" }, computeLayout }
	).value;

	// graphics: sampled image, dynamic rendering
	const auto vertModule = vkDev.createShaderModule({ {}, quadVertSpirv.size() * sizeof(u32), quadVertSpirv.data() });
	const auto fragModule = vkDev.createShaderModule({ {}, quadFragSpirv.size() * sizeof(u32), quadFragSpirv.data() });
	const vk::DescriptorSetLayoutBinding sampledBinding {
		0uL, vk::DescriptorType::eCombinedImageSampler, 1uL, vk::ShaderStageFlagBits::eFragment
	};
	const auto sampledSetLayout = vkDev.createDescriptorSetLayout({ {}, 1uL, &sampledBinding });
	const auto drawLayout = vkDev.createPipelineLayout({ {}, 1uL, &sampledSetLayout });

	const auto stages = std::array {
		vk::PipelineShaderStageCreateInfo { {}, vk::ShaderStageFlagBits::eVertex, vertModule, "main" },
		vk::PipelineShaderStageCreateInfo { {}, vk::ShaderStageFlagBits::eFragment, fragModule, "main" }
	};
	const vk::PipelineVertexInputStateCreateInfo vertexInput {};
	const vk::PipelineInputAssemblyStateCreateInfo assembly { {}, vk::PrimitiveTopology::eTriangleList };
	const vk::Viewport viewport { 0.F, 0.F, static_cast<f32>(side), static_cast<f32>(side), 0.F, 1.F };
	const vk::Rect2D scissor { { 0, 0 }, { side, side } };
	const vk::PipelineViewportStateCreateInfo viewportState { {}, 1uL, &viewport, 1uL, &scissor };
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
	const auto colorFormat = vk::Format::eR8G8B8A8Unorm;
	const vk::PipelineRenderingCreateInfo rendering { 0uL, 1uL, &colorFormat };
	vk::GraphicsPipelineCreateInfo drawInfo {
		{}, 2uL, stages.data(), &vertexInput, &assembly, nullptr, &viewportState, &raster, &multisample, nullptr, &blend, nullptr,
		drawLayout
	};
	drawInfo.pNext = &rendering;
	const auto drawPipe = vkDev.createGraphicsPipeline({}, drawInfo).value;

	const auto poolSizes = std::array {
		vk::DescriptorPoolSize { vk::DescriptorType::eStorageImage, 1uL },
		vk::DescriptorPoolSize { vk::DescriptorType::eCombinedImageSampler, 1uL }
	};
	const auto descriptorPool = vkDev.createDescriptorPool({ {}, 2uL, 2uL, poolSizes.data() });
	const auto layouts = std::array { storageSetLayout, sampledSetLayout };
	const auto sets = vkDev.allocateDescriptorSets({ descriptorPool, 2uL, layouts.data() });
	const vk::DescriptorImageInfo storageInfo { {}, storageView, vk::ImageLayout::eGeneral };
	const vk::DescriptorImageInfo sampledInfo { sampler, storageView, vk::ImageLayout::eShaderReadOnlyOptimal };
	const auto writes = std::array {
		vk::WriteDescriptorSet { sets[0], 0uL, 0uL, 1uL, vk::DescriptorType::eStorageImage, &storageInfo },
		vk::WriteDescriptorSet { sets[1], 0uL, 0uL, 1uL, vk::DescriptorType::eCombinedImageSampler, &sampledInfo }
	};
	vkDev.updateDescriptorSets(2uL, writes.data(), 0uL, nullptr);

	HostBuffer out { device(), side * side * 4uLL, VK_BUFFER_USAGE_TRANSFER_DST_BIT };

	LambdaBody fillBody {
		[&](ref<PassContext> c_) {
			c_.commands().lambda(
				[&](ref<engine::accel::AccelCommandBuffer> cmd_) {
					auto c = cmd_.vkCommandBuffer();
					c.bindPipeline(vk::PipelineBindPoint::eCompute, computePipe);
					c.bindDescriptorSets(vk::PipelineBindPoint::eCompute, computeLayout, 0uL, sets[0], {});
					c.dispatch(side / 4uL, side / 4uL, 1uL);
				}
			);
		}
	};
	LambdaBody drawBody {
		[&](ref<PassContext> c_) {
			c_.commands().lambda(
				[&](ref<engine::accel::AccelCommandBuffer> cmd_) {
					auto c = cmd_.vkCommandBuffer();
					const vk::RenderingAttachmentInfo colorAttachment {
						colorView, vk::ImageLayout::eColorAttachmentOptimal, vk::ResolveModeFlagBits::eNone, {}, {},
						vk::AttachmentLoadOp::eClear, vk::AttachmentStoreOp::eStore, vk::ClearValue {}
					};
					c.beginRendering(vk::RenderingInfo { {}, scissor, 1uL, 0uL, 1uL, &colorAttachment });
					c.bindPipeline(vk::PipelineBindPoint::eGraphics, drawPipe);
					c.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, drawLayout, 0uL, sets[1], {});
					c.draw(3uL, 1uL, 0uL, 0uL);
					c.endRendering();
				}
			);
		}
	};
	LambdaBody copyBody {
		[&](ref<PassContext> c_) {
			c_.commands().lambda(
				[&](ref<engine::accel::AccelCommandBuffer> cmd_) {
					const auto region = vk::BufferImageCopy {
						0uLL, 0uL, 0uL, vk::ImageSubresourceLayers { vk::ImageAspectFlagBits::eColor, 0uL, 0uL, 1uL },
						vk::Offset3D { 0L, 0L, 0L }, vk::Extent3D { side, side, 1uL }
					};
					cmd_.vkCommandBuffer().copyImageToBuffer(
						colorImage, vk::ImageLayout::eTransferSrcOptimal, out.buffer.buffer, region
					);
				}
			);
		}
	};

	// bodies by position in the compiled order; declaration order is fill, draw, copy
	const auto all = std::array<ptr<PassBody>, 3> { &fillBody, &drawBody, &copyBody };
	std::array<ptr<PassBody>, 3> bodies {};
	for (auto i = 0uz; i < 3uz; ++i) {
		bodies[i] = all[compiled->passes()[i].index];
	}

	CommandPools pools { device() };
	Executor executor { device(), *_scheduler, pools, nullptr, make_uptr<driver::vk::VkRCmdTranslator>() };
	driver::vk::VkTimeline timeline { device()->vkDevice() };

	auto guard = Teardown {
		[&] {
			timeline.shutdown();
		vkDev.destroyDescriptorPool(descriptorPool);
		vkDev.destroyPipeline(drawPipe);
		vkDev.destroyPipeline(computePipe);
		vkDev.destroyPipelineLayout(drawLayout);
		vkDev.destroyPipelineLayout(computeLayout);
		vkDev.destroyDescriptorSetLayout(sampledSetLayout);
		vkDev.destroyDescriptorSetLayout(storageSetLayout);
		vkDev.destroyShaderModule(fragModule);
		vkDev.destroyShaderModule(vertModule);
		vkDev.destroyShaderModule(fillModule);
		vkDev.destroySampler(sampler);
		vkDev.destroyImageView(colorView);
		vkDev.destroyImageView(storageView);
		}
	};

	const Executor::ResolveFn resolve = [&](const ResourceHandle handle_) -> Opt<DeviceResource> {
		if (handle_ != outHandle) {
			return {};
		}

		return DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { out.buffer.buffer }, .size = side * side * 4uLL };
	};

	// `retire` waits for the slot's submitted value before the pools reset, so the destroys below follow completed work
	awaitOnFiber(
		[&] {
			const auto value = executor.execute(*compiled, state, 0uL, {}, bodies, timeline, 0uLL, {}, resolve);
			timeline.waitable(value)->wait();
			executor.retire(0uL, timeline);
		}
	);

	const auto words = out.words();
	for (u32 y = 0uL; y < side; ++y) {
		for (u32 x = 0uL; x < side; ++x) {
			const u32 expected = (x * 16uL) | ((y * 16uL) << 8uL) | (255uL << 24uL);
			ASSERT_EQ(words[y * side + x], expected) << "at " << x << "," << y;
		}
	}

	guard.fire();
	EXPECT_TRUE(validation().messages().empty());
}

TEST_F(ExecutorGpu, PassesRecordOnSeveralThreads) {
	constexpr auto passCount = 8uz;
	Declaration decl {};
	BlockBuilder builder { decl };
	for (auto i = 0uz; i < passCount; ++i) {
		const auto buffer = builder.resource(
			std::format("buffer{}", i),
			BufferDesc { .size = SizeRule { .mode = SizeRule::Mode::eFixed, .bytes = 256uLL } },
			Lifetime::eTransient,
			Unwritten::eClear
		);
		builder.pass<NoBody>(std::format("fill{}", i)).kind(PassKind::eTransfer).writes(buffer, Access::eTransferDst);
	}

	auto compiled = compile(std::move(decl));
	ASSERT_EQ(compiled->passes().size(), passCount);

	DeviceBlockSource source { device() };
	ResourcePool pool { source };
	FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, target };
	state.activate();

	concurrent::SpinMutex guard {};
	DenseSet<u64> threads {};
	// one deadline for all bodies: with a single worker the spins run back to back and must still end before the outer deadline
	const auto spinDeadline = std::chrono::steady_clock::now() + testDeadline / 2;
	LambdaBody body {
		[&](ref<PassContext>) {
			{
				concurrent::SpinLock lock { guard };
				threads.insert(engine::scheduler::thread::self::getIdx());
			}

			// spins without parking until a second worker joined, so the overlap is guaranteed rather than timed
			while (std::chrono::steady_clock::now() < spinDeadline) {
				{
					concurrent::SpinLock lock { guard };
					if (threads.size() >= 2uz) {
						break;
					}
				}

				std::this_thread::yield();
			}
		}
	};
	std::array<ptr<PassBody>, passCount> bodies {};
	bodies.fill(&body);

	CommandPools pools { device() };
	Executor executor { device(), *_scheduler, pools, nullptr, make_uptr<driver::vk::VkRCmdTranslator>() };
	driver::vk::VkTimeline timeline { device()->vkDevice() };

	std::atomic<u32> done { 0uL };
	onFiber(
		[&] {
			const auto value = executor.execute(*compiled, state, 0uL, {}, bodies, timeline, 0uLL);
			timeline.waitable(value)->wait();
			++done;
		}
	);
	const bool finished = eventually(done, 1uL);
	timeline.shutdown();
	EXPECT_TRUE(eventually(_finished, _spawned.load()));
	device()->graphicsQueue()->vkQueue().waitIdle();
	ASSERT_TRUE(finished);

	EXPECT_GE(threads.size(), 2uz);
	executor.retire(0uL, timeline);
}

namespace {
	/** `count_` passes, each filling its own transient buffer. */
	[[nodiscard]] Arci<CompiledGraph> fillGraph(const std::size_t count_) {
		Declaration decl {};
		BlockBuilder builder { decl };
		for (auto i = 0uz; i < count_; ++i) {
			const auto buffer = builder.resource(
				std::format("buffer{}", i),
				BufferDesc { .size = SizeRule { .mode = SizeRule::Mode::eFixed, .bytes = 256uLL } },
				Lifetime::eTransient,
				Unwritten::eClear
			);
			builder.pass<NoBody>(std::format("fill{}", i)).kind(PassKind::eTransfer).writes(buffer, Access::eTransferDst);
		}

		return compile(std::move(decl));
	}
}

TEST_F(ExecutorGpu, SecondFrameReusesBuffers) {
	auto compiled = fillGraph(3uz);
	DeviceBlockSource source { device() };
	ResourcePool pool { source };
	FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, target };
	state.activate();
	std::array<ptr<PassBody>, 3uz> bodies {};

	CommandPools pools { device() };
	Executor executor { device(), *_scheduler, pools, nullptr, make_uptr<driver::vk::VkRCmdTranslator>() };
	driver::vk::VkTimeline timeline { device()->vkDevice() };

	// which worker takes which pass is not fixed, so the count is bounded rather than exact: every (slot, worker) list holds at most
	// one buffer per pass plus the tail buffer, and never grows beyond that however often the slot is retired and reused
	constexpr auto bound = (3uLL + 1uLL) * workerCount;
	for (auto frame = 0uz; frame < 4uz; ++frame) {
		ASSERT_TRUE(runFrame(executor, *compiled, state, timeline, {}, bodies).finished);
		EXPECT_GE(executor.bufferCount(), 3uLL);
		EXPECT_LE(executor.bufferCount(), bound);
		executor.retire(0uL, timeline);
	}

	timeline.shutdown();
	EXPECT_TRUE(eventually(_finished, _spawned.load()));
	device()->graphicsQueue()->vkQueue().waitIdle();
}

TEST_F(ExecutorGpu, SwitchSelectsBranch) {
	Declaration decl {};
	BlockBuilder builder { decl };
	const auto desc = BufferDesc { .size = SizeRule { .mode = SizeRule::Mode::eFixed, .bytes = 256uLL } };
	const auto left = builder.resource("left", desc, Lifetime::eTransient, Unwritten::eClear);
	const auto right = builder.resource("right", desc, Lifetime::eTransient, Unwritten::eClear);
	builder.switch_("quality", 2u)
	       .branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("left").kind(PassKind::eTransfer).writes(left, Access::eTransferDst); })
	       .branch(1u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("right").kind(PassKind::eTransfer).writes(right, Access::eTransferDst); });
	auto compiled = compile(std::move(decl), true);
	ASSERT_EQ(compiled->passes().size(), 2uz);
	ASSERT_EQ(compiled->switchTables().size(), 1uz);

	DeviceBlockSource source { device() };
	ResourcePool pool { source };
	FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, target };
	state.activate();

	std::array<std::atomic<u32>, 2uz> hits {};
	LambdaBody first { [&](ref<PassContext>) { ++hits[0]; } };
	LambdaBody second { [&](ref<PassContext>) { ++hits[1]; } };
	std::array<ptr<PassBody>, 2uz> bodies { &first, &second };
	// bodies are per position: map them through the compiled order
	const auto picked = 1uL;
	const std::array<u32, 1uz> selection { picked };

	CommandPools pools { device() };
	Executor executor { device(), *_scheduler, pools, nullptr, make_uptr<driver::vk::VkRCmdTranslator>() };
	driver::vk::VkTimeline timeline { device()->vkDevice() };

	ASSERT_TRUE(runFrame(executor, *compiled, state, timeline, selection, bodies).finished);
	EXPECT_EQ(hits[0].load() + hits[1].load(), 1uL);
	const auto branch = compiled->switchTables()[0].branchPasses[picked].first;
	EXPECT_EQ(hits[branch].load(), 1uL);
	executor.retire(0uL, timeline);

	timeline.shutdown();
	EXPECT_TRUE(eventually(_finished, _spawned.load()));
	device()->graphicsQueue()->vkQueue().waitIdle();
}

TEST_F(ExecutorGpu, NestedEmptyBranchExitsInnerBeforeOuter) {
	// The inner exit joins the image into the sample layout of `c`, the outer exit into the transfer layout of `tail`; emitted in
	// the wrong order the image ends in the wrong layout and validation reports the read in `tail`.
	const auto run = [&](Declaration decl, const std::array<u32, 2uz>& selection_, const size_t tables_) {
		auto compiled = compile(std::move(decl), true);
		ASSERT_EQ(compiled->switchTables().size(), tables_);
		ASSERT_TRUE(compiled->switchTables()[1].parentTable.has_value());
		EXPECT_EQ(*compiled->switchTables()[1].parentTable, 0u);
		EXPECT_EQ(*compiled->switchTables()[1].parentBranch, 1u);

		DeviceBlockSource source { device() };
		ResourcePool pool { source };
		FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, target };
		state.activate();
		const Vector<ptr<PassBody>> bodies(compiled->passes().size(), nullptr);

		CommandPools pools { device() };
		Executor executor { device(), *_scheduler, pools, nullptr, make_uptr<driver::vk::VkRCmdTranslator>() };
		driver::vk::VkTimeline timeline { device()->vkDevice() };

		ASSERT_TRUE(runFrame(executor, *compiled, state, timeline, selection_, bodies).finished);
		EXPECT_TRUE(validation().messages().empty());
		executor.retire(0uL, timeline);

		timeline.shutdown();
		EXPECT_TRUE(eventually(_finished, _spawned.load()));
		device()->graphicsQueue()->vkQueue().waitIdle();
	};

	// The inner exit anchors before `tail`, after the outer branch's last pass `c`; the outer exit must not land first.
	{
		Declaration decl {};
		BlockBuilder builder { decl };
		const auto img = builder.resource("img", squareImage(), Lifetime::eTransient, Unwritten::eClear);
		builder.switch_("outer", 2u)
		       .branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("a").kind(PassKind::eGraphics).writes(img, Access::eColorWrite); })
		       .branch(1u, [&](ref<GroupBuilder> group_) {
			       group_.switch_("inner", 2u)
			             .branch(0u, [&](ref<GroupBuilder> inner_) { inner_.pass<NoBody>("b").kind(PassKind::eGraphics).writes(img, Access::eColorWrite); })
			             .branch(1u, [](ref<GroupBuilder>) {});
			       group_.pass<NoBody>("c").kind(PassKind::eGraphics).reads(img, Access::eSampled);
		       });
		builder.pass<NoBody>("tail").kind(PassKind::eTransfer).reads(img, Access::eTransferSrc);
		run(std::move(decl), { 1uL, 1uL }, 2uz);
	}

	// Both exits share one anchor (the last active pass of the inner branch).
	{
		Declaration decl {};
		BlockBuilder builder { decl };
		const auto img = builder.resource("img", squareImage(), Lifetime::eTransient, Unwritten::eClear);
		builder.switch_("outer", 2u)
		       .branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("a").kind(PassKind::eGraphics).writes(img, Access::eColorWrite); })
		       .branch(1u, [&](ref<GroupBuilder> group_) {
			       group_.switch_("inner", 2u)
			             .branch(0u, [&](ref<GroupBuilder> inner_) { inner_.pass<NoBody>("b").kind(PassKind::eGraphics).writes(img, Access::eColorWrite); })
			             .branch(1u, [&](ref<GroupBuilder> inner_) { inner_.pass<NoBody>("d").kind(PassKind::eGraphics).writes(img, Access::eColorWrite); });
		       });
		builder.pass<NoBody>("tail").kind(PassKind::eTransfer).reads(img, Access::eTransferSrc);
		run(std::move(decl), { 1uL, 1uL }, 2uz);
	}
}

TEST_F(ExecutorGpu, MarkWrittenOnSuccess) {
	auto compiled = fillGraph(1uz);
	DeviceBlockSource source { device() };
	ResourcePool pool { source };
	FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, target };
	state.activate();
	std::array<ptr<PassBody>, 1uz> bodies {};

	PersistentStore store { device(), pool, [](StringView) { return 0uLL; } };
	const ResourceDesc desc = squareImage();
	const auto frame0 = store.history("taa", 7uLL, desc, target, 0uLL);
	ASSERT_NE(frame0.write, nullptr);
	EXPECT_FALSE(store.history("taa", 7uLL, desc, target, 1uLL).readValid);

	CommandPools pools { device() };
	Executor executor { device(), *_scheduler, pools, &store, make_uptr<driver::vk::VkRCmdTranslator>() };
	driver::vk::VkTimeline timeline { device()->vkDevice() };
	const std::array<ptr<const PersistentResource>, 1uz> written { frame0.write };

	ASSERT_TRUE(runFrame(executor, *compiled, state, timeline, {}, bodies, written).finished);
	EXPECT_TRUE(store.history("taa", 7uLL, desc, target, 1uLL).readValid);
	executor.retire(0uL, timeline);

	timeline.shutdown();
	EXPECT_TRUE(eventually(_finished, _spawned.load()));
	device()->graphicsQueue()->vkQueue().waitIdle();
}

TEST_F(ExecutorGpu, SkippedWriterKeepsLastWrittenHistory) {
	DeviceBlockSource source { device() };
	ResourcePool pool { source };
	PersistentStore store { device(), pool, [](StringView) { return 0uLL; } };
	const ResourceDesc desc = squareImage();

	const auto frame0 = store.history("taa", 7uLL, desc, target, 0uLL);
	ASSERT_NE(frame0.write, nullptr);
	store.markWritten(frame0.write);

	// frame 1 writes nothing (skipped writer); frame 2 must still read frame 0's slot, not the one frame 1 would have written
	const auto frame1 = store.history("taa", 7uLL, desc, target, 1uLL);
	EXPECT_EQ(frame1.read, frame0.write);
	EXPECT_TRUE(frame1.readValid);
	const auto frame2 = store.history("taa", 7uLL, desc, target, 2uLL);
	EXPECT_EQ(frame2.read, frame0.write);
	EXPECT_TRUE(frame2.readValid);
	EXPECT_NE(frame2.write, frame2.read);
}

TEST_F(ExecutorGpu, HistoryReadBindsPreviousFramesWrite) {
	Declaration decl {};
	BlockBuilder builder { decl };
	const auto taa = builder.resource(
		"taa", squareImage(), Lifetime::eHistory, Unwritten::eKeepLast, RestingState { vk::ImageLayout::eColorAttachmentOptimal, Access::eColorWrite }
	);
	const auto out = builder.resource("out", squareImage(), Lifetime::eTransient, Unwritten::eClear);
	// reads last frame's version while another pass writes the current one
	builder.pass<NoBody>("resolve").kind(PassKind::eGraphics).reads(builder.previous(taa), Access::eSampled).writes(out, Access::eColorWrite);
	builder.pass<NoBody>("store").kind(PassKind::eGraphics).writes(taa, Access::eColorWrite);
	auto compiled = compile(std::move(decl));

	DeviceBlockSource source { device() };
	ResourcePool pool { source };
	FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, target };
	state.activate();
	std::array<ptr<PassBody>, 2uz> bodies {};

	PersistentStore store { device(), pool, [](StringView) { return 0uLL; } };
	const ResourceDesc desc = squareImage();
	CommandPools pools { device() };
	Executor executor { device(), *_scheduler, pools, &store, make_uptr<driver::vk::VkRCmdTranslator>() };
	driver::vk::VkTimeline timeline { device()->vkDevice() };

	// the resolver runs on recording workers
	concurrent::SpinMutex guard {};
	u64 frame = 0uLL;
	DenseSet<VkImage> reads {};
	DenseSet<VkImage> writes {};
	// the read of the frame-start version tracks as the pseudo resource `taa + N`
	const auto readHandle = ResourceHandle { taa.index + 2u };
	const Executor::ResolveFn resolve = [&](const ResourceHandle handle_) -> Opt<DeviceResource> {
		if (handle_ != taa && handle_ != readHandle) {
			return {};
		}

		const bool previous_ = handle_ == readHandle;
		const auto slots = store.history("taa", 7uLL, desc, target, frame);
		const auto* slot = previous_ ? slots.read : slots.write;
		if (slot == nullptr) {
			return {};
		}

		const auto picked = slot->resource;
		withLock(
			guard,
			[&] {
				(previous_ ? reads : writes).insert(static_cast<VkImage>(picked.image));
			}
		);
		return picked;
	};

	std::array<DenseSet<VkImage>, 2uz> written {};
	for (; frame < 2uLL; ++frame) {
		reads.clear();
		writes.clear();
		std::atomic<u32> done { 0uL };
		onFiber(
			[&] {
				const auto slots = store.history("taa", 7uLL, desc, target, frame);
				std::vector<Executor::Backing> backings { { slots.write, taa } };
				if (slots.read != nullptr) {
					backings.push_back({ slots.read, readHandle });
				}

				const std::array<ptr<const PersistentResource>, 1uz> wrote { slots.write };
				const auto value = executor.execute(*compiled, state, 0uL, {}, bodies, timeline, frame, wrote, resolve, backings);
				timeline.waitable(value)->wait();
				++done;
			}
		);
		ASSERT_TRUE(eventually(done, 1uL));
		executor.retire(0uL, timeline);
		written[frame] = writes;
		if (frame == 1uLL) {
			// the previous-frame binding is frame 0's write slot, never the slot this frame writes
			EXPECT_EQ(reads, written[0]);
			EXPECT_EQ(reads.size(), 1uz);
			EXPECT_TRUE(std::ranges::none_of(reads, [&](const auto image_) { return writes.contains(image_); }));
		}
	}

	timeline.shutdown();
	EXPECT_TRUE(eventually(_finished, _spawned.load()));
	device()->graphicsQueue()->vkQueue().waitIdle();
}

TEST_F(ExecutorGpu, HistoryReadBindsPreviousSlotAcrossAlternatingSlots) {
	// shortcut: frames overlap on the GPU but only binding identity is checked, no value is written or read back through the history image,
	// upgrade when a LambdaBody pass can write and copy out a per-frame value
	auto decl = Declaration {};
	auto builder = BlockBuilder { decl };
	const auto taa = builder.resource(
		"taa",
		squareImage(),
		Lifetime::eHistory,
		Unwritten::eKeepLast,
		RestingState { vk::ImageLayout::eColorAttachmentOptimal, Access::eColorWrite }
	);
	const auto out = builder.resource("out", squareImage(), Lifetime::eTransient, Unwritten::eClear);
	// reads last frame's version while another pass writes the current one
	builder.pass<NoBody>("resolve")
		.kind(PassKind::eGraphics)
		.reads(builder.previous(taa), Access::eSampled)
		.writes(out, Access::eColorWrite);
	builder.pass<NoBody>("store").kind(PassKind::eGraphics).writes(taa, Access::eColorWrite);
	auto compiled = compile(std::move(decl));

	auto source = DeviceBlockSource { device() };
	auto pool = ResourcePool { source };
	auto state = FrameState { device(), pool, compiled, [](StringView) { return 0uLL; }, target };
	state.activate();
	auto bodies = std::array<ptr<PassBody>, 2uz> {};

	auto store = PersistentStore { device(), pool, [](StringView) { return 0uLL; } };
	const ResourceDesc desc = squareImage();
	auto pools = CommandPools { device() };
	auto executor = Executor { device(), *_scheduler, pools, &store, make_uptr<driver::vk::VkRCmdTranslator>() };
	auto timeline = driver::vk::VkTimeline { device()->vkDevice() };

	// the resolver runs on recording workers
	auto guard = concurrent::SpinMutex {};
	u64 frame = 0uLL;
	auto reads = DenseSet<VkImage> {};
	auto writes = DenseSet<VkImage> {};
	// the read of the frame-start version tracks as the pseudo resource `taa + N`
	const auto readHandle = ResourceHandle { taa.index + 2u };
	const Executor::ResolveFn resolve = [&](const ResourceHandle handle_) -> Opt<DeviceResource> {
		if (handle_ != taa && handle_ != readHandle) {
			return {};
		}

		const bool previous_ = handle_ == readHandle;
		const auto slots = store.history("taa", 7uLL, desc, target, frame);
		const auto* slot = previous_ ? slots.read : slots.write;
		if (slot == nullptr) {
			return {};
		}

		const auto picked = slot->resource;
		concurrent::SpinLock lock { guard };
		(previous_ ? reads : writes).insert(static_cast<VkImage>(picked.image));
		return picked;
	};

	auto written = std::array<DenseSet<VkImage>, 4uz> {};
	auto readSets = std::array<DenseSet<VkImage>, 4uz> {};
	auto values = std::array<u64, 4uz> {};
	for (; frame < 4uLL; ++frame) {
		const auto slot = static_cast<u32>(frame % 2uLL);
		if (frame >= 2uLL) {
			// the slot's previous frame is still in flight until retired
			executor.retire(slot, timeline);
		}

		reads.clear();
		writes.clear();
		auto done = std::atomic<u32> { 0uL };
		onFiber(
			[&] {
				const auto slots = store.history("taa", 7uLL, desc, target, frame);
				auto backings = std::vector<Executor::Backing> { { slots.write, taa } };
				if (slots.read != nullptr) {
					backings.push_back({ slots.read, readHandle });
				}

				const auto wrote = std::array<ptr<const PersistentResource>, 1uz> { slots.write };
				// recording finished on return, the resolver state is free for the next frame; the GPU work is not waited on
				values[frame] = executor.execute(*compiled, state, slot, {}, bodies, timeline, frame, wrote, resolve, backings);
				++done;
			}
		);
		ASSERT_TRUE(eventually(done, 1uL));

		written[frame] = writes;
		readSets[frame] = reads;
	}

	timeline.waitable(values[3uz])->wait();
	for (auto frame_ = 1uz; frame_ < 4uz; ++frame_) {
		// the previous-frame binding is the previous frame's write slot, never the slot this frame writes
		EXPECT_EQ(readSets[frame_], written[frame_ - 1uz]);
		EXPECT_EQ(readSets[frame_].size(), 1uz);
		EXPECT_TRUE(std::ranges::none_of(readSets[frame_], [&](const auto image_) { return written[frame_].contains(image_); }));
	}

	timeline.shutdown();
	EXPECT_TRUE(eventually(_finished, _spawned.load()));
	device()->graphicsQueue()->vkQueue().waitIdle();
}

TEST_F(ExecutorGpu, FailedFirstFrameStillInitialisesBackingOnce) {
	Declaration decl {};
	BlockBuilder builder { decl };
	const auto taa = builder.resource(
		"taa", squareImage(), Lifetime::eHistory, Unwritten::eKeepLast, RestingState { vk::ImageLayout::eColorAttachmentOptimal, Access::eColorWrite }
	);
	const auto out = builder.resource("out", squareImage(), Lifetime::eTransient, Unwritten::eClear);
	// reads last frame's version while another pass writes the current one
	builder.pass<NoBody>("resolve").kind(PassKind::eGraphics).reads(builder.previous(taa), Access::eSampled).writes(out, Access::eColorWrite);
	builder.pass<NoBody>("store").kind(PassKind::eGraphics).writes(taa, Access::eColorWrite);
	auto compiled = compile(std::move(decl));

	DeviceBlockSource source { device() };
	ResourcePool pool { source };
	FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, target };
	state.activate();
	LambdaBody thrower { [](ref<PassContext>) { throw std::runtime_error { "body failed" }; } };
	std::array<ptr<PassBody>, 2uz> failing { nullptr, &thrower };
	std::array<ptr<PassBody>, 2uz> bodies {};

	PersistentStore store { device(), pool, [](StringView) { return 0uLL; } };
	const ResourceDesc desc = squareImage();
	CommandPools pools { device() };
	Executor executor { device(), *_scheduler, pools, &store, make_uptr<driver::vk::VkRCmdTranslator>() };
	driver::vk::VkTimeline timeline { device()->vkDevice() };

	const auto readHandle = ResourceHandle { taa.index + 2u };
	const Executor::ResolveFn resolve = [&](const ResourceHandle handle_) -> Opt<DeviceResource> {
		if (handle_ != taa && handle_ != readHandle) {
			return {};
		}

		const auto slots = store.history("taa", 7uLL, desc, target, 0uLL);
		const auto* slot = handle_ == readHandle ? slots.read : slots.write;
		return slot != nullptr ? Opt<DeviceResource> { slot->resource } : Opt<DeviceResource> {};
	};

	// frame 0 throws before its submit; frame 1 must still transition the fresh backings
	for (auto frame = 0uLL; frame < 2uLL; ++frame) {
		std::atomic<u32> done { 0uL };
		onFiber(
			[&] {
				const auto slots = store.history("taa", 7uLL, desc, target, frame);
				std::vector<Executor::Backing> backings { { slots.write, taa }, { slots.read, readHandle } };
				try {
					const auto value = executor.execute(
						*compiled, state, 0uL, {}, frame == 0uLL ? std::span<const ptr<PassBody>> { failing } : std::span<const ptr<PassBody>> { bodies },
						timeline, frame, {}, resolve, backings
					);
					timeline.waitable(value)->wait();
				} catch (const std::runtime_error&) {
					EXPECT_EQ(frame, 0uLL);
				}

				++done;
			}
		);
		ASSERT_TRUE(eventually(done, 1uL));
		executor.retire(0uL, timeline);
	}

	EXPECT_TRUE(validation().messages().empty());

	timeline.shutdown();
	EXPECT_TRUE(eventually(_finished, _spawned.load()));
	device()->graphicsQueue()->vkQueue().waitIdle();
}

TEST_F(ExecutorGpu, ReadingPreviousWhileWritingSameHistory) {
	Declaration decl {};
	BlockBuilder builder { decl };
	const auto taa = builder.resource(
		"taa", squareImage(), Lifetime::eHistory, Unwritten::eKeepLast, RestingState { vk::ImageLayout::eColorAttachmentOptimal, Access::eColorWrite }
	);
	const auto out = builder.resource("out", squareImage(), Lifetime::eTransient, Unwritten::eClear);
	// reads last frame's version while another pass writes the current one
	builder.pass<NoBody>("resolve")
	       .kind(PassKind::eGraphics)
	       .reads(builder.previous(taa), Access::eSampled)
	       .writes(taa, Access::eColorWrite);
	auto compiled = compile(std::move(decl));

	DeviceBlockSource source { device() };
	ResourcePool pool { source };
	FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, target };
	state.activate();
	std::array<ptr<PassBody>, 1uz> bodies {};

	PersistentStore store { device(), pool, [](StringView) { return 0uLL; } };
	const ResourceDesc desc = squareImage();
	CommandPools pools { device() };
	Executor executor { device(), *_scheduler, pools, &store, make_uptr<driver::vk::VkRCmdTranslator>() };
	driver::vk::VkTimeline timeline { device()->vkDevice() };

	// the resolver runs on recording workers
	concurrent::SpinMutex guard {};
	u64 frame = 0uLL;
	DenseSet<VkImage> reads {};
	DenseSet<VkImage> writes {};
	// the read of the frame-start version tracks as the pseudo resource `taa + N`
	const auto readHandle = ResourceHandle { taa.index + 2u };
	const Executor::ResolveFn resolve = [&](const ResourceHandle handle_) -> Opt<DeviceResource> {
		if (handle_ != taa && handle_ != readHandle) {
			return {};
		}

		const bool previous_ = handle_ == readHandle;
		const auto slots = store.history("taa", 7uLL, desc, target, frame);
		const auto* slot = previous_ ? slots.read : slots.write;
		if (slot == nullptr) {
			return {};
		}

		const auto picked = slot->resource;
		concurrent::SpinLock lock { guard };
		(previous_ ? reads : writes).insert(static_cast<VkImage>(picked.image));
		return picked;
	};

	std::array<DenseSet<VkImage>, 2uz> written {};
	for (; frame < 2uLL; ++frame) {
		reads.clear();
		writes.clear();
		std::atomic<u32> done { 0uL };
		onFiber(
			[&] {
				const auto slots = store.history("taa", 7uLL, desc, target, frame);
				std::vector<Executor::Backing> backings { { slots.write, taa } };
				if (slots.read != nullptr) {
					backings.push_back({ slots.read, readHandle });
				}

				const std::array<ptr<const PersistentResource>, 1uz> wrote { slots.write };
				const auto value = executor.execute(*compiled, state, 0uL, {}, bodies, timeline, frame, wrote, resolve, backings);
				timeline.waitable(value)->wait();
				++done;
			}
		);
		ASSERT_TRUE(eventually(done, 1uL));
		executor.retire(0uL, timeline);
		written[frame] = writes;
		if (frame == 1uLL) {
			// the previous-frame binding is frame 0's write slot, never the slot this frame writes
			EXPECT_EQ(reads, written[0]);
			EXPECT_EQ(reads.size(), 1uz);
			EXPECT_TRUE(std::ranges::none_of(reads, [&](const auto image_) { return writes.contains(image_); }));
		}
	}

	timeline.shutdown();
	EXPECT_TRUE(eventually(_finished, _spawned.load()));
	device()->graphicsQueue()->vkQueue().waitIdle();
}

TEST_F(ExecutorGpu, ExceptionInBodyDoesNotHang) {
	auto compiled = fillGraph(3uz);
	DeviceBlockSource source { device() };
	ResourcePool pool { source };
	FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, target };
	state.activate();

	LambdaBody thrower { [](ref<PassContext>) { throw std::runtime_error { "body failed" }; } };
	std::array<ptr<PassBody>, 3uz> bodies { nullptr, &thrower, nullptr };
	std::array<ptr<PassBody>, 3uz> healthy {};

	PersistentStore store { device(), pool, [](StringView) { return 0uLL; } };
	const ResourceDesc desc = squareImage();
	const auto frame0 = store.history("taa", 7uLL, desc, target, 0uLL);
	ASSERT_NE(frame0.write, nullptr);
	const std::array<ptr<const PersistentResource>, 1uz> written { frame0.write };

	CommandPools pools { device() };
	Executor executor { device(), *_scheduler, pools, &store, make_uptr<driver::vk::VkRCmdTranslator>() };
	driver::vk::VkTimeline timeline { device()->vkDevice() };

	const auto outcome = runFrame(executor, *compiled, state, timeline, {}, bodies, written);
	EXPECT_TRUE(outcome.finished);
	EXPECT_TRUE(outcome.threw);
	EXPECT_FALSE(store.history("taa", 7uLL, desc, target, 1uLL).readValid);
	executor.retire(0uL, timeline);

	// the slot survives the failed frame
	const auto again = runFrame(executor, *compiled, state, timeline, {}, healthy, written);
	EXPECT_TRUE(again.finished);
	EXPECT_FALSE(again.threw);
	executor.retire(0uL, timeline);

	timeline.shutdown();
	EXPECT_TRUE(eventually(_finished, _spawned.load()));
	device()->graphicsQueue()->vkQueue().waitIdle();
}

TEST_F(ExecutorGpu, SteadyFramesNeedNoUpstreamPages) {
	namespace mem = hg::engine::memory;
	auto compiled = fillGraph(3uz);
	DeviceBlockSource source { device() };
	ResourcePool pool { source };
	FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, target };
	state.activate();
	const std::array<ptr<PassBody>, 3uz> bodies {};

	CommandPools pools { device() };
	Executor executor { device(), *_scheduler, pools, nullptr, make_uptr<driver::vk::VkRCmdTranslator>() };
	driver::vk::VkTimeline timeline { device()->vkDevice() };

	for (auto frame = 0uz; frame < 10uz; ++frame) {
		const auto before = mem::snapshot(mem::Tag::eRender);
		ASSERT_TRUE(runFrame(executor, *compiled, state, timeline, {}, bodies).finished);
		executor.retire(0uL, timeline);
		const auto after = mem::snapshot(mem::Tag::eRender);
		EXPECT_GT(after.pages, 0uLL);
		if (frame >= 3uz) {
			EXPECT_EQ(after.upstreamAllocs - before.upstreamAllocs, 0uLL) << "frame " << frame;
		}
	}

	timeline.shutdown();
	EXPECT_TRUE(eventually(_finished, _spawned.load()));
	device()->graphicsQueue()->vkQueue().waitIdle();
}

TEST_F(ExecutorGpu, SteadyFrameKeepsScratchStorage) {
	// the empty branch is selected: its exit anchors before `tail`, so a `before` entry is filled
	Declaration decl {};
	BlockBuilder builder { decl };
	const auto desc = BufferDesc { .size = SizeRule { .mode = SizeRule::Mode::eFixed, .bytes = 256uLL } };
	const auto buffer = builder.resource("buffer", desc, Lifetime::eTransient, Unwritten::eClear);
	builder.switch_("quality", 2u)
	       .branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("a").kind(PassKind::eTransfer).writes(buffer, Access::eTransferDst); })
	       .branch(1u, [](ref<GroupBuilder>) {});
	builder.pass<NoBody>("tail").kind(PassKind::eTransfer).writes(buffer, Access::eTransferDst);
	auto compiled = compile(std::move(decl), true);
	ASSERT_EQ(compiled->switchTables().size(), 1uz);
	ASSERT_EQ(compiled->passes().size(), 2uz);
	const std::array<u32, 1uz> selection { 1uL };
	DeviceBlockSource source { device() };
	ResourcePool pool { source };
	FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, target };
	state.activate();
	const std::array<ptr<PassBody>, 2uz> bodies {};

	CommandPools pools { device() };
	Executor executor { device(), *_scheduler, pools, nullptr, make_uptr<driver::vk::VkRCmdTranslator>() };
	driver::vk::VkTimeline timeline { device()->vkDevice() };

	auto steady = std::array<ptr<const void>, 3uz> {};
	for (auto frame = 0uz; frame < 5uz; ++frame) {
		ASSERT_TRUE(runFrame(executor, *compiled, state, timeline, selection, bodies).finished);
		executor.retire(0uL, timeline);
		if (frame == 1uz) {
			steady = executor.scratchFingerprint(0uL);
			EXPECT_NE(steady[0], nullptr);
			EXPECT_NE(steady[1], nullptr);
			EXPECT_NE(steady[2], nullptr);
		} else if (frame > 1uz) {
			EXPECT_EQ(executor.scratchFingerprint(0uL), steady) << "frame " << frame;
		}
	}

	timeline.shutdown();
	EXPECT_TRUE(eventually(_finished, _spawned.load()));
	device()->graphicsQueue()->vkQueue().waitIdle();
}

TEST_F(ExecutorGpu, ThrowingBodyReturnsBumpPages) {
	namespace mem = hg::engine::memory;
	auto compiled = fillGraph(3uz);
	DeviceBlockSource source { device() };
	ResourcePool pool { source };
	FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, target };
	state.activate();

	LambdaBody thrower { [](ref<PassContext>) { throw std::runtime_error { "body failed" }; } };
	std::array<ptr<PassBody>, 3uz> bodies { nullptr, &thrower, nullptr };
	std::array<ptr<PassBody>, 3uz> healthy {};

	PersistentStore store { device(), pool, [](StringView) { return 0uLL; } };
	const ResourceDesc desc = squareImage();
	const auto frame0 = store.history("taa", 7uLL, desc, target, 0uLL);
	ASSERT_NE(frame0.write, nullptr);
	const std::array<ptr<const PersistentResource>, 1uz> written { frame0.write };

	CommandPools pools { device() };
	Executor executor { device(), *_scheduler, pools, &store, make_uptr<driver::vk::VkRCmdTranslator>() };
	driver::vk::VkTimeline timeline { device()->vkDevice() };

	EXPECT_FALSE(runFrame(executor, *compiled, state, timeline, {}, healthy, written).threw);
	executor.retire(0uL, timeline);
	const auto good = mem::snapshot(mem::Tag::eRender).pages;
	ASSERT_GT(good, 0uLL);

	EXPECT_TRUE(runFrame(executor, *compiled, state, timeline, {}, bodies, written).threw);
	executor.retire(0uL, timeline);
	EXPECT_EQ(mem::snapshot(mem::Tag::eRender).pages, good);

	timeline.shutdown();
	EXPECT_TRUE(eventually(_finished, _spawned.load()));
	device()->graphicsQueue()->vkQueue().waitIdle();
}

TEST_F(ExecutorGpu, DestroyReturnsAllPages) {
	namespace mem = hg::engine::memory;
	auto compiled = fillGraph(3uz);
	DeviceBlockSource source { device() };
	ResourcePool pool { source };
	FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, target };
	state.activate();
	const std::array<ptr<PassBody>, 3uz> bodies {};
	CommandPools pools { device() };
	driver::vk::VkTimeline timeline { device()->vkDevice() };

	const auto base = mem::snapshot(mem::Tag::eRender).heldBytes;
	{
		Executor executor { device(), *_scheduler, pools, nullptr, make_uptr<driver::vk::VkRCmdTranslator>() };
		for (auto frame = 0uz; frame < 3uz; ++frame) {
			ASSERT_TRUE(runFrame(executor, *compiled, state, timeline, {}, bodies).finished);
			executor.retire(0uL, timeline);
		}
		EXPECT_GT(mem::snapshot(mem::Tag::eRender).heldBytes, base);
		// the retention pool keeps pages held, so the release shows as the slot arena's own reset
		const auto resets = mem::snapshot(mem::Tag::eRender).arenaResets;
		executor.release(0uL, timeline);
		EXPECT_GT(mem::snapshot(mem::Tag::eRender).arenaResets, resets + 1uLL); // retire resets once, the dropped arena again
	}
	EXPECT_EQ(mem::snapshot(mem::Tag::eRender).heldBytes, base);

	timeline.shutdown();
	EXPECT_TRUE(eventually(_finished, _spawned.load()));
	device()->graphicsQueue()->vkQueue().waitIdle();
}

namespace {
	class ThrowingTranslator final :
		public engine::render::cmd::RenderCommandTranslator {
	public:
		[[nodiscard]] uptr<engine::render::cmd::NativeBatch> operator()(
			const ptr<const engine::render::cmd::RenderCommandBuffer>
		) noexcept override {
			return nullptr;
		}

		[[nodiscard]] uptr<engine::render::cmd::NativeBatch> operator()(
			const ptr<const engine::render::cmd::RenderCommandBuffer>,
			mref<uptr<engine::render::cmd::NativeBatch>>
		) noexcept override {
			return nullptr;
		}

		void record(ptr<const engine::render::cmd::RenderCommandBuffer>, ref<Target>) override {
			throw std::runtime_error { "record failed" };
		}
	};
}

TEST_F(ExecutorGpu, ThrowingTranslatorSurfacesAndSlotRetires) {
	auto compiled = fillGraph(3uz);
	DeviceBlockSource source { device() };
	ResourcePool pool { source };
	FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, target };
	state.activate();

	std::array<ptr<PassBody>, 3uz> bodies {};
	CommandPools pools { device() };
	Executor executor { device(), *_scheduler, pools, nullptr, make_uptr<ThrowingTranslator>() };
	driver::vk::VkTimeline timeline { device()->vkDevice() };

	const auto outcome = runFrame(executor, *compiled, state, timeline, {}, bodies, {});
	EXPECT_TRUE(outcome.finished);
	EXPECT_TRUE(outcome.threw);
	executor.retire(0uL, timeline);

	timeline.shutdown();
	EXPECT_TRUE(eventually(_finished, _spawned.load()));
	device()->graphicsQueue()->vkQueue().waitIdle();
}

namespace {
	/** Forwards to the real scheduler; `exec` throws once `budget_` tasks went through. */
	class ThrowingScheduler final :
		public engine::Scheduler {
	public:
		ThrowingScheduler(ref<engine::Scheduler> inner_, const u32 budget_) :
			_inner(inner_),
			_budget(budget_) {}

	private:
		ref<engine::Scheduler> _inner;
		std::atomic<u32> _budget;

	public:
		void setup(u32 workers_, u32 reserve_, ref<const engine::scheduler::LanePolicyConfig> lanes_) override {
			_inner.setup(workers_, reserve_, lanes_);
		}

		void finalize() override {}

		void destroy() override {}

		void delay(mref<task_handle_type> task_, const u32 ticks_) override {
			_inner.delay(std::move(task_), ticks_);
		}

		void exec(mref<task_handle_type> task_) override {
			if (_budget.load() == 0uL) {
				delete static_cast<ptr<const engine::scheduler::task::Task>>(task_);
				throw std::runtime_error { "exec failed" };
			}

			--_budget;
			_inner.exec(std::move(task_));
		}

		void execResolved(mref<task_handle_type> task_) override {
			_inner.execResolved(std::move(task_));
		}

		void execBoostable(mref<task_handle_type> task_, ptr<engine::scheduler::BoostCell> cell_) override {
			_inner.execBoostable(std::move(task_), cell_);
		}

		[[nodiscard]] const non_owning_rptr<engine::scheduler::CompositePipeline> getCompositePipeline() const noexcept override {
			return _inner.getCompositePipeline();
		}

		bool execOnStage(mref<task_handle_type> task_, const non_owning_rptr<const engine::scheduler::Stage> stage_) override {
			return _inner.execOnStage(std::move(task_), stage_);
		}

		bool execOnStages(
			mref<task_handle_type> task_,
			const non_owning_rptr<const engine::scheduler::Stage> begin_,
			const non_owning_rptr<const engine::scheduler::Stage> end_
		) override {
			return _inner.execOnStages(std::move(task_), begin_, end_);
		}

		[[nodiscard]] size_t getWorkerCount() const override {
			return _inner.getWorkerCount();
		}

		[[nodiscard]] bool isStopping() const noexcept override {
			return _inner.isStopping();
		}

		[[nodiscard]] u64 queued(const engine::scheduler::Lane lane_) const override {
			return _inner.queued(lane_);
		}

		void wait() const override {
			_inner.wait();
		}
	};
}

TEST_F(ExecutorGpu, ThrowingExecJoinsQueuedPassesAndSlotRetires) {
	auto compiled = fillGraph(3uz);
	DeviceBlockSource source { device() };
	ResourcePool pool { source };
	FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, target };
	state.activate();

	/* the queued pass outlives the throw unless execute joins it */
	std::atomic<bool> recorded { false };
	LambdaBody slow {
		[&](ref<PassContext>) {
			std::this_thread::sleep_for(std::chrono::milliseconds { 50 });
			recorded = true;
		}
	};
	std::array<ptr<PassBody>, 3uz> bodies { &slow, &slow, &slow };
	CommandPools pools { device() };
	ThrowingScheduler throwing { *_scheduler, 1uL };
	Executor executor { device(), throwing, pools, nullptr, make_uptr<driver::vk::VkRCmdTranslator>() };
	driver::vk::VkTimeline timeline { device()->vkDevice() };

	const auto outcome = runFrame(executor, *compiled, state, timeline, {}, bodies, {});
	EXPECT_TRUE(outcome.finished);
	EXPECT_TRUE(outcome.threw);
	EXPECT_TRUE(recorded.load());
	executor.retire(0uL, timeline);

	timeline.shutdown();
	EXPECT_TRUE(eventually(_finished, _spawned.load()));
	device()->graphicsQueue()->vkQueue().waitIdle();
}

TEST_F(ExecutorGpu, ThrowingLambdaCommandSurfacesAndNextFrameRuns) {
	auto compiled = fillGraph(3uz);
	DeviceBlockSource source { device() };
	ResourcePool pool { source };
	FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, target };
	state.activate();

	// real translator: the buffer is begun and tables exist when the lambda command throws mid-record
	LambdaBody thrower {
		[](ref<PassContext> c_) {
			c_.commands().lambda([](ref<engine::accel::AccelCommandBuffer>) {});
			c_.commands().lambda([](ref<engine::accel::AccelCommandBuffer>) { throw std::runtime_error { "lambda failed" }; });
		}
	};
	std::array<ptr<PassBody>, 3uz> bodies { nullptr, &thrower, nullptr };
	std::array<ptr<PassBody>, 3uz> healthy {};

	CommandPools pools { device() };
	Executor executor { device(), *_scheduler, pools, nullptr, make_uptr<driver::vk::VkRCmdTranslator>() };
	driver::vk::VkTimeline timeline { device()->vkDevice() };

	const auto outcome = runFrame(executor, *compiled, state, timeline, {}, bodies, {});
	EXPECT_TRUE(outcome.finished);
	EXPECT_TRUE(outcome.threw);
	executor.retire(0uL, timeline);

	const auto again = runFrame(executor, *compiled, state, timeline, {}, healthy, {});
	EXPECT_TRUE(again.finished);
	EXPECT_FALSE(again.threw);
	executor.retire(0uL, timeline);

	timeline.shutdown();
	EXPECT_TRUE(eventually(_finished, _spawned.load()));
	device()->graphicsQueue()->vkQueue().waitIdle();
}

namespace {
	/** A pipeline object without a compiled pipeline; only its identity is observed. */
	class StubPipeline final :
		public engine::accel::AccelerationPipeline {
	public:
		StubPipeline() :
			AccelerationPipeline(
				make_smr<const engine::accel::AccelerationEffect>(
					new engine::accel::AccelerationEffect { Guid {}, String { "stub" }, Vector<smr<engine::accel::Stage>> {} }
				)
			) {}
	};

	class ProbeBody final :
		public PassBody {
	public:
		nmpt<const engine::accel::AccelerationPipeline> pipeline = nullptr;

		void record(ref<PassContext> context_) override {
			pipeline = context_.pipeline();
		}
	};
}

TEST_F(ExecutorGpu, BodyReceivesPipelineAndViewCacheIsStable) {
	Declaration decl {};
	BlockBuilder builder { decl };
	const auto color = builder.resource("color", squareImage(), Lifetime::eTransient, Unwritten::eClear);
	builder.pass<NoBody>("draw").kind(PassKind::eGraphics).writes(color, Access::eColorWrite);
	auto compiled = compile(std::move(decl));

	DeviceBlockSource source { device() };
	ResourcePool pool { source };
	FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, target };
	state.activate();

	StubPipeline stub {};
	ProbeBody probe {};
	const std::array<ptr<PassBody>, 1uz> bodies { &probe };
	const std::array<nmpt<const engine::accel::AccelerationPipeline>, 1uz> pipelines { &stub };

	CommandPools pools { device() };
	Executor executor { device(), *_scheduler, pools, nullptr, make_uptr<driver::vk::VkRCmdTranslator>() };
	driver::vk::VkTimeline timeline { device()->vkDevice() };
	ASSERT_TRUE(runFrame(executor, *compiled, state, timeline, {}, bodies, {}, pipelines).finished);
	const auto r = state.resource(color);
	ASSERT_TRUE(r.has_value() && r->views != nullptr);
	const auto v = r->views->get(whole(color));
	EXPECT_TRUE(v);
	EXPECT_EQ(v, r->views->get(whole(color)));
	executor.retire(0uL, timeline);
	timeline.shutdown();
	EXPECT_TRUE(eventually(_finished, _spawned.load()));
	device()->graphicsQueue()->vkQueue().waitIdle();

	EXPECT_EQ(probe.pipeline.get(), &stub);
	EXPECT_TRUE(validation().messages().empty());
}

TEST_F(ExecutorGpu, PersistentViewFollowsReplacement) {
	DeviceBlockSource source { device() };
	ResourcePool pool { source };
	PersistentStore store { device(), pool, [](StringView) { return 0uLL; } };
	ResourceDesc desc = squareImage();

	const auto first = store.history("taa", 7uLL, desc, target, 0uLL);
	ASSERT_NE(first.write, nullptr);
	ASSERT_NE(first.write->resource.views, nullptr);
	const auto oldView = first.write->resource.views->get(whole(ResourceHandle { 0 }));
	EXPECT_TRUE(oldView);

	// another description under the same name replaces the entry; the old views die with the old image
	std::get<ImageDesc>(desc).layers = 2;
	const auto destroyedBefore = ViewCache::destroyedCount();
	const auto second = store.history("taa", 7uLL, desc, target, 1uLL);
	ASSERT_NE(second.write, nullptr);
	ASSERT_NE(second.write->resource.views, nullptr);
	const auto view = second.write->resource.views->get(whole(ResourceHandle { 0 }));
	EXPECT_TRUE(view);
	EXPECT_NE(view, oldView);
	// a replaced entry, target-scoped too, lives until its discard: frames still in flight may read it
	EXPECT_EQ(ViewCache::destroyedCount(), destroyedBefore);
	store.discard(store.takeReplaced());
	EXPECT_GT(ViewCache::destroyedCount(), destroyedBefore);
	EXPECT_TRUE(second.write->resource.views->get(whole(ResourceHandle { 0 })) == view);
	device()->graphicsQueue()->vkQueue().waitIdle();
	EXPECT_TRUE(validation().messages().empty());
}

TEST_F(ExecutorGpu, PersistentViewOfDepthFormatCarriesDepthOnly) {
	DeviceBlockSource source { device() };
	ResourcePool pool { source };
	PersistentStore store { device(), pool, [](StringView) { return 0uLL; } };
	auto image = squareImage();
	const auto stencilProps = device()->vkPhysicalDevice().getFormatProperties(vk::Format::eD32SfloatS8Uint).optimalTilingFeatures;
	image.format = (stencilProps & vk::FormatFeatureFlagBits::eDepthStencilAttachment) ? vk::Format::eD32SfloatS8Uint : vk::Format::eD32Sfloat;

	const auto entry = store.history("depth", 9uLL, ResourceDesc { image }, target, 0uLL);
	ASSERT_NE(entry.write, nullptr);
	ASSERT_NE(entry.write->resource.views, nullptr);
	EXPECT_TRUE(entry.write->resource.views->get(whole(ResourceHandle { 0 })));
	auto stencil = whole(ResourceHandle { 0 });
	stencil.aspect = vk::ImageAspectFlagBits::eColor;
	EXPECT_ANY_THROW((void)entry.write->resource.views->get(stencil));
	device()->graphicsQueue()->vkQueue().waitIdle();
	EXPECT_TRUE(validation().messages().empty());
}

TEST_F(ExecutorGpu, PersistentViewOfVolumeIs3D) {
	DeviceBlockSource source { device() };
	ResourcePool pool { source };
	PersistentStore store { device(), pool, [](StringView) { return 0uLL; } };
	auto image = squareImage();
	image.extent.fixed = math::uivec3 { side, side, 2 };

	const auto entry = store.history("volume", 11uLL, ResourceDesc { image }, target, 0uLL);
	ASSERT_NE(entry.write, nullptr);
	ASSERT_NE(entry.write->resource.views, nullptr);
	EXPECT_TRUE(entry.write->resource.views->get(whole(ResourceHandle { 0 })));
	device()->graphicsQueue()->vkQueue().waitIdle();
	EXPECT_TRUE(validation().messages().empty());
}

TEST_F(ExecutorGpu, CubeImageViewsWholeAndFaces) {
	DeviceBlockSource source { device() };
	ResourcePool pool { source };
	PersistentStore store { device(), pool, [](StringView) { return 0uLL; } };
	ResourceDesc desc = squareImage();
	std::get<ImageDesc>(desc).layers = 6u;
	std::get<ImageDesc>(desc).mips = 2u;
	std::get<ImageDesc>(desc).cube = true;

	const auto entry = store.history("cube", 9uLL, desc, target, 0uLL);
	ASSERT_NE(entry.write, nullptr);
	ASSERT_NE(entry.write->resource.views, nullptr);
	auto& views = *entry.write->resource.views;
	const auto cube = views.get(whole(ResourceHandle { 0 }));
	const auto face = views.get(ResourceView { ResourceHandle { 0 }, Range { 1u, 1u }, Range { 3u, 1u }, vk::ImageAspectFlagBits::eColor });
	EXPECT_TRUE(cube);
	EXPECT_TRUE(face);
	EXPECT_NE(cube, face);
	device()->graphicsQueue()->vkQueue().waitIdle();
	EXPECT_TRUE(validation().messages().empty());
}

namespace {
	/** glslc output: samples texture 0 through sampler 1 into storage image 2. */
	inline constexpr static u32 sampleSpirv[] = {0x07230203,0x00010000,0x000d000b,0x00000032,
0x00000000,0x00020011,0x00000001,0x0006000b,
0x00000001,0x4c534c47,0x6474732e,0x3035342e,
0x00000000,0x0003000e,0x00000000,0x00000001,
0x0006000f,0x00000005,0x00000004,0x6e69616d,
0x00000000,0x0000000d,0x00060010,0x00000004,
0x00000011,0x00000004,0x00000004,0x00000001,
0x00030003,0x00000002,0x000001c2,0x000a0004,
0x475f4c47,0x4c474f4f,0x70635f45,0x74735f70,
0x5f656c79,0x656e696c,0x7269645f,0x69746365,
0x00006576,0x00080004,0x475f4c47,0x4c474f4f,
0x6e695f45,0x64756c63,0x69645f65,0x74636572,
0x00657669,0x00040005,0x00000004,0x6e69616d,
0x00000000,0x00030005,0x00000009,0x00007675,
0x00080005,0x0000000d,0x475f6c67,0x61626f6c,
0x766e496c,0x7461636f,0x496e6f69,0x00000044,
0x00040005,0x0000001a,0x4974756f,0x0000676d,
0x00030005,0x00000023,0x00786574,0x00030005,
0x00000027,0x00706d73,0x00040047,0x0000000d,
0x0000000b,0x0000001c,0x00030047,0x0000001a,
0x00000019,0x00040047,0x0000001a,0x00000021,
0x00000002,0x00040047,0x0000001a,0x00000022,
0x00000000,0x00040047,0x00000023,0x00000021,
0x00000000,0x00040047,0x00000023,0x00000022,
0x00000000,0x00040047,0x00000027,0x00000021,
0x00000001,0x00040047,0x00000027,0x00000022,
0x00000000,0x00040047,0x00000031,0x0000000b,
0x00000019,0x00020013,0x00000002,0x00030021,
0x00000003,0x00000002,0x00030016,0x00000006,
0x00000020,0x00040017,0x00000007,0x00000006,
0x00000002,0x00040020,0x00000008,0x00000007,
0x00000007,0x00040015,0x0000000a,0x00000020,
0x00000000,0x00040017,0x0000000b,0x0000000a,
0x00000003,0x00040020,0x0000000c,0x00000001,
0x0000000b,0x0004003b,0x0000000c,0x0000000d,
0x00000001,0x00040017,0x0000000e,0x0000000a,
0x00000002,0x0004002b,0x00000006,0x00000012,
0x3f000000,0x0004002b,0x00000006,0x00000015,
0x41800000,0x00090019,0x00000018,0x00000006,
0x00000001,0x00000000,0x00000000,0x00000000,
0x00000002,0x00000004,0x00040020,0x00000019,
0x00000000,0x00000018,0x0004003b,0x00000019,
0x0000001a,0x00000000,0x00040015,0x0000001e,
0x00000020,0x00000001,0x00040017,0x0000001f,
0x0000001e,0x00000002,0x00090019,0x00000021,
0x00000006,0x00000001,0x00000000,0x00000000,
0x00000000,0x00000001,0x00000000,0x00040020,
0x00000022,0x00000000,0x00000021,0x0004003b,
0x00000022,0x00000023,0x00000000,0x0002001a,
0x00000025,0x00040020,0x00000026,0x00000000,
0x00000025,0x0004003b,0x00000026,0x00000027,
0x00000000,0x0003001b,0x00000029,0x00000021,
0x0004002b,0x00000006,0x0000002c,0x00000000,
0x00040017,0x0000002d,0x00000006,0x00000004,
0x0004002b,0x0000000a,0x0000002f,0x00000004,
0x0004002b,0x0000000a,0x00000030,0x00000001,
0x0006002c,0x0000000b,0x00000031,0x0000002f,
0x0000002f,0x00000030,0x00050036,0x00000002,
0x00000004,0x00000000,0x00000003,0x000200f8,
0x00000005,0x0004003b,0x00000008,0x00000009,
0x00000007,0x0004003d,0x0000000b,0x0000000f,
0x0000000d,0x0007004f,0x0000000e,0x00000010,
0x0000000f,0x0000000f,0x00000000,0x00000001,
0x00040070,0x00000007,0x00000011,0x00000010,
0x00050050,0x00000007,0x00000013,0x00000012,
0x00000012,0x00050081,0x00000007,0x00000014,
0x00000011,0x00000013,0x00050050,0x00000007,
0x00000016,0x00000015,0x00000015,0x00050088,
0x00000007,0x00000017,0x00000014,0x00000016,
0x0003003e,0x00000009,0x00000017,0x0004003d,
0x00000018,0x0000001b,0x0000001a,0x0004003d,
0x0000000b,0x0000001c,0x0000000d,0x0007004f,
0x0000000e,0x0000001d,0x0000001c,0x0000001c,
0x00000000,0x00000001,0x0004007c,0x0000001f,
0x00000020,0x0000001d,0x0004003d,0x00000021,
0x00000024,0x00000023,0x0004003d,0x00000025,
0x00000028,0x00000027,0x00050056,0x00000029,
0x0000002a,0x00000024,0x00000028,0x0004003d,
0x00000007,0x0000002b,0x00000009,0x00070058,
0x0000002d,0x0000002e,0x0000002a,0x0000002b,
0x00000002,0x0000002c,0x00040063,0x0000001b,
0x00000020,0x0000002e,0x000100fd,0x00010038}
;
	/** glslc output: writes uniform block vec4 (binding 1) into storage image 0. */
	inline constexpr static u32 uniformSpirv[] = {0x07230203,0x00010000,0x000d000b,0x00000020,
0x00000000,0x00020011,0x00000001,0x0006000b,
0x00000001,0x4c534c47,0x6474732e,0x3035342e,
0x00000000,0x0003000e,0x00000000,0x00000001,
0x0006000f,0x00000005,0x00000004,0x6e69616d,
0x00000000,0x0000000e,0x00060010,0x00000004,
0x00000011,0x00000004,0x00000004,0x00000001,
0x00030003,0x00000002,0x000001c2,0x000a0004,
0x475f4c47,0x4c474f4f,0x70635f45,0x74735f70,
0x5f656c79,0x656e696c,0x7269645f,0x69746365,
0x00006576,0x00080004,0x475f4c47,0x4c474f4f,
0x6e695f45,0x64756c63,0x69645f65,0x74636572,
0x00657669,0x00040005,0x00000004,0x6e69616d,
0x00000000,0x00040005,0x00000009,0x4974756f,
0x0000676d,0x00080005,0x0000000e,0x475f6c67,
0x61626f6c,0x766e496c,0x7461636f,0x496e6f69,
0x00000044,0x00040005,0x00000016,0x61726150,
0x0000736d,0x00050006,0x00000016,0x00000000,
0x6f6c6f63,0x00000072,0x00040005,0x00000018,
0x61726170,0x0000736d,0x00030047,0x00000009,
0x00000019,0x00040047,0x00000009,0x00000021,
0x00000000,0x00040047,0x00000009,0x00000022,
0x00000000,0x00040047,0x0000000e,0x0000000b,
0x0000001c,0x00030047,0x00000016,0x00000002,
0x00050048,0x00000016,0x00000000,0x00000023,
0x00000000,0x00040047,0x00000018,0x00000021,
0x00000001,0x00040047,0x00000018,0x00000022,
0x00000000,0x00040047,0x0000001f,0x0000000b,
0x00000019,0x00020013,0x00000002,0x00030021,
0x00000003,0x00000002,0x00030016,0x00000006,
0x00000020,0x00090019,0x00000007,0x00000006,
0x00000001,0x00000000,0x00000000,0x00000000,
0x00000002,0x00000004,0x00040020,0x00000008,
0x00000000,0x00000007,0x0004003b,0x00000008,
0x00000009,0x00000000,0x00040015,0x0000000b,
0x00000020,0x00000000,0x00040017,0x0000000c,
0x0000000b,0x00000003,0x00040020,0x0000000d,
0x00000001,0x0000000c,0x0004003b,0x0000000d,
0x0000000e,0x00000001,0x00040017,0x0000000f,
0x0000000b,0x00000002,0x00040015,0x00000012,
0x00000020,0x00000001,0x00040017,0x00000013,
0x00000012,0x00000002,0x00040017,0x00000015,
0x00000006,0x00000004,0x0003001e,0x00000016,
0x00000015,0x00040020,0x00000017,0x00000002,
0x00000016,0x0004003b,0x00000017,0x00000018,
0x00000002,0x0004002b,0x00000012,0x00000019,
0x00000000,0x00040020,0x0000001a,0x00000002,
0x00000015,0x0004002b,0x0000000b,0x0000001d,
0x00000004,0x0004002b,0x0000000b,0x0000001e,
0x00000001,0x0006002c,0x0000000c,0x0000001f,
0x0000001d,0x0000001d,0x0000001e,0x00050036,
0x00000002,0x00000004,0x00000000,0x00000003,
0x000200f8,0x00000005,0x0004003d,0x00000007,
0x0000000a,0x00000009,0x0004003d,0x0000000c,
0x00000010,0x0000000e,0x0007004f,0x0000000f,
0x00000011,0x00000010,0x00000010,0x00000000,
0x00000001,0x0004007c,0x00000013,0x00000014,
0x00000011,0x00050041,0x0000001a,0x0000001b,
0x00000018,0x00000019,0x0004003d,0x00000015,
0x0000001c,0x0000001b,0x00040063,0x0000000a,
0x00000014,0x0000001c,0x000100fd,0x00010038}
;
	/** glslc output: writes push constant vec4 into storage image 0. */
	inline constexpr static u32 pushSpirv[] = {0x07230203,0x00010000,0x000d000b,0x00000020,
0x00000000,0x00020011,0x00000001,0x0006000b,
0x00000001,0x4c534c47,0x6474732e,0x3035342e,
0x00000000,0x0003000e,0x00000000,0x00000001,
0x0006000f,0x00000005,0x00000004,0x6e69616d,
0x00000000,0x0000000e,0x00060010,0x00000004,
0x00000011,0x00000004,0x00000004,0x00000001,
0x00030003,0x00000002,0x000001c2,0x000a0004,
0x475f4c47,0x4c474f4f,0x70635f45,0x74735f70,
0x5f656c79,0x656e696c,0x7269645f,0x69746365,
0x00006576,0x00080004,0x475f4c47,0x4c474f4f,
0x6e695f45,0x64756c63,0x69645f65,0x74636572,
0x00657669,0x00040005,0x00000004,0x6e69616d,
0x00000000,0x00040005,0x00000009,0x4974756f,
0x0000676d,0x00080005,0x0000000e,0x475f6c67,
0x61626f6c,0x766e496c,0x7461636f,0x496e6f69,
0x00000044,0x00030005,0x00000016,0x00000050,
0x00040006,0x00000016,0x00000000,0x00000076,
0x00030005,0x00000018,0x00006370,0x00030047,
0x00000009,0x00000019,0x00040047,0x00000009,
0x00000021,0x00000000,0x00040047,0x00000009,
0x00000022,0x00000000,0x00040047,0x0000000e,
0x0000000b,0x0000001c,0x00030047,0x00000016,
0x00000002,0x00050048,0x00000016,0x00000000,
0x00000023,0x00000000,0x00040047,0x0000001f,
0x0000000b,0x00000019,0x00020013,0x00000002,
0x00030021,0x00000003,0x00000002,0x00030016,
0x00000006,0x00000020,0x00090019,0x00000007,
0x00000006,0x00000001,0x00000000,0x00000000,
0x00000000,0x00000002,0x00000004,0x00040020,
0x00000008,0x00000000,0x00000007,0x0004003b,
0x00000008,0x00000009,0x00000000,0x00040015,
0x0000000b,0x00000020,0x00000000,0x00040017,
0x0000000c,0x0000000b,0x00000003,0x00040020,
0x0000000d,0x00000001,0x0000000c,0x0004003b,
0x0000000d,0x0000000e,0x00000001,0x00040017,
0x0000000f,0x0000000b,0x00000002,0x00040015,
0x00000012,0x00000020,0x00000001,0x00040017,
0x00000013,0x00000012,0x00000002,0x00040017,
0x00000015,0x00000006,0x00000004,0x0003001e,
0x00000016,0x00000015,0x00040020,0x00000017,
0x00000009,0x00000016,0x0004003b,0x00000017,
0x00000018,0x00000009,0x0004002b,0x00000012,
0x00000019,0x00000000,0x00040020,0x0000001a,
0x00000009,0x00000015,0x0004002b,0x0000000b,
0x0000001d,0x00000004,0x0004002b,0x0000000b,
0x0000001e,0x00000001,0x0006002c,0x0000000c,
0x0000001f,0x0000001d,0x0000001d,0x0000001e,
0x00050036,0x00000002,0x00000004,0x00000000,
0x00000003,0x000200f8,0x00000005,0x0004003d,
0x00000007,0x0000000a,0x00000009,0x0004003d,
0x0000000c,0x00000010,0x0000000e,0x0007004f,
0x0000000f,0x00000011,0x00000010,0x00000010,
0x00000000,0x00000001,0x0004007c,0x00000013,
0x00000014,0x00000011,0x00050041,0x0000001a,
0x0000001b,0x00000018,0x00000019,0x0004003d,
0x00000015,0x0000001c,0x0000001b,0x00040063,
0x0000000a,0x00000014,0x0000001c,0x000100fd,
0x00010038}
;

	using engine::accel::BindType;

	/** Raw compute pipeline plus the binding layout the v2 commit path reads from the accel pipeline. */
	struct BoundCompute {
		BoundCompute(vk::Device dev_, std::span<const u32> code_, std::span<const vk::DescriptorSetLayoutBinding> bindings_, u32 pushSize_,
			std::span<const BindType> types_, std::span<const char* const> names_) :
			dev(dev_) {
			module = dev.createShaderModule({ {}, code_.size_bytes(), code_.data() });
			setLayout = dev.createDescriptorSetLayout({ {}, static_cast<u32>(bindings_.size()), bindings_.data() });
			const vk::PushConstantRange range { vk::ShaderStageFlagBits::eCompute, 0uL, pushSize_ };
			layout = dev.createPipelineLayout({ {}, 1uL, &setLayout, pushSize_ ? 1uL : 0uL, &range });
			pipe = dev.createComputePipeline(
				{}, { {}, vk::PipelineShaderStageCreateInfo { {}, vk::ShaderStageFlagBits::eCompute, module, "main" }, layout }
			).value;

			engine::accel::BindGroup group {};
			group.drvAux = reinterpret_cast<ptr<void>>(static_cast<VkDescriptorSetLayout>(setLayout));
			for (auto i = 0uz; i < names_.size(); ++i) {
				group.elements.push_back({ String { names_[i] }, types_[i] });
			}

			engine::accel::BindLayout bindLayout {};
			bindLayout.groups.push_back(std::move(group));
			if (pushSize_) {
				bindLayout.constants.push_back({ engine::accel::StageFlags { engine::accel::StageFlagBits::eCompute }, 0u, pushSize_ });
			}

			compute = make_smr<engine::accel::VkComputePipeline>(
				smr<const engine::accel::AccelerationEffect> {}, nullptr /* the rig owns and destroys the handles */
			);
			compute->_vkPipeLayout = reinterpret_cast<decltype(compute->_vkPipeLayout)>(static_cast<VkPipelineLayout>(layout));
			compute->_vkPipe = reinterpret_cast<decltype(compute->_vkPipe)>(static_cast<VkPipeline>(pipe));
			compute->setBindingLayout(std::move(bindLayout));
		}

		~BoundCompute() {
			dev.destroyPipeline(pipe);
			dev.destroyPipelineLayout(layout);
			dev.destroyDescriptorSetLayout(setLayout);
			dev.destroyShaderModule(module);
		}

		vk::Device dev;
		vk::ShaderModule module;
		vk::DescriptorSetLayout setLayout;
		vk::PipelineLayout layout;
		vk::Pipeline pipe;
		smr<engine::accel::VkComputePipeline> compute;

		[[nodiscard]] nmpt<const engine::accel::AccelerationPipeline> pipeline() const noexcept { return compute.get(); }

		[[nodiscard]] smr<const engine::accel::ComputePipeline> handle() const { return clone(compute).into<engine::accel::ComputePipeline>(); }
	};

	void storeBufferReadback(ref<PassContext> c_, vk::Buffer src_, vk::Buffer dst_) {
		c_.commands().lambda(
			[=](ref<engine::accel::AccelCommandBuffer> cmd_) {
				cmd_.vkCommandBuffer().copyBuffer(src_, dst_, vk::BufferCopy { 0uLL, 0uLL, side * side * 4uLL });
			}
		);
	}

	/** Fills the buffer with a word pattern (own pass), uploads in the next transfer pass, copies back to the host in the last. */
	template <typename Frame_>
	std::vector<std::byte> uploadAndReadBack(
		ref<const sptr<engine::graphics::Device>> device_,
		ref<engine::Scheduler> scheduler_,
		Frame_&& frame_,
		const u64 size_,
		const std::span<const engine::graphics::BufferRegion> regions_,
		const std::span<const std::byte> bytes_,
		const u32 fillWord_
	) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto buffer = builder.resource(
			"buffer",
			BufferDesc { .size = SizeRule { .mode = SizeRule::Mode::eFixed, .bytes = size_ } },
			Lifetime::eTransient,
			Unwritten::eClear
		);
		builder.pass<NoBody>("fill").kind(PassKind::eTransfer).writes(buffer, Access::eTransferDst);
		builder.pass<NoBody>("upload").kind(PassKind::eTransfer).writes(buffer, Access::eTransferDst);
		builder.pass<NoBody>("readback").kind(PassKind::eTransfer).reads(buffer, Access::eTransferSrc);
		auto compiled = compile(std::move(decl));
		EXPECT_EQ(compiled->passes().size(), 3uz);

		auto blockSource = DeviceBlockSource { device_ };
		auto pool = ResourcePool { blockSource };
		auto state = FrameState { device_, pool, compiled, [](StringView) { return 0uLL; }, target };
		state.activate();
		const auto graphBuffer = state.resource(buffer)->buffer;
		auto out = HostBuffer { device_, size_, VK_BUFFER_USAGE_TRANSFER_DST_BIT };

		auto fillBody = LambdaBody {
			[&](ref<PassContext> c_) {
				c_.commands().lambda(
					[=](ref<engine::accel::AccelCommandBuffer> cmd_) {
						cmd_.vkCommandBuffer().fillBuffer(graphBuffer, 0uLL, size_, fillWord_);
					}
				);
			}
		};
		auto uploadBody = LambdaBody { [&](ref<PassContext> c_) { c_.commands().uploadBuffer(buffer, regions_, bytes_); } };
		auto readBody = LambdaBody {
			[&](ref<PassContext> c_) {
				c_.commands().lambda(
					[=, target = out.buffer.buffer](ref<engine::accel::AccelCommandBuffer> cmd_) {
						cmd_.vkCommandBuffer().copyBuffer(graphBuffer, target, vk::BufferCopy { 0uLL, 0uLL, size_ });
					}
				);
			}
		};
		const auto all = std::array<ptr<PassBody>, 3> { &fillBody, &uploadBody, &readBody };
		auto bodies = std::array<ptr<PassBody>, 3> {};
		for (auto i = 0uz; i < 3uz; ++i) {
			bodies[i] = all[compiled->passes()[i].index];
		}

		auto pools = CommandPools { device_ };
		auto executor = Executor { device_, scheduler_, pools, nullptr, make_uptr<driver::vk::VkRCmdTranslator>() };
		auto timeline = driver::vk::VkTimeline { device_->vkDevice() };
		frame_(executor, *compiled, state, timeline, std::span<ptr<PassBody>> { bodies });

		const ptr<const std::byte> raw = reinterpret_cast<ptr<const std::byte>>(out.words().data());
		auto result = std::vector<std::byte>(raw, raw + size_);
		executor.retire(0uL, timeline);
		return result;
	}

	void storeReadback(ref<PassContext> c_, vk::Image image_, vk::Buffer buffer_) {
		c_.commands().lambda(
			[=](ref<engine::accel::AccelCommandBuffer> cmd_) {
				const auto region = vk::BufferImageCopy {
					0uLL, 0uL, 0uL, vk::ImageSubresourceLayers { vk::ImageAspectFlagBits::eColor, 0uL, 0uL, 1uL },
					vk::Offset3D { 0L, 0L, 0L }, vk::Extent3D { side, side, 1uL }
				};
				cmd_.vkCommandBuffer().copyImageToBuffer(image_, vk::ImageLayout::eTransferSrcOptimal, buffer_, region);
			}
		);
	}
}

TEST_F(ExecutorGpu, BodySamplesGraphImage) {
	Declaration decl {};
	BlockBuilder builder { decl };
	const auto source = builder.resource("source", squareImage(), Lifetime::eTransient, Unwritten::eClear);
	const auto dest = builder.resource("dest", squareImage(), Lifetime::eTransient, Unwritten::eClear);
	builder.pass<NoBody>("clear").kind(PassKind::eTransfer).writes(source, Access::eTransferDst);
	builder.pass<NoBody>("sample").kind(PassKind::eCompute).reads(source, Access::eSampled).writes(dest, Access::eStorageWrite);
	const auto staging = builder.resource("staging", BufferDesc { .size = SizeRule { .mode = SizeRule::Mode::eFixed, .bytes = side * side * 4uLL } }, Lifetime::eTransient, Unwritten::eClear);
	builder.pass<NoBody>("copy").kind(PassKind::eTransfer).reads(dest, Access::eTransferSrc).writes(staging, Access::eTransferDst);
	builder.pass<NoBody>("readback").kind(PassKind::eTransfer).reads(staging, Access::eTransferSrc);
	auto compiled = compile(std::move(decl));
	ASSERT_EQ(compiled->passes().size(), 4uz);

	DeviceBlockSource blockSource { device() };
	ResourcePool pool { blockSource };
	FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, target };
	state.activate();
	const auto sourceImage = state.resource(source)->image;
	const auto stagingBuffer = state.resource(staging)->buffer;

	const auto bindings = std::array {
		vk::DescriptorSetLayoutBinding { 0uL, vk::DescriptorType::eSampledImage, 1uL, vk::ShaderStageFlagBits::eCompute },
		vk::DescriptorSetLayoutBinding { 1uL, vk::DescriptorType::eSampler, 1uL, vk::ShaderStageFlagBits::eCompute },
		vk::DescriptorSetLayoutBinding { 2uL, vk::DescriptorType::eStorageImage, 1uL, vk::ShaderStageFlagBits::eCompute }
	};
	const auto types = std::array { BindType::eTexture, BindType::eTextureSampler, BindType::eStorageImage };
	const auto names = std::array<const char*, 3> { "tex", "smp", "outImg" };
	BoundCompute rig { device()->vkDevice(), sampleSpirv, bindings, 0u, types, names };

	HostBuffer out { device(), side * side * 4uLL, VK_BUFFER_USAGE_TRANSFER_DST_BIT };
	const auto id = [](ptr<const char> n_) { return StringView { n_ }; };

	LambdaBody clearBody {
		[&](ref<PassContext> c_) {
			c_.commands().lambda(
				[=](ref<engine::accel::AccelCommandBuffer> cmd_) {
					const vk::ClearColorValue color { std::array { 0.25F, 0.5F, 0.75F, 1.F } };
					const auto range = vk::ImageSubresourceRange { vk::ImageAspectFlagBits::eColor, 0uL, 1uL, 0uL, 1uL };
					cmd_.vkCommandBuffer().clearColorImage(sourceImage, vk::ImageLayout::eTransferDstOptimal, &color, 1uL, &range);
				}
			);
		}
	};
	LambdaBody sampleBody {
		[&](ref<PassContext> c_) {
			auto& cmd = c_.commands();
			cmd.bindComputePipeline(rig.handle());
			cmd.bindImage(id("tex"), whole(source));
			cmd.bindSampler(id("smp"), engine::graphics::SamplerDesc {});
			cmd.bindImage(id("outImg"), whole(dest));
			cmd.dispatch(side / 4uL, side / 4uL, 1uL);
		}
	};
	LambdaBody copyBody { [&](ref<PassContext> c_) { c_.commands().copy(whole(dest), staging, side, side, 1uL); } };
	LambdaBody readbackBody { [&](ref<PassContext> c_) { storeBufferReadback(c_, stagingBuffer, out.buffer.buffer); } };

	const auto all = std::array<ptr<PassBody>, 4> { &clearBody, &sampleBody, &copyBody, &readbackBody };
	std::array<ptr<PassBody>, 4> bodies {};
	for (auto i = 0uz; i < 4uz; ++i) { bodies[i] = all[compiled->passes()[i].index]; }

	CommandPools pools { device() };
	Executor executor { device(), *_scheduler, pools, nullptr, make_uptr<driver::vk::VkRCmdTranslator>() };
	driver::vk::VkTimeline timeline { device()->vkDevice() };
	const std::array<nmpt<const engine::accel::AccelerationPipeline>, 4> pipelines { nullptr, rig.pipeline(), nullptr, nullptr };
	std::array<nmpt<const engine::accel::AccelerationPipeline>, 4> ordered {};
	for (auto i = 0uz; i < 4uz; ++i) { ordered[i] = pipelines[compiled->passes()[i].index]; }

	const auto outcome = runFrame(executor, *compiled, state, timeline, {}, bodies, {}, ordered);
	EXPECT_TRUE(outcome.finished);
	EXPECT_FALSE(outcome.threw);
	timeline.shutdown();
	EXPECT_TRUE(eventually(_finished, _spawned.load()));
	device()->graphicsQueue()->vkQueue().waitIdle();
	ASSERT_TRUE(outcome.finished);

	const auto words = out.words();
	const std::array<u32, 4> expected { 64uL, 128uL, 191uL, 255uL };
	for (auto i = 0uz; i < static_cast<size_t>(side) * side; ++i) {
		for (auto ch = 0uz; ch < 4uz; ++ch) {
			const auto got = (words[i] >> (8uL * ch)) & 0xFFuL;
			ASSERT_LE(got > expected[ch] ? got - expected[ch] : expected[ch] - got, 1uL) << "pixel " << i << " channel " << ch;
		}
	}

	executor.retire(0uL, timeline);
	EXPECT_TRUE(validation().messages().empty());
}

TEST_F(ExecutorGpu, BodySamplesExternalMaterialImage) {
	Declaration decl {};
	BlockBuilder builder { decl };
	const auto dest = builder.resource("dest", squareImage(), Lifetime::eTransient, Unwritten::eClear);
	builder.pass<NoBody>("sample").kind(PassKind::eCompute).writes(dest, Access::eStorageWrite);
	const auto staging = builder.resource("staging", BufferDesc { .size = SizeRule { .mode = SizeRule::Mode::eFixed, .bytes = side * side * 4uLL } }, Lifetime::eTransient, Unwritten::eClear);
	builder.pass<NoBody>("copy").kind(PassKind::eTransfer).reads(dest, Access::eTransferSrc).writes(staging, Access::eTransferDst);
	builder.pass<NoBody>("readback").kind(PassKind::eTransfer).reads(staging, Access::eTransferSrc);
	auto compiled = compile(std::move(decl));
	ASSERT_EQ(compiled->passes().size(), 3uz);

	DeviceBlockSource blockSource { device() };
	ResourcePool pool { blockSource };
	FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, target };
	state.activate();
	FlatImage material { device(), { 0.25F, 0.5F, 0.75F, 1.F } };
	const auto stagingBuffer = state.resource(staging)->buffer;

	const auto bindings = std::array {
		vk::DescriptorSetLayoutBinding { 0uL, vk::DescriptorType::eSampledImage, 1uL, vk::ShaderStageFlagBits::eCompute },
		vk::DescriptorSetLayoutBinding { 1uL, vk::DescriptorType::eSampler, 1uL, vk::ShaderStageFlagBits::eCompute },
		vk::DescriptorSetLayoutBinding { 2uL, vk::DescriptorType::eStorageImage, 1uL, vk::ShaderStageFlagBits::eCompute }
	};
	const auto types = std::array { BindType::eTexture, BindType::eTextureSampler, BindType::eStorageImage };
	const auto names = std::array<const char*, 3> { "mat-static-0", "smp", "outImg" };
	BoundCompute rig { device()->vkDevice(), sampleSpirv, bindings, 0u, types, names };

	HostBuffer out { device(), side * side * 4uLL, VK_BUFFER_USAGE_TRANSFER_DST_BIT };
	const auto id = [](ptr<const char> n_) { return StringView { n_ }; };

	LambdaBody sampleBody {
		[&](ref<PassContext> c_) {
			auto& cmd = c_.commands();
			cmd.bindComputePipeline(rig.handle());
			cmd.bindMaterialImage(id("mat-static-0"), material.view());
			cmd.bindSampler(id("smp"), engine::graphics::SamplerDesc {});
			cmd.bindImage(id("outImg"), whole(dest));
			cmd.dispatch(side / 4uL, side / 4uL, 1uL);
		}
	};
	LambdaBody copyBody { [&](ref<PassContext> c_) { c_.commands().copy(whole(dest), staging, side, side, 1uL); } };
	LambdaBody readbackBody { [&](ref<PassContext> c_) { storeBufferReadback(c_, stagingBuffer, out.buffer.buffer); } };

	const auto all = std::array<ptr<PassBody>, 3> { &sampleBody, &copyBody, &readbackBody };
	std::array<ptr<PassBody>, 3> bodies {};
	for (auto i = 0uz; i < 3uz; ++i) { bodies[i] = all[compiled->passes()[i].index]; }

	CommandPools pools { device() };
	Executor executor { device(), *_scheduler, pools, nullptr, make_uptr<driver::vk::VkRCmdTranslator>() };
	driver::vk::VkTimeline timeline { device()->vkDevice() };
	const std::array<nmpt<const engine::accel::AccelerationPipeline>, 3> pipelines { rig.pipeline(), nullptr, nullptr };
	std::array<nmpt<const engine::accel::AccelerationPipeline>, 3> ordered {};
	for (auto i = 0uz; i < 3uz; ++i) { ordered[i] = pipelines[compiled->passes()[i].index]; }

	const auto outcome = runFrame(executor, *compiled, state, timeline, {}, bodies, {}, ordered);
	EXPECT_TRUE(outcome.finished);
	EXPECT_FALSE(outcome.threw);
	timeline.shutdown();
	EXPECT_TRUE(eventually(_finished, _spawned.load()));
	device()->graphicsQueue()->vkQueue().waitIdle();
	ASSERT_TRUE(outcome.finished);

	const auto words = out.words();
	const std::array<u32, 4> expected { 64uL, 128uL, 191uL, 255uL };
	for (auto i = 0uz; i < static_cast<size_t>(side) * side; ++i) {
		for (auto ch = 0uz; ch < 4uz; ++ch) {
			const auto got = (words[i] >> (8uL * ch)) & 0xFFuL;
			ASSERT_LE(got > expected[ch] ? got - expected[ch] : expected[ch] - got, 1uL) << "pixel " << i << " channel " << ch;
		}
	}

	executor.retire(0uL, timeline);
	EXPECT_TRUE(validation().messages().empty());
}

TEST_F(ExecutorGpu, ExternalImageOnStorageSlotThrows) {
	Declaration decl {};
	BlockBuilder builder { decl };
	const auto dest = builder.resource("dest", squareImage(), Lifetime::eTransient, Unwritten::eClear);
	builder.pass<NoBody>("sample").kind(PassKind::eCompute).writes(dest, Access::eStorageWrite);
	const auto staging = builder.resource("staging", BufferDesc { .size = SizeRule { .mode = SizeRule::Mode::eFixed, .bytes = side * side * 4uLL } }, Lifetime::eTransient, Unwritten::eClear);
	builder.pass<NoBody>("copy").kind(PassKind::eTransfer).reads(dest, Access::eTransferSrc).writes(staging, Access::eTransferDst);
	builder.pass<NoBody>("readback").kind(PassKind::eTransfer).reads(staging, Access::eTransferSrc);
	auto compiled = compile(std::move(decl));
	ASSERT_EQ(compiled->passes().size(), 3uz);

	DeviceBlockSource blockSource { device() };
	ResourcePool pool { blockSource };
	FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, target };
	state.activate();
	FlatImage material { device(), { 0.25F, 0.5F, 0.75F, 1.F } };
	const auto stagingBuffer = state.resource(staging)->buffer;

	const auto bindings = std::array {
		vk::DescriptorSetLayoutBinding { 0uL, vk::DescriptorType::eSampledImage, 1uL, vk::ShaderStageFlagBits::eCompute },
		vk::DescriptorSetLayoutBinding { 1uL, vk::DescriptorType::eSampler, 1uL, vk::ShaderStageFlagBits::eCompute },
		vk::DescriptorSetLayoutBinding { 2uL, vk::DescriptorType::eStorageImage, 1uL, vk::ShaderStageFlagBits::eCompute }
	};
	const auto types = std::array { BindType::eTexture, BindType::eTextureSampler, BindType::eStorageImage };
	const auto names = std::array<const char*, 3> { "mat-static-0", "smp", "outImg" };
	BoundCompute rig { device()->vkDevice(), sampleSpirv, bindings, 0u, types, names };

	HostBuffer out { device(), side * side * 4uLL, VK_BUFFER_USAGE_TRANSFER_DST_BIT };
	const auto id = [](ptr<const char> n_) { return StringView { n_ }; };

	LambdaBody sampleBody {
		[&](ref<PassContext> c_) {
			auto& cmd = c_.commands();
			cmd.bindComputePipeline(rig.handle());
			cmd.bindMaterialImage(id("mat-static-0"), material.view());
			cmd.bindSampler(id("smp"), engine::graphics::SamplerDesc {});
			// a storage slot is not a material entry: the translator must reject the external image
			cmd.bindMaterialImage(id("outImg"), material.view());
			cmd.dispatch(side / 4uL, side / 4uL, 1uL);
		}
	};
	LambdaBody copyBody { [&](ref<PassContext> c_) { c_.commands().copy(whole(dest), staging, side, side, 1uL); } };
	LambdaBody readbackBody { [&](ref<PassContext> c_) { storeBufferReadback(c_, stagingBuffer, out.buffer.buffer); } };

	const auto all = std::array<ptr<PassBody>, 3> { &sampleBody, &copyBody, &readbackBody };
	std::array<ptr<PassBody>, 3> bodies {};
	for (auto i = 0uz; i < 3uz; ++i) { bodies[i] = all[compiled->passes()[i].index]; }

	CommandPools pools { device() };
	Executor executor { device(), *_scheduler, pools, nullptr, make_uptr<driver::vk::VkRCmdTranslator>() };
	driver::vk::VkTimeline timeline { device()->vkDevice() };
	const std::array<nmpt<const engine::accel::AccelerationPipeline>, 3> pipelines { rig.pipeline(), nullptr, nullptr };
	std::array<nmpt<const engine::accel::AccelerationPipeline>, 3> ordered {};
	for (auto i = 0uz; i < 3uz; ++i) { ordered[i] = pipelines[compiled->passes()[i].index]; }

	const auto outcome = runFrame(executor, *compiled, state, timeline, {}, bodies, {}, ordered);
	EXPECT_TRUE(outcome.finished);
	EXPECT_TRUE(outcome.threw);
	executor.retire(0uL, timeline);
	timeline.shutdown();
	EXPECT_TRUE(eventually(_finished, _spawned.load()));
	device()->graphicsQueue()->vkQueue().waitIdle();
}

TEST_F(ExecutorGpu, BodySamplesPrefilledImage) {
	Declaration decl {};
	BlockBuilder builder { decl };
	const auto source = builder.resource("source", squareImage(), Lifetime::eTransient, Unwritten::eClear);
	const auto dest = builder.resource("dest", squareImage(), Lifetime::eTransient, Unwritten::eClear);
	builder.pass<NoBody>("clear").kind(PassKind::eTransfer).writes(source, Access::eTransferDst);
	builder.pass<NoBody>("sample").provides("smp").kind(PassKind::eCompute).reads(source, Access::eSampled).writes(dest, Access::eStorageWrite);
	// stands in for what bind() resolves from an effect interface
	decl.passes[1].resolved.push_back(ResolvedBind { "tex", whole(source) });
	const auto staging = builder.resource("staging", BufferDesc { .size = SizeRule { .mode = SizeRule::Mode::eFixed, .bytes = side * side * 4uLL } }, Lifetime::eTransient, Unwritten::eClear);
	builder.pass<NoBody>("copy").kind(PassKind::eTransfer).reads(dest, Access::eTransferSrc).writes(staging, Access::eTransferDst);
	builder.pass<NoBody>("readback").kind(PassKind::eTransfer).reads(staging, Access::eTransferSrc);
	auto compiled = compile(std::move(decl));
	ASSERT_EQ(compiled->passes().size(), 4uz);

	DeviceBlockSource blockSource { device() };
	ResourcePool pool { blockSource };
	FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, target };
	state.activate();
	const auto sourceImage = state.resource(source)->image;
	const auto stagingBuffer = state.resource(staging)->buffer;

	const auto bindings = std::array {
		vk::DescriptorSetLayoutBinding { 0uL, vk::DescriptorType::eSampledImage, 1uL, vk::ShaderStageFlagBits::eCompute },
		vk::DescriptorSetLayoutBinding { 1uL, vk::DescriptorType::eSampler, 1uL, vk::ShaderStageFlagBits::eCompute },
		vk::DescriptorSetLayoutBinding { 2uL, vk::DescriptorType::eStorageImage, 1uL, vk::ShaderStageFlagBits::eCompute }
	};
	const auto types = std::array { BindType::eTexture, BindType::eTextureSampler, BindType::eStorageImage };
	const auto names = std::array<const char*, 3> { "tex", "smp", "outImg" };
	BoundCompute rig { device()->vkDevice(), sampleSpirv, bindings, 0u, types, names };

	HostBuffer out { device(), side * side * 4uLL, VK_BUFFER_USAGE_TRANSFER_DST_BIT };
	const auto id = [](ptr<const char> n_) { return StringView { n_ }; };

	LambdaBody clearBody {
		[&](ref<PassContext> c_) {
			c_.commands().lambda(
				[=](ref<engine::accel::AccelCommandBuffer> cmd_) {
					const vk::ClearColorValue color { std::array { 0.25F, 0.5F, 0.75F, 1.F } };
					const auto range = vk::ImageSubresourceRange { vk::ImageAspectFlagBits::eColor, 0uL, 1uL, 0uL, 1uL };
					cmd_.vkCommandBuffer().clearColorImage(sourceImage, vk::ImageLayout::eTransferDstOptimal, &color, 1uL, &range);
				}
			);
		}
	};
	LambdaBody sampleBody {
		[&](ref<PassContext> c_) {
			auto& cmd = c_.commands();
			cmd.bindComputePipeline(rig.handle());
			
			cmd.bindSampler(id("smp"), engine::graphics::SamplerDesc {});
			cmd.bindImage(id("outImg"), whole(dest));
			cmd.dispatch(side / 4uL, side / 4uL, 1uL);
		}
	};
	LambdaBody copyBody { [&](ref<PassContext> c_) { c_.commands().copy(whole(dest), staging, side, side, 1uL); } };
	LambdaBody readbackBody { [&](ref<PassContext> c_) { storeBufferReadback(c_, stagingBuffer, out.buffer.buffer); } };

	const auto all = std::array<ptr<PassBody>, 4> { &clearBody, &sampleBody, &copyBody, &readbackBody };
	std::array<ptr<PassBody>, 4> bodies {};
	for (auto i = 0uz; i < 4uz; ++i) { bodies[i] = all[compiled->passes()[i].index]; }

	CommandPools pools { device() };
	Executor executor { device(), *_scheduler, pools, nullptr, make_uptr<driver::vk::VkRCmdTranslator>() };
	driver::vk::VkTimeline timeline { device()->vkDevice() };
	const std::array<nmpt<const engine::accel::AccelerationPipeline>, 4> pipelines { nullptr, rig.pipeline(), nullptr, nullptr };
	std::array<nmpt<const engine::accel::AccelerationPipeline>, 4> ordered {};
	for (auto i = 0uz; i < 4uz; ++i) { ordered[i] = pipelines[compiled->passes()[i].index]; }

	const auto outcome = runFrame(executor, *compiled, state, timeline, {}, bodies, {}, ordered);
	EXPECT_TRUE(outcome.finished);
	EXPECT_FALSE(outcome.threw);
	timeline.shutdown();
	EXPECT_TRUE(eventually(_finished, _spawned.load()));
	device()->graphicsQueue()->vkQueue().waitIdle();
	ASSERT_TRUE(outcome.finished);

	const auto words = out.words();
	const std::array<u32, 4> expected { 64uL, 128uL, 191uL, 255uL };
	for (auto i = 0uz; i < static_cast<size_t>(side) * side; ++i) {
		for (auto ch = 0uz; ch < 4uz; ++ch) {
			const auto got = (words[i] >> (8uL * ch)) & 0xFFuL;
			ASSERT_LE(got > expected[ch] ? got - expected[ch] : expected[ch] - got, 1uL) << "pixel " << i << " channel " << ch;
		}
	}

	executor.retire(0uL, timeline);
	EXPECT_TRUE(validation().messages().empty());
}

TEST_F(ExecutorGpu, MultiviewAttachmentOnCubeMipFillsAllFaces) {
	constexpr auto faceSide = side / 2uL;
	constexpr auto faceBytes = static_cast<u64>(faceSide) * faceSide * 8uLL;
	auto desc = squareImage();
	desc.format = vk::Format::eR16G16B16A16Sfloat;
	desc.layers = 6u;
	desc.mips = 2u;
	desc.cube = true;

	Declaration decl {};
	BlockBuilder builder { decl };
	const auto cube = builder.resource("cube", desc, Lifetime::eTransient, Unwritten::eClear);
	builder.pass<NoBody>("render").kind(PassKind::eGraphics).views(0x3FuL).writes(cube, Access::eColorWrite);
	const auto staging = builder.resource("staging", BufferDesc { .size = SizeRule { .mode = SizeRule::Mode::eFixed, .bytes = faceBytes * 6uLL } }, Lifetime::eTransient, Unwritten::eClear);
	builder.pass<NoBody>("copy").kind(PassKind::eTransfer).reads(cube, Access::eTransferSrc).writes(staging, Access::eTransferDst);
	builder.pass<NoBody>("readback").kind(PassKind::eTransfer).reads(staging, Access::eTransferSrc);
	auto compiled = compile(std::move(decl));
	ASSERT_EQ(compiled->passes().size(), 3uz);

	DeviceBlockSource blockSource { device() };
	ResourcePool pool { blockSource };
	FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, target };
	state.activate();
	const auto stagingBuffer = state.resource(staging)->buffer;
	HostBuffer out { device(), faceBytes * 6uLL, VK_BUFFER_USAGE_TRANSFER_DST_BIT };

	// Covers the multiview fill of one cube mip only; validation accepts a cube-typed attachment view too, so this does not pin the view type.
	// RGBA16F (0.5, 0.25, 0.75, 1.0)
	LambdaBody renderBody {
		[&](ref<PassContext> c_) {
			const auto colors = std::array {
				engine::render::cmd::RenderingAttachment {
					ResourceView { cube, Range { 1uL, 1uL }, Range { 0uL, 6uL }, vk::ImageAspectFlagBits::eColor },
					vk::ImageLayout::eColorAttachmentOptimal,
					vk::AttachmentLoadOp::eClear,
					vk::AttachmentStoreOp::eStore,
					vk::ClearValue { vk::ClearColorValue { std::array { 0.5F, 0.25F, 0.75F, 1.F } } }
				}
			};
			c_.beginRendering(engine::render::cmd::RenderingInfo {
				.colors = colors,
				.area = vk::Rect2D { { 0L, 0L }, { faceSide, faceSide } }
			});
			c_.commands().endRendering();
		}
	};
	LambdaBody copyBody {
		[&](ref<PassContext> c_) {
			c_.commands().copy(ResourceView { cube, Range { 1uL, 1uL }, Range { 0uL, 6uL }, vk::ImageAspectFlagBits::eColor }, staging, faceSide, faceSide, 1uL);
		}
	};
	LambdaBody readbackBody {
		[&](ref<PassContext> c_) {
			c_.commands().lambda(
				[=, dst = out.buffer.buffer](ref<engine::accel::AccelCommandBuffer> cmd_) {
					cmd_.vkCommandBuffer().copyBuffer(stagingBuffer, dst, vk::BufferCopy { 0uLL, 0uLL, faceBytes * 6uLL });
				}
			);
		}
	};

	const auto all = std::array<ptr<PassBody>, 3> { &renderBody, &copyBody, &readbackBody };
	std::array<ptr<PassBody>, 3> bodies {};
	for (auto i = 0uz; i < 3uz; ++i) { bodies[i] = all[compiled->passes()[i].index]; }

	CommandPools pools { device() };
	Executor executor { device(), *_scheduler, pools, nullptr, make_uptr<driver::vk::VkRCmdTranslator>() };
	driver::vk::VkTimeline timeline { device()->vkDevice() };
	const auto outcome = runFrame(executor, *compiled, state, timeline, {}, bodies);
	EXPECT_TRUE(outcome.finished);
	EXPECT_FALSE(outcome.threw);
	timeline.shutdown();
	EXPECT_TRUE(eventually(_finished, _spawned.load()));
	device()->graphicsQueue()->vkQueue().waitIdle();
	ASSERT_TRUE(outcome.finished);

	const auto words = out.words();
	for (auto i = 0uz; i < static_cast<size_t>(faceSide) * faceSide * 6uz; ++i) {
		ASSERT_EQ(words[i * 2uz], 0x34003800uL) << "texel " << i;
		ASSERT_EQ(words[i * 2uz + 1uz], 0x3C003A00uL) << "texel " << i;
	}

	executor.retire(0uL, timeline);
	EXPECT_TRUE(validation().messages().empty());
}

TEST_F(ExecutorGpu, BodyRebindOverridesPrefill) {
	Declaration decl {};
	BlockBuilder builder { decl };
	const auto source = builder.resource("source", squareImage(), Lifetime::eTransient, Unwritten::eClear);
	const auto other = builder.resource("other", squareImage(), Lifetime::eTransient, Unwritten::eClear);
	const auto dest = builder.resource("dest", squareImage(), Lifetime::eTransient, Unwritten::eClear);
	builder.pass<NoBody>("clear").kind(PassKind::eTransfer).writes(source, Access::eTransferDst);
	builder.pass<NoBody>("clearOther").kind(PassKind::eTransfer).writes(other, Access::eTransferDst);
	builder.pass<NoBody>("sample").provides("smp").kind(PassKind::eCompute).reads(source, Access::eSampled).reads(other, Access::eSampled).writes(dest, Access::eStorageWrite);
	// stands in for what bind() resolves from an effect interface
	decl.passes[2].resolved.push_back(ResolvedBind { "tex", whole(source) });
	const auto staging = builder.resource("staging", BufferDesc { .size = SizeRule { .mode = SizeRule::Mode::eFixed, .bytes = side * side * 4uLL } }, Lifetime::eTransient, Unwritten::eClear);
	builder.pass<NoBody>("copy").kind(PassKind::eTransfer).reads(dest, Access::eTransferSrc).writes(staging, Access::eTransferDst);
	builder.pass<NoBody>("readback").kind(PassKind::eTransfer).reads(staging, Access::eTransferSrc);
	auto compiled = compile(std::move(decl));
	ASSERT_EQ(compiled->passes().size(), 5uz);

	DeviceBlockSource blockSource { device() };
	ResourcePool pool { blockSource };
	FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, target };
	state.activate();
	const auto sourceImage = state.resource(source)->image;
	const auto otherImage = state.resource(other)->image;
	const auto stagingBuffer = state.resource(staging)->buffer;

	const auto bindings = std::array {
		vk::DescriptorSetLayoutBinding { 0uL, vk::DescriptorType::eSampledImage, 1uL, vk::ShaderStageFlagBits::eCompute },
		vk::DescriptorSetLayoutBinding { 1uL, vk::DescriptorType::eSampler, 1uL, vk::ShaderStageFlagBits::eCompute },
		vk::DescriptorSetLayoutBinding { 2uL, vk::DescriptorType::eStorageImage, 1uL, vk::ShaderStageFlagBits::eCompute }
	};
	const auto types = std::array { BindType::eTexture, BindType::eTextureSampler, BindType::eStorageImage };
	const auto names = std::array<const char*, 3> { "tex", "smp", "outImg" };
	BoundCompute rig { device()->vkDevice(), sampleSpirv, bindings, 0u, types, names };

	HostBuffer out { device(), side * side * 4uLL, VK_BUFFER_USAGE_TRANSFER_DST_BIT };
	const auto id = [](ptr<const char> n_) { return StringView { n_ }; };

	LambdaBody clearBody {
		[&](ref<PassContext> c_) {
			c_.commands().lambda(
				[=](ref<engine::accel::AccelCommandBuffer> cmd_) {
					const vk::ClearColorValue color { std::array { 0.25F, 0.5F, 0.75F, 1.F } };
					const auto range = vk::ImageSubresourceRange { vk::ImageAspectFlagBits::eColor, 0uL, 1uL, 0uL, 1uL };
					cmd_.vkCommandBuffer().clearColorImage(sourceImage, vk::ImageLayout::eTransferDstOptimal, &color, 1uL, &range);
				}
			);
		}
	};
	LambdaBody clearOtherBody {
		[&](ref<PassContext> c_) {
			c_.commands().lambda(
				[=](ref<engine::accel::AccelCommandBuffer> cmd_) {
					const auto range = vk::ImageSubresourceRange { vk::ImageAspectFlagBits::eColor, 0uL, 1uL, 0uL, 1uL };
					const vk::ClearColorValue red { std::array { 1.F, 0.F, 0.F, 1.F } };
					cmd_.vkCommandBuffer().clearColorImage(otherImage, vk::ImageLayout::eTransferDstOptimal, &red, 1uL, &range);
				}
			);
		}
	};
	LambdaBody sampleBody {
		[&](ref<PassContext> c_) {
			auto& cmd = c_.commands();
			cmd.bindComputePipeline(rig.handle());
			
			cmd.bindImage(id("tex"), whole(other));
			cmd.bindSampler(id("smp"), engine::graphics::SamplerDesc {});
			cmd.bindImage(id("outImg"), whole(dest));
			cmd.dispatch(side / 4uL, side / 4uL, 1uL);
		}
	};
	LambdaBody copyBody { [&](ref<PassContext> c_) { c_.commands().copy(whole(dest), staging, side, side, 1uL); } };
	LambdaBody readbackBody { [&](ref<PassContext> c_) { storeBufferReadback(c_, stagingBuffer, out.buffer.buffer); } };

	const auto all = std::array<ptr<PassBody>, 5> { &clearBody, &clearOtherBody, &sampleBody, &copyBody, &readbackBody };
	std::array<ptr<PassBody>, 5> bodies {};
	for (auto i = 0uz; i < 5uz; ++i) { bodies[i] = all[compiled->passes()[i].index]; }

	CommandPools pools { device() };
	Executor executor { device(), *_scheduler, pools, nullptr, make_uptr<driver::vk::VkRCmdTranslator>() };
	driver::vk::VkTimeline timeline { device()->vkDevice() };
	const std::array<nmpt<const engine::accel::AccelerationPipeline>, 5> pipelines { nullptr, nullptr, rig.pipeline(), nullptr, nullptr };
	std::array<nmpt<const engine::accel::AccelerationPipeline>, 5> ordered {};
	for (auto i = 0uz; i < 5uz; ++i) { ordered[i] = pipelines[compiled->passes()[i].index]; }

	const auto outcome = runFrame(executor, *compiled, state, timeline, {}, bodies, {}, ordered);
	EXPECT_TRUE(outcome.finished);
	EXPECT_FALSE(outcome.threw);
	timeline.shutdown();
	EXPECT_TRUE(eventually(_finished, _spawned.load()));
	device()->graphicsQueue()->vkQueue().waitIdle();
	ASSERT_TRUE(outcome.finished);

	const auto words = out.words();
	const std::array<u32, 4> expected { 255uL, 0uL, 0uL, 255uL };
	for (auto i = 0uz; i < static_cast<size_t>(side) * side; ++i) {
		for (auto ch = 0uz; ch < 4uz; ++ch) {
			const auto got = (words[i] >> (8uL * ch)) & 0xFFuL;
			ASSERT_LE(got > expected[ch] ? got - expected[ch] : expected[ch] - got, 1uL) << "pixel " << i << " channel " << ch;
		}
	}

	executor.retire(0uL, timeline);
	EXPECT_TRUE(validation().messages().empty());
}

TEST_F(ExecutorGpu, ComputePushConstantsReachShader) {
	Declaration decl {};
	BlockBuilder builder { decl };
	const auto dest = builder.resource("dest", squareImage(), Lifetime::eTransient, Unwritten::eClear);
	builder.pass<NoBody>("write").kind(PassKind::eCompute).writes(dest, Access::eStorageWrite);
	builder.pass<NoBody>("copy").kind(PassKind::eTransfer).reads(dest, Access::eTransferSrc);
	auto compiled = compile(std::move(decl));
	ASSERT_EQ(compiled->passes().size(), 2uz);

	DeviceBlockSource blockSource { device() };
	ResourcePool pool { blockSource };
	FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, target };
	state.activate();
	const auto destImage = state.resource(dest)->image;

	const auto bindings = std::array { vk::DescriptorSetLayoutBinding { 0uL, vk::DescriptorType::eStorageImage, 1uL, vk::ShaderStageFlagBits::eCompute } };
	const auto types = std::array { BindType::eStorageImage };
	const auto names = std::array<const char*, 1> { "outImg" };
	BoundCompute rig { device()->vkDevice(), pushSpirv, bindings, 16u, types, names };

	HostBuffer out { device(), side * side * 4uLL, VK_BUFFER_USAGE_TRANSFER_DST_BIT };
	const std::array<f32, 4> value { 0.25F, 0.5F, 0.75F, 1.F };
	LambdaBody writeBody {
		[&](ref<PassContext> c_) {
			auto& cmd = c_.commands();
			cmd.bindComputePipeline(rig.handle());
			cmd.bindImage(StringView { "outImg" }, whole(dest));
			cmd.pushConstants(0u, std::as_bytes(std::span { value }));
			cmd.dispatch(side / 4uL, side / 4uL, 1uL);
		}
	};
	LambdaBody copyBody { [&](ref<PassContext> c_) { storeReadback(c_, destImage, out.buffer.buffer); } };
	const auto all = std::array<ptr<PassBody>, 2> { &writeBody, &copyBody };
	const std::array<nmpt<const engine::accel::AccelerationPipeline>, 2> pipes { rig.pipeline(), nullptr };
	std::array<ptr<PassBody>, 2> bodies {};
	std::array<nmpt<const engine::accel::AccelerationPipeline>, 2> ordered {};
	for (auto i = 0uz; i < 2uz; ++i) {
		bodies[i] = all[compiled->passes()[i].index];
		ordered[i] = pipes[compiled->passes()[i].index];
	}

	CommandPools pools { device() };
	Executor executor { device(), *_scheduler, pools, nullptr, make_uptr<driver::vk::VkRCmdTranslator>() };
	driver::vk::VkTimeline timeline { device()->vkDevice() };
	const auto outcome = runFrame(executor, *compiled, state, timeline, {}, bodies, {}, ordered);
	EXPECT_TRUE(outcome.finished);
	EXPECT_FALSE(outcome.threw);
	timeline.shutdown();
	EXPECT_TRUE(eventually(_finished, _spawned.load()));
	device()->graphicsQueue()->vkQueue().waitIdle();
	ASSERT_TRUE(outcome.finished);

	const auto words = out.words();
	const std::array<u32, 4> expected { 64uL, 128uL, 191uL, 255uL };
	for (auto i = 0uz; i < static_cast<size_t>(side) * side; ++i) {
		for (auto ch = 0uz; ch < 4uz; ++ch) {
			const auto got = (words[i] >> (8uL * ch)) & 0xFFuL;
			ASSERT_LE(got > expected[ch] ? got - expected[ch] : expected[ch] - got, 1uL) << "pixel " << i << " channel " << ch;
		}
	}

	executor.retire(0uL, timeline);
	EXPECT_TRUE(validation().messages().empty());
}

namespace {
/** Shared body of the `bind*Data` tests: writes `{ .25, .5, .75, 1 }` through a bound `params` block and reads the pixels back. */
template <typename Run_, typename Drained_, typename Clean_, typename Bind_>
void expectBodyBindsData(
	ref<const sptr<engine::graphics::Device>> device,
	ref<engine::Scheduler> scheduler,
	const std::span<const u32> spirv,
	const vk::DescriptorType descriptorType,
	const BindType bindType,
	Run_&& run,
	Drained_&& drained,
	Clean_&& validationClean,
	Bind_&& bind
) {
	Declaration decl {};
	BlockBuilder builder { decl };
	const auto dest = builder.resource("dest", squareImage(), Lifetime::eTransient, Unwritten::eClear);
	builder.pass<NoBody>("write").kind(PassKind::eCompute).writes(dest, Access::eStorageWrite);
	builder.pass<NoBody>("copy").kind(PassKind::eTransfer).reads(dest, Access::eTransferSrc);
	auto compiled = compile(std::move(decl));
	ASSERT_EQ(compiled->passes().size(), 2uz);

	DeviceBlockSource blockSource { device };
	ResourcePool pool { blockSource };
	FrameState state { device, pool, compiled, [](StringView) { return 0uLL; }, target };
	state.activate();
	const auto destImage = state.resource(dest)->image;

	const auto bindings = std::array {
		vk::DescriptorSetLayoutBinding { 0uL, vk::DescriptorType::eStorageImage, 1uL, vk::ShaderStageFlagBits::eCompute },
		vk::DescriptorSetLayoutBinding { 1uL, descriptorType, 1uL, vk::ShaderStageFlagBits::eCompute }
	};
	const auto types = std::array { BindType::eStorageImage, bindType };
	const auto names = std::array<const char*, 2> { "outImg", "params" };
	BoundCompute rig { device->vkDevice(), spirv, bindings, 0u, types, names };

	HostBuffer out { device, side * side * 4uLL, VK_BUFFER_USAGE_TRANSFER_DST_BIT };
	const std::array<f32, 4> value { 0.25F, 0.5F, 0.75F, 1.F };
	LambdaBody writeBody {
		[&](ref<PassContext> c_) {
			auto& cmd = c_.commands();
			cmd.bindComputePipeline(rig.handle());
			cmd.bindImage(StringView { "outImg" }, whole(dest));
			bind(cmd, std::as_bytes(std::span { value }));
			cmd.dispatch(side / 4uL, side / 4uL, 1uL);
		}
	};
	LambdaBody copyBody { [&](ref<PassContext> c_) { storeReadback(c_, destImage, out.buffer.buffer); } };
	const auto all = std::array<ptr<PassBody>, 2> { &writeBody, &copyBody };
	const std::array<nmpt<const engine::accel::AccelerationPipeline>, 2> pipes { rig.pipeline(), nullptr };
	std::array<ptr<PassBody>, 2> bodies {};
	std::array<nmpt<const engine::accel::AccelerationPipeline>, 2> ordered {};
	for (auto i = 0uz; i < 2uz; ++i) {
		bodies[i] = all[compiled->passes()[i].index];
		ordered[i] = pipes[compiled->passes()[i].index];
	}

	CommandPools pools { device };
	Executor executor { device, scheduler, pools, nullptr, make_uptr<driver::vk::VkRCmdTranslator>() };
	driver::vk::VkTimeline timeline { device->vkDevice() };
	const auto outcome = run(executor, *compiled, state, timeline, bodies, ordered);
	EXPECT_TRUE(outcome.finished);
	EXPECT_FALSE(outcome.threw);
	timeline.shutdown();
	EXPECT_TRUE(drained());
	device->graphicsQueue()->vkQueue().waitIdle();
	ASSERT_TRUE(outcome.finished);

	const auto words = out.words();
	const std::array<u32, 4> expected { 64uL, 128uL, 191uL, 255uL };
	for (auto i = 0uz; i < static_cast<size_t>(side) * side; ++i) {
		for (auto ch = 0uz; ch < 4uz; ++ch) {
			const auto got = (words[i] >> (8uL * ch)) & 0xFFuL;
			ASSERT_LE(got > expected[ch] ? got - expected[ch] : expected[ch] - got, 1uL) << "pixel " << i << " channel " << ch;
		}
	}

	executor.retire(0uL, timeline);
	EXPECT_TRUE(validationClean());
}
}

TEST_F(ExecutorGpu, BodyBindsUniformData) {
	expectBodyBindsData(
		device(),
		*_scheduler,
		uniformSpirv,
		vk::DescriptorType::eUniformBuffer,
		BindType::eUniformBuffer,
		[&](auto& executor_, auto& compiled_, auto& state_, auto& timeline_, const auto bodies_, const auto pipelines_) {
			return runFrame(executor_, compiled_, state_, timeline_, {}, bodies_, {}, pipelines_);
		},
		[&] { return eventually(_finished, _spawned.load()); },
		[&] { return validation().messages().empty(); },
		[](ref<engine::render::cmd::RenderCommandBuffer> cmd_, const std::span<const std::byte> data_) {
			cmd_.bindData(StringView { "params" }, data_);
		}
	);
}

TEST_F(ExecutorGpu, BodyBindsStorageData) {
	// SPIR-V 1.0 storage buffers are Uniform + BufferBlock: patch the one `OpDecorate %block Block`.
	constexpr auto storageSpirv = [] {
		auto code = std::to_array(uniformSpirv);
		auto patched = 0uz;
		for (auto i = 0uz; i + 2uz < code.size(); ++i) {
			if (code[i] == 0x00030047uL && code[i + 2uz] == 0x00000002uL) {
				code[i + 2uz] = 0x00000003uL;
				++patched;
			}
		}
		if (patched != 1uz) {
			throw "expected exactly one OpDecorate Block"; // compile error when evaluated at compile time
		}
		return code;
	}();

	expectBodyBindsData(
		device(),
		*_scheduler,
		storageSpirv,
		vk::DescriptorType::eStorageBuffer,
		BindType::eStorageBuffer,
		[&](auto& executor_, auto& compiled_, auto& state_, auto& timeline_, const auto bodies_, const auto pipelines_) {
			return runFrame(executor_, compiled_, state_, timeline_, {}, bodies_, {}, pipelines_);
		},
		[&] { return eventually(_finished, _spawned.load()); },
		[&] { return validation().messages().empty(); },
		[](ref<engine::render::cmd::RenderCommandBuffer> cmd_, const std::span<const std::byte> data_) {
			cmd_.bindData(StringView { "params" }, data_);
		}
	);
}

TEST_F(ExecutorGpu, UploadBufferCopiesRegions) {
	const auto regions = std::array<engine::graphics::BufferRegion, 2> { { { 0uLL, 64uLL }, { 256uLL, 64uLL } } };
	auto bytes = std::array<std::byte, 128uz> {};
	for (auto i = 0uz; i < bytes.size(); ++i) {
		bytes[i] = static_cast<std::byte>(i + 1uz);
	}

	const auto got = uploadAndReadBack(
		device(),
		*_scheduler,
		[&](auto& executor_, auto& compiled_, auto& state_, auto& timeline_, const std::span<ptr<PassBody>> bodies_) {
			const auto outcome = runFrame(executor_, compiled_, state_, timeline_, {}, bodies_);
			EXPECT_TRUE(outcome.finished);
			EXPECT_FALSE(outcome.threw);
			timeline_.shutdown();
			EXPECT_TRUE(eventually(_finished, _spawned.load()));
			device()->graphicsQueue()->vkQueue().waitIdle();
		},
		512uLL,
		regions,
		bytes,
		0xA5A5A5A5uL
	);
	EXPECT_TRUE(validation().messages().empty());
	ASSERT_EQ(got.size(), 512uz);

	for (auto i = 0uz; i < got.size(); ++i) {
		const auto expected = i < 64uz ? bytes[i] : (i >= 256uz && i < 320uz ? bytes[64uz + (i - 256uz)] : std::byte { 0xA5u });
		ASSERT_EQ(got[i], expected) << "byte " << i;
	}
}

TEST_F(ExecutorGpu, UploadBufferWithoutRegionsRecordsNothing) {
	const auto got = uploadAndReadBack(
		device(),
		*_scheduler,
		[&](auto& executor_, auto& compiled_, auto& state_, auto& timeline_, const std::span<ptr<PassBody>> bodies_) {
			const auto outcome = runFrame(executor_, compiled_, state_, timeline_, {}, bodies_);
			EXPECT_TRUE(outcome.finished);
			EXPECT_FALSE(outcome.threw);
			timeline_.shutdown();
			EXPECT_TRUE(eventually(_finished, _spawned.load()));
			device()->graphicsQueue()->vkQueue().waitIdle();
		},
		64uLL,
		std::span<const engine::graphics::BufferRegion> {},
		std::span<const std::byte> {},
		0xA5A5A5A5uL
	);
	EXPECT_TRUE(validation().messages().empty());
	ASSERT_EQ(got.size(), 64uz);

	for (auto i = 0uz; i < got.size(); ++i) {
		ASSERT_EQ(got[i], std::byte { 0xA5u }) << "byte " << i;
	}
}

TEST_F(ExecutorGpu, UploadLargerThanChunkCopiesAll) {
	constexpr auto size = 80uz * 1024uz;
	const auto regions = std::array<engine::graphics::BufferRegion, 1> { { { 0uLL, size } } };
	auto bytes = std::vector<std::byte>(size);
	for (auto i = 0uz; i < size; ++i) {
		bytes[i] = static_cast<std::byte>((i * 7uz) & 0xFFuz);
	}

	const auto got = uploadAndReadBack(
		device(),
		*_scheduler,
		[&](auto& executor_, auto& compiled_, auto& state_, auto& timeline_, const std::span<ptr<PassBody>> bodies_) {
			const auto outcome = runFrame(executor_, compiled_, state_, timeline_, {}, bodies_);
			EXPECT_TRUE(outcome.finished);
			EXPECT_FALSE(outcome.threw);
			timeline_.shutdown();
			EXPECT_TRUE(eventually(_finished, _spawned.load()));
			device()->graphicsQueue()->vkQueue().waitIdle();
		},
		size,
		regions,
		bytes,
		0xA5A5A5A5uL
	);
	EXPECT_TRUE(validation().messages().empty());
	ASSERT_EQ(got.size(), size);

	for (auto i = 0uz; i < size; ++i) {
		EXPECT_EQ(got[i], bytes[i]) << "byte " << i;
	}
}

TEST_F(ExecutorGpu, MissingBindingThrowsWithSymbolName) {
	Declaration decl {};
	BlockBuilder builder { decl };
	const auto dest = builder.resource("dest", squareImage(), Lifetime::eTransient, Unwritten::eClear);
	builder.pass<NoBody>("write").kind(PassKind::eCompute).writes(dest, Access::eStorageWrite);
	auto compiled = compile(std::move(decl));

	DeviceBlockSource blockSource { device() };
	ResourcePool pool { blockSource };
	FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, target };
	state.activate();

	const auto bindings = std::array { vk::DescriptorSetLayoutBinding { 0uL, vk::DescriptorType::eStorageImage, 1uL, vk::ShaderStageFlagBits::eCompute } };
	const auto types = std::array { BindType::eStorageImage };
	const auto names = std::array<const char*, 1> { "neverBoundImage" };
	BoundCompute rig { device()->vkDevice(), pushSpirv, bindings, 16u, types, names };

	LambdaBody badBody {
		[&](ref<PassContext> c_) {
			auto& cmd = c_.commands();
			cmd.bindComputePipeline(rig.handle());
			cmd.dispatch(1uL, 1uL, 1uL);
		}
	};
	const std::array<ptr<PassBody>, 1> bodies { &badBody };
	const std::array<ptr<PassBody>, 1> healthy {};
	const std::array<nmpt<const engine::accel::AccelerationPipeline>, 1> pipes { rig.pipeline() };

	CommandPools pools { device() };
	Executor executor { device(), *_scheduler, pools, nullptr, make_uptr<driver::vk::VkRCmdTranslator>() };
	driver::vk::VkTimeline timeline { device()->vkDevice() };

	std::string message {};
	std::atomic<u32> done { 0uL };
	onFiber(
		[&] {
			try {
				const auto value = executor.execute(*compiled, state, 0uL, {}, bodies, timeline, 0uLL, {}, {}, {}, {}, pipes);
				timeline.waitable(value)->wait();
			} catch (const std::runtime_error& e) {
				message = e.what();
			}

			++done;
		}
	);
	ASSERT_TRUE(eventually(done, 1uL));
	EXPECT_NE(message.find("neverBoundImage"), std::string::npos) << message;
	executor.retire(0uL, timeline);

	const auto again = runFrame(executor, *compiled, state, timeline, {}, healthy, {});
	EXPECT_TRUE(again.finished);
	EXPECT_FALSE(again.threw);
	executor.retire(0uL, timeline);

	timeline.shutdown();
	EXPECT_TRUE(eventually(_finished, _spawned.load()));
	device()->graphicsQueue()->vkQueue().waitIdle();
}

TEST_F(ExecutorGpu, PipelineForWithoutScratchRequestsAndSurvivesThrowingRequest) {
	Declaration decl {};
	BlockBuilder builder { decl };
	const auto color = builder.resource("color", squareImage(), Lifetime::eTransient, Unwritten::eClear);
	builder.pass<NoBody>("draw").kind(PassKind::eGraphics).writes(color, Access::eColorWrite);
	auto compiled = compile(std::move(decl));

	DeviceBlockSource source { device() };
	ResourcePool pool { source };
	FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, target };

	StubPipeline stub {};
	const auto effect = make_smr<const engine::accel::AccelerationEffect>(
		new engine::accel::AccelerationEffect { Guid {}, String { "probe" }, Vector<smr<engine::accel::Stage>> {} }
	);
	auto throws = false;
	auto seen = static_cast<const void*>(nullptr);
	const PassContext::RequestFn request = [&](ref<const PassPipelineDesc> desc_) -> nmpt<const engine::accel::AccelerationPipeline> {
		seen = desc_.effect.get();
		if (throws) {
			throw std::runtime_error { "request failed" };
		}

		return &stub;
	};

	engine::render::cmd::RenderCommandBuffer commands {};
	const engine::accel::FixedState fixed {};
	// no scratch: the request goes through the context's own fallback desc
	const PassContext context { state, commands, nullptr, fixed, 0uL, 0uLL, nullptr, nullptr, nullptr, &request };
	const auto baseline = effect.ctrlRefs();
	EXPECT_EQ(context.pipelineFor(effect).get(), &stub);
	EXPECT_EQ(seen, effect.get());
	// the fallback desc must not keep the effect alive past the request
	EXPECT_EQ(effect.ctrlRefs(), baseline);

	throws = true;
	EXPECT_THROW(std::ignore = context.pipelineFor(effect), std::runtime_error);
	EXPECT_EQ(effect.ctrlRefs(), baseline);
	throws = false;
	EXPECT_EQ(context.pipelineFor(effect).get(), &stub);
}

TEST_F(ExecutorGpu, AwaitOnFiberReturnsAfterTheFiber) {
	bool ran = false;
	awaitOnFiber([&] { ran = true; });
	EXPECT_TRUE(ran);

	EXPECT_THROW(awaitOnFiber([] { throw std::runtime_error { "boom" }; }), std::runtime_error);
}

TEST_F(ExecutorGpu, CopyBufferCopiesBytes) {
	constexpr auto words = 16uz;
	constexpr auto bytes = words * 4uLL;

	Declaration decl {};
	BlockBuilder builder { decl };
	const auto desc = BufferDesc { .size = SizeRule { .mode = SizeRule::Mode::eFixed, .bytes = bytes } };
	const auto src = builder.resource("src", desc, Lifetime::eTransient, Unwritten::eClear);
	const auto dst = builder.resource(
		"dst", desc, Lifetime::eImported, Unwritten::eClear, RestingState { vk::ImageLayout::eUndefined, Access::eHostRead }
	);
	builder.pass<NoBody>("upload").kind(PassKind::eTransfer).writes(src, Access::eTransferDst);
	builder.pass<NoBody>("copy").kind(PassKind::eTransfer).reads(src, Access::eTransferSrc).writes(dst, Access::eTransferDst);
	auto compiled = compile(std::move(decl));
	ASSERT_EQ(compiled->passes().size(), 2uz);

	DeviceBlockSource blockSource { device() };
	ResourcePool pool { blockSource };
	FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, target };
	state.activate();

	HostBuffer out { device(), bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT };
	auto values = std::array<u32, words> {};
	std::iota(values.begin(), values.end(), 0uL);
	const auto regions = std::array<engine::graphics::BufferRegion, 1> { { { 0uLL, bytes } } };

	LambdaBody uploadBody {
		[&](ref<PassContext> c_) {
			c_.commands().uploadBuffer(src, regions, std::as_bytes(std::span<const u32> { values }));
		}
	};
	LambdaBody copyBody { [&](ref<PassContext> c_) { c_.commands().copyBuffer(src, dst, bytes); } };
	const auto all = std::array<ptr<PassBody>, 2> { &uploadBody, &copyBody };
	std::array<ptr<PassBody>, 2> bodies {};
	for (auto i = 0uz; i < 2uz; ++i) {
		bodies[i] = all[compiled->passes()[i].index];
	}

	const Executor::ResolveFn resolve = [&](const ResourceHandle handle_) -> Opt<DeviceResource> {
		if (handle_ != dst) {
			return {};
		}
		return DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { out.buffer.buffer }, .size = bytes };
	};

	CommandPools pools { device() };
	Executor executor { device(), *_scheduler, pools, nullptr, make_uptr<driver::vk::VkRCmdTranslator>() };
	driver::vk::VkTimeline timeline { device()->vkDevice() };
	awaitOnFiber(
		[&] {
			const auto value = executor.execute(*compiled, state, 0uL, {}, bodies, timeline, 0uLL, {}, resolve);
			timeline.waitable(value)->wait();
		}
	);

	for (auto i = 0uz; i < words; ++i) {
		EXPECT_EQ(out.words()[i], static_cast<u32>(i)) << "word " << i;
	}
	EXPECT_TRUE(validation().messages().empty());
	executor.retire(0uL, timeline);
}
