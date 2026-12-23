#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/FlatImage.hpp"
#include "../Harness/GpuTest.hpp"

import Engine.Common;
import Engine.Graphics;

using namespace hg;
using namespace hg::engine::graphics;

namespace hg::test::gpu {
	class BindlessSet :
		public GpuTest {};

	TEST_F(BindlessSet, CreatedAtSetupWithClampedBounds) {
		const auto props = device()->vkPhysicalDevice().getProperties2<
			vk::PhysicalDeviceProperties2, vk::PhysicalDeviceVulkan12Properties>();
		const auto expected = clampBindless(BindlessCapacity {}, props.get<vk::PhysicalDeviceVulkan12Properties>());
		ASSERT_TRUE(expected.has_value());
		EXPECT_EQ(device()->bindless().bounds(), expected.value());
		EXPECT_NE(device()->bindless().set(), nullptr);
	}

	TEST_F(BindlessSet, AddUsesFifoAfterCollect) {
		auto first = FlatImage { device(), { 1.F, 0.F, 0.F, 1.F } };
		const auto view = std::bit_cast<VkImageView>(first.view());
		auto timeline = driver::vk::VkTimeline { device()->vkDevice() };

		{
			auto set = engine::graphics::BindlessSet { *device(), BindlessCapacity { 4uL, 4uL, 4uL, 4uL, 4uL } };
			EXPECT_EQ(set.add(BindlessClass::eTexture2D, view), 0uL);
			EXPECT_EQ(set.add(BindlessClass::eTexture2D, view), 1uL);

			// destroyed by collect; validation reports it as leaked otherwise
			const auto owned = static_cast<VkImageView>(device()->vkDevice().createImageView(
				vk::ImageViewCreateInfo {
					{}, first.resource.image, vk::ImageViewType::e2D, vk::Format::eR16G16B16A16Sfloat, {},
					vk::ImageSubresourceRange { vk::ImageAspectFlagBits::eColor, 0uL, 1uL, 0uL, 1uL }
				}
			));
			EXPECT_EQ(set.add(BindlessClass::eTexture2D, owned), 2uL);

			set.free(BindlessClass::eTexture2D, 1uL, RetireTag { &timeline, 0uLL });
			set.free(BindlessClass::eTexture2D, 2uL, RetireTag { &timeline, 0uLL }, owned);
			EXPECT_EQ(set.add(BindlessClass::eTexture2D, view), 3uL);
			EXPECT_EQ(set.collect(), 2uL);
			EXPECT_EQ(set.add(BindlessClass::eTexture2D, view), 1uL);
			EXPECT_EQ(set.add(BindlessClass::eTexture2D, view), 2uL);

			set.free(BindlessClass::eTexture2D, 0uL, RetireTag { &timeline, 1uLL });
			EXPECT_EQ(set.collect(), 0uL);
			// slot 0 is still pending
			EXPECT_DEATH(set.free(BindlessClass::eTexture2D, 0uL, RetireTag { &timeline, 1uLL }), "slot 0 is still pending");

			for (const auto slot : { 1uL, 2uL, 3uL }) {
				set.free(BindlessClass::eTexture2D, slot, RetireTag { &timeline, 0uLL });
			}
			EXPECT_EQ(set.collect(), 3uL);
			// slot 1 is already recycled
			EXPECT_DEATH(set.free(BindlessClass::eTexture2D, 1uL, RetireTag { &timeline, 0uLL }), "slot 1 is already recycled");

			auto single = engine::graphics::BindlessSet { *device(), BindlessCapacity { 1uL, 1uL, 1uL, 1uL, 1uL } };
			EXPECT_EQ(single.add(BindlessClass::eTexture2D, view), 0uL);
			EXPECT_DEATH(single.add(BindlessClass::eTexture2D, view), "Texture2D is full");
			// the other texture classes alone exceed any limit, so no 2D slot is left
			EXPECT_DEATH(
				(engine::graphics::BindlessSet { *device(), BindlessCapacity { 1uL, ~0u, ~0u, ~0u, 1uL } }),
				"leaves no bindless slot for 2D textures"
			);

			device()->vkDevice().waitIdle();
		}
	}
}
