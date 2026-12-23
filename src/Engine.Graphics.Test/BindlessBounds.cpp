#include "pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

import Engine.Common;
import Engine.Graphics;

using namespace hg;
using namespace hg::engine::graphics;

namespace hg::test {
	namespace {
		[[nodiscard]] vk::PhysicalDeviceVulkan12Properties limitsOf(const u32 value_);
		[[nodiscard]] BindlessCapacity clamped(ref<const vk::PhysicalDeviceVulkan12Properties> props_);
	}

	TEST(BindlessBounds, BoundOfMapsEveryClassToItsField) {
		const auto capacity = BindlessCapacity { 1uL, 2uL, 3uL, 4uL, 5uL };
		EXPECT_EQ(capacity.boundOf(BindlessClass::eTexture2D), capacity.texture2D);
		EXPECT_EQ(capacity.boundOf(BindlessClass::eTexture2DArray), capacity.texture2DArray);
		EXPECT_EQ(capacity.boundOf(BindlessClass::eTextureCube), capacity.textureCube);
		EXPECT_EQ(capacity.boundOf(BindlessClass::eTexture3D), capacity.texture3D);
		EXPECT_EQ(capacity.boundOf(BindlessClass::eSampler), capacity.samplers);
	}

	TEST(BindlessBounds, DefaultsFitLargeLimits) {
		EXPECT_EQ(clamped(limitsOf(4294967295uL)), BindlessCapacity {});
		EXPECT_EQ(clamped(limitsOf(1000000uL)), BindlessCapacity {});
	}

	TEST(BindlessBounds, PerSetSampledImagesCutTexture2D) {
		auto props = limitsOf(1000000uL);
		props.maxDescriptorSetUpdateAfterBindSampledImages = 70000uL;
		const auto result = clamped(props);
		EXPECT_EQ(result.texture2D, 70000uL - 1024uL - 12288uL);
		EXPECT_EQ(result.samplers, 256uL);
	}

	TEST(BindlessBounds, PerStageResourcesCountSamplers) {
		auto props = limitsOf(1000000uL);
		props.maxPerStageUpdateAfterBindResources = 70000uL;
		EXPECT_EQ(clamped(props).texture2D, 70000uL - 1024uL - 16uL - 256uL - 12288uL);
	}

	TEST(BindlessBounds, SamplersAreClamped) {
		auto props = limitsOf(1000000uL);
		props.maxDescriptorSetUpdateAfterBindSamplers = 100uL;
		const auto result = clamped(props);
		EXPECT_EQ(result.samplers, 100uL - 16uL);
		EXPECT_EQ(result.texture2D, BindlessCapacity {}.texture2D);
	}

	TEST(BindlessBounds, ClampKeepsTheReserveForSetsOneAndUp) {
		auto props = limitsOf(1000000uL);
		props.maxDescriptorSetUpdateAfterBindSampledImages = 70000uL;
		props.maxDescriptorSetUpdateAfterBindSamplers = 100uL;
		const auto result = clamped(props);
		EXPECT_EQ(
			result.texture2D + result.texture2DArray + result.textureCube + result.texture3D,
			70000uL - 1024uL
		);
		EXPECT_EQ(result.samplers, 100uL - 16uL);
	}

	TEST(BindlessBounds, ExactFitKeepsNoReserve) {
		const auto wanted = BindlessCapacity {};
		const auto images = wanted.texture2D + wanted.texture2DArray + wanted.textureCube + wanted.texture3D;
		auto props = limitsOf(images);
		props.maxPerStageDescriptorUpdateAfterBindSamplers = wanted.samplers;
		props.maxPerStageUpdateAfterBindResources = images + wanted.samplers;
		EXPECT_EQ(clamped(props), wanted);
	}

	TEST(BindlessBounds, NoRoomForTheFallbackSamplerNamesTheLimit) {
		auto props = limitsOf(1000000uL);
		props.maxDescriptorSetUpdateAfterBindSamplers = 16uL;
		const auto result = clampBindless(BindlessCapacity {}, props);
		ASSERT_FALSE(result.has_value());
		EXPECT_NE(result.error().find("maxDescriptorSetUpdateAfterBindSamplers = 16"), String::npos);
		EXPECT_NE(result.error().find("after the 16-sampler reserve"), String::npos);
	}

	TEST(BindlessBounds, NoRoomForTexture2DNamesTheLimit) {
		auto props = limitsOf(1000000uL);
		props.maxPerStageDescriptorUpdateAfterBindSampledImages = 12288uL;
		const auto result = clampBindless(BindlessCapacity {}, props);
		ASSERT_FALSE(result.has_value());
		EXPECT_NE(result.error().find("maxPerStageDescriptorUpdateAfterBindSampledImages = 12288"), String::npos);
		EXPECT_NE(result.error().find("less the 1024-image reserve"), String::npos);
	}

	/**/

	namespace {
		[[nodiscard]] vk::PhysicalDeviceVulkan12Properties limitsOf(const u32 value_) {
			auto props = vk::PhysicalDeviceVulkan12Properties {};
			props.maxPerStageDescriptorUpdateAfterBindSamplers = value_;
			props.maxDescriptorSetUpdateAfterBindSamplers = value_;
			props.maxPerStageDescriptorUpdateAfterBindSampledImages = value_;
			props.maxDescriptorSetUpdateAfterBindSampledImages = value_;
			props.maxPerStageUpdateAfterBindResources = value_;
			return props;
		}

		[[nodiscard]] BindlessCapacity clamped(ref<const vk::PhysicalDeviceVulkan12Properties> props_) {
			const auto result = clampBindless(BindlessCapacity {}, props_);
			EXPECT_TRUE(result.has_value());

			return result.value_or(BindlessCapacity { 0uL, 0uL, 0uL, 0uL, 0uL });
		}
	}
}
