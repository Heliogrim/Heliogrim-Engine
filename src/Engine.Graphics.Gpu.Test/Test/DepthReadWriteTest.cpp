#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/SceneGpu.hpp"

import Engine.Common;
import Engine.Graphics.Render.Command;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import Engine.Graphics.Render.Passes;
import std;

using namespace hg;
using namespace hg::engine;
using namespace hg::engine::render::graph;

namespace hg::test::gpu {
	namespace {
		std::atomic<u32> recorded { 0uL };

		/** An empty rendering scope over the depth image, which the pass both tests and writes. */
		class DepthReadWriteBody final :
			public PassBody {
		public:
			explicit DepthReadWriteBody(const ResourceHandle depth_) :
				depth(depth_) {}

		public:
			ResourceHandle depth;

		public:
			void record(ref<PassContext> context_) override {
				++recorded;
				auto info = render::cmd::RenderingInfo {};
				info.depth = context_.attachment(whole(depth), vk::ImageLayout::eDepthStencilAttachmentOptimal);
				const auto extent = context_.extent(depth);
				info.area = vk::Rect2D { { 0L, 0L }, { extent.x, extent.y } };

				context_.beginRendering(std::move(info));
				context_.commands().endRendering();
			}
		};

		class DepthReadWriteBlock final :
			public EffectBlock {
		public:
			[[nodiscard]] StringView name() const noexcept override {
				return "depth-read-write";
			}

			void declare(ref<BlockBuilder> builder_) const override {
				builder_.provides(feature("depthReadWrite"));
				const auto targets = declareSceneTargets(builder_, sceneColorFormat);
				builder_.pass("depthReadWrite", [depth = targets.depth] { return makeBody<DepthReadWriteBody>(depth); })
				        .kind(PassKind::eGraphics)
				        .reads(targets.depth, Access::eDepthRead)
				        .writes(targets.depth, Access::eDepthWrite)
				        .pass()
				        .in(slot("depth"));
			}
		};
	}

	// SceneGpu has internal linkage, so each translation unit needs its own suite name
	class DepthReadWriteGpu :
		public SceneGpu {};

	/** VUID-vkCmdBeginRendering-pRenderingInfo-09588: depth test plus depth write in one scope must not be barriered to GENERAL. */
	TEST_F(DepthReadWriteGpu, DepthReadAndWriteInOneRenderingScopeStayValid) {
		ASSERT_TRUE(registry.add(make_uptr<DepthReadWriteBlock>()).has_value());
		features.push_back(feature("depthReadWrite"));

		// the depth readback keeps the pass live
		const auto out = readImage(registry, ImportMap {}, "sceneDepth", static_cast<u64>(sceneSide) * sceneSide * 4uLL, 2uL);
		ASSERT_NE(out, nullptr);
		ASSERT_GT(recorded.load(), 0uL);

		const auto messages = validation().messages();
		EXPECT_TRUE(messages.empty()) << (messages.empty() ? String {} : messages.front());
	}
}
