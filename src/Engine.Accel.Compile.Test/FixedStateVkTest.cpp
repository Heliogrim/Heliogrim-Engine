#include "pch.h"

/**/

import Engine.Accel.Compile;
import Engine.Accel.Pipeline;
import Engine.Graphics.Types;
import vulkan;

using namespace hg::engine::accel;
using namespace hg::engine::graphics;
using namespace hg;

namespace AccelCompile {
	TEST(FixedStateVk, TranslatesRenderingAndBlend) {
		auto state = FixedState {
			.colorFormats = { TextureFormat::eR16G16Sfloat, TextureFormat::eR8G8B8A8Unorm },
			.depthFormat = TextureFormat::eD32Sfloat,
			.samples = 4u,
			.viewMask = 0x3FuL
		};
		state.raster.depthCompareOp = DepthCompareOp::eLessEqual;
		state.raster.blend = {
			{ .enabled = true, .srcColor = BlendFactor::eSrcAlpha, .dstColor = BlendFactor::eOneMinusSrcAlpha },
			{}
		};

		const auto spec = toVkSpecification(state);

		ASSERT_TRUE(spec.rendering.has_value());
		const auto& rendering = spec.rendering.value();
		ASSERT_EQ(rendering.colorFormats.size(), 2uLL);
		EXPECT_EQ(rendering.colorFormats[0], vk::Format::eR16G16Sfloat);
		EXPECT_EQ(rendering.colorFormats[1], vk::Format::eR8G8B8A8Unorm);
		EXPECT_EQ(rendering.depthFormat, vk::Format::eD32Sfloat);
		EXPECT_EQ(rendering.samples, vk::SampleCountFlagBits::e4);
		EXPECT_EQ(rendering.viewMask, 0x3FuL);

		ASSERT_EQ(spec.blendState.size(), 2uLL);
		EXPECT_FALSE(spec.blendState[0].defaulted);
		EXPECT_EQ(spec.blendState[0].vkState.srcColorBlendFactor, vk::BlendFactor::eSrcAlpha);
		EXPECT_TRUE(spec.blendState[1].defaulted);

		EXPECT_EQ(spec.depthCompareOp, DepthCompareOp::eLessEqual);
		EXPECT_EQ(spec.pass, nullptr);
	}

	TEST(FixedStateVk, DisabledBlendKeepsWriteMask) {
		auto state = FixedState {};
		state.raster.blend = { { .enabled = false, .writeMask = 0x1u } };

		const auto spec = toVkSpecification(state);

		ASSERT_EQ(spec.blendState.size(), 1uLL);
		EXPECT_FALSE(spec.blendState[0].defaulted);
		EXPECT_EQ(spec.blendState[0].vkState.blendEnable, vk::False);
		EXPECT_EQ(spec.blendState[0].vkState.colorWriteMask, vk::ColorComponentFlagBits::eR);
	}

	TEST(FixedStateVk, EqualStatesHashEqual) {
		auto a = FixedState { .colorFormats = { TextureFormat::eR8G8B8A8Unorm }, .viewMask = 0x3uL };
		auto b = FixedState { a };

		EXPECT_EQ(a, b);
		EXPECT_EQ(hashOf(a), hashOf(b));

		b.viewMask = 0xFuL;
		EXPECT_NE(a, b);
	}

	namespace {
		/** Set 0 holds `bindless_` sampled images, set 1 one more. */
		[[nodiscard]] BindLayout bindlessLayout(const u32 bindless_);

		[[nodiscard]] bool fits(const hg::ref<const vk::PhysicalDeviceLimits> limits_, const u32 count_) {
			BindLayout layout {};
			layout.groups.emplace_back().elements.push_back(BindElement { String { "t" }, BindType::eTexture, count_ });
			return VkPipelineCompiler::fitsDescriptorLimits(limits_, layout);
		}
	}

