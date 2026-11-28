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
}
