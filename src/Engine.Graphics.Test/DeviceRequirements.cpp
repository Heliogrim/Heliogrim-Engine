#include "pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

import Engine.Common;
import Engine.Graphics;

using namespace hg;
using namespace hg::engine::graphics;

namespace hg::test {
	struct Supported {
	public:
		Supported() {
			core.multiDrawIndirect = VK_TRUE;
			core.drawIndirectFirstInstance = VK_TRUE;
			v12.drawIndirectCount = VK_TRUE;
			v12.descriptorBindingPartiallyBound = VK_TRUE;
			v12.descriptorBindingSampledImageUpdateAfterBind = VK_TRUE;
			v12.descriptorBindingUpdateUnusedWhilePending = VK_TRUE;
			limits.maxDrawIndirectCount = 65535uL;
			limits.maxPerStageDescriptorStorageBuffers = 20uL;
			limits.maxDescriptorSetStorageBuffers = 20uL;
		}

	public:
		vk::PhysicalDeviceFeatures core {};
		vk::PhysicalDeviceVulkan12Features v12 {};
		vk::PhysicalDeviceLimits limits {};

	public:
		[[nodiscard]] ::testing::AssertionResult rejectsNaming(const std::string_view name_) const {
			const auto failed = checkDeviceRequirements(core, v12, limits);
			if (not failed.has_value()) {
				return ::testing::AssertionFailure() << "nothing was rejected";
			}

			const auto message = std::string_view { *failed };
			if (message.find(name_) == std::string_view::npos) {
				return ::testing::AssertionFailure() << "rejected with: " << message;
			}

			return ::testing::AssertionSuccess();
		}
	};

	TEST(DeviceRequirements, AllSupportedPasses) {
		const Supported s {};
		EXPECT_FALSE(checkDeviceRequirements(s.core, s.v12, s.limits).has_value());
	}

	TEST(DeviceRequirements, MissingDrawIndirectCountIsNamed) {
		Supported s {};
		s.v12.drawIndirectCount = VK_FALSE;
		EXPECT_TRUE(s.rejectsNaming("drawIndirectCount"));
	}

	TEST(DeviceRequirements, MissingBindlessFeaturesAreNamed) {
		Supported partially {};
		partially.v12.descriptorBindingPartiallyBound = VK_FALSE;
		EXPECT_TRUE(partially.rejectsNaming("descriptorBindingPartiallyBound"));

		Supported afterBind {};
		afterBind.v12.descriptorBindingSampledImageUpdateAfterBind = VK_FALSE;
		EXPECT_TRUE(afterBind.rejectsNaming("descriptorBindingSampledImageUpdateAfterBind"));

		Supported pending {};
		pending.v12.descriptorBindingUpdateUnusedWhilePending = VK_FALSE;
		EXPECT_TRUE(pending.rejectsNaming("descriptorBindingUpdateUnusedWhilePending"));
	}

	TEST(DeviceRequirements, MissingCoreFeaturesAreNamed) {
		Supported multi {};
		multi.core.multiDrawIndirect = VK_FALSE;
		EXPECT_TRUE(multi.rejectsNaming("multiDrawIndirect"));

		Supported first {};
		first.core.drawIndirectFirstInstance = VK_FALSE;
		EXPECT_TRUE(first.rejectsNaming("drawIndirectFirstInstance"));
	}

	TEST(DeviceRequirements, LowDrawCountLimitIsNamed) {
		Supported s {};
		s.limits.maxDrawIndirectCount = 65534uL;
		EXPECT_TRUE(s.rejectsNaming("maxDrawIndirectCount"));
	}

	TEST(DeviceRequirements, LowStorageBufferLimitsAreNamed) {
		Supported stage {};
		stage.limits.maxPerStageDescriptorStorageBuffers = 19uL;
		EXPECT_TRUE(stage.rejectsNaming("maxPerStageDescriptorStorageBuffers"));

		Supported set {};
		set.limits.maxDescriptorSetStorageBuffers = 19uL;
		EXPECT_TRUE(set.rejectsNaming("maxDescriptorSetStorageBuffers"));
	}

	TEST(DeviceRequirements, SubgroupOperationBitsMapToTheirMember) {
		const auto supportOf = [](const vk::SubgroupFeatureFlagBits operation_) {
			vk::PhysicalDeviceVulkan11Properties v11 {};
			v11.subgroupSupportedOperations = operation_;
			const auto support = subgroupSupportOf(v11);
			EXPECT_FALSE(support.compute);
			EXPECT_FALSE(support.maximalReconvergence);
			return std::array { support.vote, support.ballot, support.arithmetic };
		};

		EXPECT_EQ(supportOf(vk::SubgroupFeatureFlagBits::eVote), (std::array { true, false, false }));
		EXPECT_EQ(supportOf(vk::SubgroupFeatureFlagBits::eBallot), (std::array { false, true, false }));
		EXPECT_EQ(supportOf(vk::SubgroupFeatureFlagBits::eArithmetic), (std::array { false, false, true }));
	}

	TEST(DeviceRequirements, SubgroupComputeFollowsTheSupportedStages) {
		vk::PhysicalDeviceVulkan11Properties v11 {};
		v11.subgroupSupportedStages = vk::ShaderStageFlagBits::eFragment;
		EXPECT_FALSE(subgroupSupportOf(v11).compute);

		v11.subgroupSupportedStages = vk::ShaderStageFlagBits::eCompute;
		const auto support = subgroupSupportOf(v11);
		EXPECT_TRUE(support.compute);
		EXPECT_FALSE(support.vote or support.ballot or support.arithmetic or support.maximalReconvergence);
	}
}
