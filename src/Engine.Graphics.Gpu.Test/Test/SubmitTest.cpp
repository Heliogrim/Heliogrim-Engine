#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/GpuTest.hpp"
#include "../Harness/HostBuffer.hpp"

import Engine.Common;
import Engine.Driver.Vulkan;
import Engine.Graphics;
import std;

using namespace hg::test::gpu;
using namespace hg::engine::graphics;
using namespace hg;

namespace {
	class Submit :
		public GpuTest {};

	inline constexpr static u32 wordCount = 256uL;
	inline constexpr static u32 fillValue = 0xC0FFEEuL;
}

TEST_F(Submit, Submit2OrdersTwoBuffers) {

	const auto bytes = static_cast<u64>(wordCount) * sizeof(u32);
	HostBuffer source { device(), bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT };
	HostBuffer target { device(), bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT };
	std::ranges::fill(target.words(), 0uL);

	const auto queue = device()->graphicsQueue();
	struct Recordings {
		ptr<CommandPool> pool;
		CommandBuffer fill;
		CommandBuffer copy;

		~Recordings() {
			fill.release();
			copy.release();
		}
	} recordings { queue->pool(), queue->pool()->make(), queue->pool()->make() };

	recordings.fill.begin();
	recordings.fill.vkCommandBuffer().fillBuffer(source.buffer.buffer, 0uLL, VK_WHOLE_SIZE, fillValue);
	recordings.fill.end();

	recordings.copy.begin();
	{
		// The second command buffer orders itself after the first through the submission order
		const vk::MemoryBarrier2 before {
			vk::PipelineStageFlagBits2::eClear, vk::AccessFlagBits2::eTransferWrite,
			vk::PipelineStageFlagBits2::eCopy, vk::AccessFlagBits2::eTransferRead
		};
		recordings.copy.vkCommandBuffer().pipelineBarrier2(vk::DependencyInfo { {}, before });

		recordings.copy.vkCommandBuffer().copyBuffer(source.buffer.buffer, target.buffer.buffer, vk::BufferCopy { 0uLL, 0uLL, bytes });

		const vk::MemoryBarrier2 after {
			vk::PipelineStageFlagBits2::eCopy, vk::AccessFlagBits2::eTransferWrite,
			vk::PipelineStageFlagBits2::eHost, vk::AccessFlagBits2::eHostRead
		};
		recordings.copy.vkCommandBuffer().pipelineBarrier2(vk::DependencyInfo { {}, after });
	}
	recordings.copy.end();

	const auto infos = std::array {
		vk::CommandBufferSubmitInfo { recordings.fill.vkCommandBuffer() },
		vk::CommandBufferSubmitInfo { recordings.copy.vkCommandBuffer() }
	};
	driver::vk::submit2(queue->vkQueue(), infos, {}, {});
	// shortcut: idle wait until VkTimeline lands (Task 9 part 2)
	queue->vkQueue().waitIdle();

	EXPECT_TRUE(std::ranges::all_of(target.words(), [](const u32 word_) { return word_ == fillValue; }));
}

TEST_F(Submit, PoolResetAllowsReRecordAndSubmit) {

	const auto bytes = static_cast<u64>(wordCount) * sizeof(u32);
	HostBuffer target { device(), bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT };
	std::ranges::fill(target.words(), 0uL);

	const auto queue = device()->graphicsQueue();
	const auto pool = queue->pool();
	auto buffer = pool->make();

	const auto recordAndSubmit = [&](const u32 value_) {
		buffer.begin();
		buffer.vkCommandBuffer().fillBuffer(target.buffer.buffer, 0uLL, VK_WHOLE_SIZE, value_);
		const vk::MemoryBarrier2 toHost {
			vk::PipelineStageFlagBits2::eClear, vk::AccessFlagBits2::eTransferWrite,
			vk::PipelineStageFlagBits2::eHost, vk::AccessFlagBits2::eHostRead
		};
		buffer.vkCommandBuffer().pipelineBarrier2(vk::DependencyInfo { {}, toHost });
		buffer.end();

		driver::vk::submit2(queue->vkQueue(), std::array { vk::CommandBufferSubmitInfo { buffer.vkCommandBuffer() } }, {}, {});
		queue->vkQueue().waitIdle();
	};

	recordAndSubmit(fillValue);
	ASSERT_TRUE(std::ranges::all_of(target.words(), [](const u32 word_) { return word_ == fillValue; }));

	pool->reset();

	recordAndSubmit(fillValue + 1uL);
	EXPECT_TRUE(std::ranges::all_of(target.words(), [](const u32 word_) { return word_ == fillValue + 1uL; }));

	buffer.release();
}