	TEST(VkPipelineLimits, ComparesCountsAgainstTheLimits) {
		auto limits = vk::PhysicalDeviceLimits {};
		limits.maxDescriptorSetSampledImages = 8uL;
		limits.maxPerStageDescriptorSampledImages = 8uL;
		limits.maxPerStageResources = 8uL;

		EXPECT_TRUE(fits(limits, 8uL));
		EXPECT_FALSE(fits(limits, 9uL));
		/* a runtime array counts as its bound of 4 */
		EXPECT_TRUE(fits(limits, 0uL));

		limits.maxPerStageResources = 3uL;
		EXPECT_FALSE(fits(limits, 0uL));

		limits.maxPerStageResources = 8uL;
		limits.maxPerStageDescriptorSampledImages = 3uL;
		EXPECT_FALSE(fits(limits, 4uL));
	}

	TEST(VkPipelineLimits, ComparesTheSetLimitAcrossSets) {
		auto limits = vk::PhysicalDeviceLimits {};
		limits.maxDescriptorSetSampledImages = 5uL;
		limits.maxPerStageDescriptorSampledImages = 100uL;
		limits.maxPerStageResources = 100uL;

		BindLayout layout {};
		for (auto i = 0uz; i < 2uz; ++i) {
			layout.groups.emplace_back().elements.push_back(BindElement { String { "t" }, BindType::eTexture, 3uL });
		}

		/* 3 + 3 sampled images fit no single set, and the set limit covers the whole layout */
		EXPECT_FALSE(VkPipelineCompiler::fitsDescriptorLimits(limits, layout));

		limits.maxDescriptorSetSampledImages = 6uL;
		EXPECT_TRUE(VkPipelineCompiler::fitsDescriptorLimits(limits, layout));
	}

	TEST(VkPipelineLimits, ComparesUpdateAfterBindTotalsOfABindlessLayout) {
		auto props = vk::PhysicalDeviceVulkan12Properties {};
		props.maxPerStageDescriptorUpdateAfterBindSamplers = 100uL;
		props.maxPerStageDescriptorUpdateAfterBindUniformBuffers = 100uL;
		props.maxPerStageDescriptorUpdateAfterBindStorageBuffers = 100uL;
		props.maxPerStageDescriptorUpdateAfterBindSampledImages = 8uL;
		props.maxPerStageDescriptorUpdateAfterBindStorageImages = 100uL;
		props.maxDescriptorSetUpdateAfterBindSamplers = 100uL;
		props.maxDescriptorSetUpdateAfterBindUniformBuffers = 100uL;
		props.maxDescriptorSetUpdateAfterBindStorageBuffers = 100uL;
		props.maxDescriptorSetUpdateAfterBindSampledImages = 100uL;
		props.maxDescriptorSetUpdateAfterBindStorageImages = 100uL;
		props.maxPerStageUpdateAfterBindResources = 100uL;

		EXPECT_TRUE(VkPipelineCompiler::fitsUpdateAfterBindLimits(props, bindlessLayout(7uL)));
		EXPECT_FALSE(VkPipelineCompiler::fitsUpdateAfterBindLimits(props, bindlessLayout(8uL)));

		auto plain = bindlessLayout(8uL);
		plain.bindless = false;
		EXPECT_TRUE(VkPipelineCompiler::fitsUpdateAfterBindLimits(props, plain));
	}

	TEST(VkPipelineLimits, LeavesTheBindlessSetOutOfTheCoreLimits) {
		auto limits = vk::PhysicalDeviceLimits {};
		limits.maxDescriptorSetSampledImages = 1uL;
		limits.maxPerStageDescriptorSampledImages = 1uL;
		limits.maxPerStageResources = 1uL;

		EXPECT_TRUE(VkPipelineCompiler::fitsDescriptorLimits(limits, bindlessLayout(1000uL)));
	}

	/**/

	namespace {
		[[nodiscard]] BindLayout bindlessLayout(const u32 bindless_) {
			BindLayout layout {};
			layout.bindless = true;
			layout.groups.emplace_back().elements.push_back(BindElement { String { "bindless.texture2d" }, BindType::eTexture, bindless_ });
			layout.groups.emplace_back().elements.push_back(BindElement { String { "t" }, BindType::eTexture, 1uL });
			return layout;
		}
	}
}
