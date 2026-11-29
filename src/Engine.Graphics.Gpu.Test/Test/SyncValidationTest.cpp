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
	class SyncValidation :
		public GpuTest {};

	inline constexpr static u32 wordCount = 64uL;
}

TEST_F(SyncValidation, MissingBarrierIsReported) {

	const auto bytes = static_cast<u64>(wordCount) * sizeof(u32);
	HostBuffer source { device(), bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT };
	HostBuffer target { device(), bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT };

	const auto queue = device()->graphicsQueue();
	struct Recording {
		CommandBuffer cmd;

		~Recording() {
			cmd.release();
		}
	} recording { queue->pool()->make() };

	// Sync validation reports hazards inside one command buffer while recording, so expect them from here on
	const auto expected = validation().expect("SYNC-HAZARD-READ-AFTER-WRITE");

	// Fill, then copy from the filled buffer, without a barrier between the two
	recording.cmd.begin();
	recording.cmd.vkCommandBuffer().fillBuffer(source.buffer.buffer, 0uLL, VK_WHOLE_SIZE, 1uL);
	recording.cmd.vkCommandBuffer().copyBuffer(source.buffer.buffer, target.buffer.buffer, vk::BufferCopy { 0uLL, 0uLL, bytes });
	recording.cmd.end();

	queue->submitWait(recording.cmd);
	const auto errors = expected.messages();

	String joined {};
	for (const auto& message : errors) {
		joined.append(message).append("\n");
	}

	EXPECT_TRUE(std::ranges::any_of(errors, [](ref<const String> m_) { return m_.contains("SYNC-HAZARD-READ-AFTER-WRITE"); }))
		<< joined;
}
