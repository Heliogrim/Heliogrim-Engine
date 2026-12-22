#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/ExecutorGpu.hpp"
#include "../Harness/HostBuffer.hpp"

import Engine.Common;
import Engine.Driver.Vulkan;
import Engine.Graphics;
import Engine.Graphics.Render.Command;
import Engine.Graphics.RenderGraph;
import std;

using namespace hg::test::gpu;
using namespace hg::engine::graphics;
using namespace hg;

namespace {
	class TimestampGpu :
		public ExecutorGpu {};
}

TEST_F(TimestampGpu, TimestampsBracketAFill) {
	constexpr auto bytes = 1024uLL * 1024uLL;

	TimestampPool timestamps { device(), 2uL };

	rg::Declaration decl {};
	rg::BlockBuilder builder { decl };
	const auto outHandle = builder.import(
		"out", rg::BufferDesc { .size = rg::SizeRule { .mode = rg::SizeRule::Mode::eFixed, .bytes = bytes } },
		rg::RestingState { vk::ImageLayout::eUndefined, rg::Access::eHostRead }
	);
	builder.pass<NoBody>("fill").kind(rg::PassKind::eTransfer).writes(outHandle, rg::Access::eTransferDst);
	auto compiled = compile(std::move(decl));
	ASSERT_EQ(compiled->passes().size(), 1uz);

	rg::DeviceBlockSource blockSource { device() };
	rg::ResourcePool pool { blockSource };
	rg::FrameState state {
		device(), pool, compiled, [](StringView) { return 0uLL; }, rg::TargetExtent { math::uivec3 { 256, 256, 1 } }
	};
	state.activate();
	HostBuffer out { device(), bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT };

	LambdaBody fillBody {
		[&](ref<rg::PassContext> c_) {
			c_.commands().resetTimestamps(timestamps, 0uL, 2uL);
			c_.commands().writeTimestamp(timestamps, 0uL, vk::PipelineStageFlagBits2::eTopOfPipe);
			c_.commands().fillBuffer(outHandle, 0uLL, bytes, 0xA5A5A5A5uL);
			c_.commands().writeTimestamp(timestamps, 1uL, vk::PipelineStageFlagBits2::eBottomOfPipe);
		}
	};
	const auto bodies = std::array<ptr<rg::PassBody>, 1> { &fillBody };

	const rg::Executor::ResolveFn resolve = [&](const rg::ResourceHandle handle_) -> Opt<rg::DeviceResource> {
		if (handle_ != outHandle) {
			return {};
		}

		return SomeVal<rg::DeviceResource>(rg::DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { out.buffer.buffer }, .size = bytes });
	};

	rg::CommandPools pools { device() };
	rg::Executor executor { device(), *_scheduler, pools, nullptr, make_uptr<driver::vk::VkRCmdTranslator>() };
	driver::vk::VkTimeline timeline { device()->vkDevice() };
	awaitOnFiber(
		[&] {
			const auto value = executor.execute(*compiled, state, 0uL, {}, bodies, timeline, 0uLL, {}, resolve);
			timeline.waitable(value)->wait();
			executor.retire(0uL, timeline);
		}
	);

	const auto ticks = timestamps.read();
	ASSERT_EQ(ticks.size(), 2uz);
	const auto elapsed = timestampIntervalNs(ticks[0], ticks[1], timestamps.validBits(), timestamps.period());
	EXPECT_GE(elapsed, 0.0);
	EXPECT_LT(elapsed, 1e9);

	timeline.shutdown();
	EXPECT_TRUE(validation().messages().empty());
}
