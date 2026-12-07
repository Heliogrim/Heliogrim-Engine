#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/GpuTest.hpp"
#include "../Harness/HostBuffer.hpp"

import Engine.Common;
import Engine.Graphics;
import std;

using namespace hg::test::gpu;
using namespace hg::engine::graphics;
using namespace hg;

namespace {
	class SparseInstancePoolGpu :
		public GpuTest {};

	inline constexpr u32 pattern = 0xA5A5C0DEuL;
}

TEST_F(SparseInstancePoolGpu, GrowCopiesOnlyLiveRangeAndKeepsData) {

	using Pool = SparseInstancePooled<math::mat4>;
	constexpr auto stride = Pool::stride;

	Pool pool { device() };
	pool.setup(1uL);

	// grow() copies on the transfer queue; the same queue needs no ownership transfer
	const auto queue = device()->transferQueue();
	const auto cmdPool = queue->pool();

	{
		const auto first = pool.acquire(0uL);
		ASSERT_EQ(first.instanceIndex, 0uL);

		auto cmd = cmdPool->make();
		cmd.begin();
		cmd.vkCommandBuffer().fillBuffer(pool.getPoolView()->vkBuffer(), 0uLL, stride, pattern);
		cmd.end();
		queue->submitWait(cmd);
		cmd.release();
	}

	const auto n = static_cast<u32>(pool.getPoolView()->memorySize() / stride) + 1uL;
	std::ignore = pool.acquire(n);

	// The copy and barrier range of grow() is checked by the fixture's validation capture.
	HostBuffer target { device(), stride, VK_BUFFER_USAGE_TRANSFER_DST_BIT };
	std::ranges::fill(target.words(), 0uL);

	auto cmd = cmdPool->make();
	cmd.begin();
	cmd.vkCommandBuffer().copyBuffer(pool.getPoolView()->vkBuffer(), target.buffer.buffer, vk::BufferCopy { 0uLL, 0uLL, stride });
	const vk::MemoryBarrier2 toHost {
		vk::PipelineStageFlagBits2::eCopy, vk::AccessFlagBits2::eTransferWrite,
		vk::PipelineStageFlagBits2::eHost, vk::AccessFlagBits2::eHostRead
	};
	cmd.vkCommandBuffer().pipelineBarrier2(vk::DependencyInfo { {}, toHost });
	cmd.end();
	queue->submitWait(cmd);
	cmd.release();

	EXPECT_EQ(Vector<u32>(std::from_range, target.words()), Vector<u32>(target.words().size(), pattern));

	pool.destroy();
}
