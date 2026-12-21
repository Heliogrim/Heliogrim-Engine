#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/ExecutorGpu.hpp"
#include "../Harness/GpuTest.hpp"

import Engine.Accel.Lang;
import Engine.Common;
import Engine.Core;
import Engine.Diagnostics;
import Engine.Driver.Vulkan;
import Engine.Graphics;
import Engine.Graphics.Render;
import Engine.Graphics.Render.Command;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import Engine.Graphics.RenderGraph.Renderer;
import Engine.Graphics.Scene;
import std;

using namespace hg;
using namespace hg::engine::render::graph;
namespace ir = hg::engine::accel::lang::ir;

namespace hg::test::gpu {
	namespace {
		constexpr auto words = 16uz;
		constexpr auto wordBytes = words * 4uLL;
		constexpr auto side = 16uL;

		enum class Mode : u8 {
			eBuffer,
			ePersistentBuffer,
			eImage,
			eNone
		};

		std::atomic<Mode> mode { Mode::eBuffer };

		class NoInterfaces final :
			public InterfaceSource {
		public:
			Result<Vector<ir::InterfaceDesc>, engine::diag::Diagnostic> interfacesOf(EffectRef, ref<const Specialisation>) override {
				return Expected<Vector<ir::InterfaceDesc>> { Vector<ir::InterfaceDesc> {} };
			}

			Vector<String> materialBindingIds(EffectRef) override {
				return {};
			}
		};

		/** Uploads the words 0..15 into the buffer the pass writes. */
		class UploadBody final :
			public PassBody {
		public:
			ResourceHandle dst;

			explicit UploadBody(const ResourceHandle dst_) :
				dst(dst_) {}

			void record(ref<PassContext> ctx_) override {
				static const auto values = [] {
					std::array<u32, words> out {};
					std::iota(out.begin(), out.end(), 0uL);
					return out;
				}();
				static const auto regions = std::array<engine::graphics::BufferRegion, 1> { { { 0uLL, wordBytes } } };
				ctx_.commands().uploadBuffer(dst, regions, std::as_bytes(std::span<const u32> { values }));
			}
		};

		/** Clears the image the pass writes to (255, 0, 0, 255). */
		class ClearBody final :
			public PassBody {
		public:
			ResourceHandle dst;

			explicit ClearBody(const ResourceHandle dst_) :
				dst(dst_) {}

			void record(ref<PassContext> ctx_) override {
				const auto colors = std::array {
					engine::render::cmd::RenderingAttachment {
						ResourceView { dst, Range { 0uL, 1uL }, Range { 0uL, 1uL }, vk::ImageAspectFlagBits::eColor },
						vk::ImageLayout::eColorAttachmentOptimal,
						vk::AttachmentLoadOp::eClear,
						vk::AttachmentStoreOp::eStore,
						vk::ClearValue { vk::ClearColorValue { std::array { 1.F, 0.F, 0.F, 1.F } } }
					}
				};
				ctx_.beginRendering(engine::render::cmd::RenderingInfo {
					.colors = colors,
					.area = vk::Rect2D { { 0L, 0L }, { side, side } }
				});
				ctx_.commands().endRendering();
			}
		};

		class HostReadBlock final :
			public EffectBlock {
		public:
			[[nodiscard]] StringView name() const noexcept override {
				return "hostRead";
			}

			void declare(ref<BlockBuilder> builder_) const override {
				builder_.provides(feature("sceneView"));

				const auto selected = mode.load();
				if (selected == Mode::eNone) {
					const auto plain = builder_.resource(
						"plain",
						BufferDesc { .size = SizeRule { .mode = SizeRule::Mode::eFixed, .bytes = wordBytes } },
						Lifetime::eTransient,
						Unwritten::eClear
					);
					builder_.pass<NoBody>("fill").kind(PassKind::eTransfer).writes(plain, Access::eTransferDst);
					return;
				}

				if (selected == Mode::eImage) {
					const auto image = builder_.resource(
						"counters",
						ImageDesc {
							.format = vk::Format::eR8G8B8A8Unorm,
							.extent = ExtentRule { .mode = ExtentRule::Mode::eFixed, .fixed = math::uivec3 { side, side, 1 }, .scale = 1.F },
							.layers = 1,
							.mips = 1,
							.samples = vk::SampleCountFlagBits::e1,
							.clear = None
						},
						Lifetime::eTransient,
						Unwritten::eClear
					);
					builder_.pass(
						"clear", BodyFactory { [image] { return makeBody<ClearBody>(image); } }
					).writes(image, Access::eColorWrite);
					static_cast<void>(builder_.readback(image));
					return;
				}

				const auto persistent = selected == Mode::ePersistentBuffer;
				const auto buffer = persistent ?
					builder_.resource(
						"counters",
						BufferDesc { .size = SizeRule { .mode = SizeRule::Mode::eFixed, .bytes = wordBytes } },
						Lifetime::ePersistent,
						Unwritten::eClear,
						RestingState { vk::ImageLayout::eUndefined, Access::eTransferDst }
					) :
					builder_.resource(
						"counters",
						BufferDesc { .size = SizeRule { .mode = SizeRule::Mode::eFixed, .bytes = wordBytes } },
						Lifetime::eTransient,
						Unwritten::eClear
					);
				builder_.pass("upload", BodyFactory { [buffer] { return makeBody<UploadBody>(buffer); } })
					.kind(PassKind::eTransfer)
					.writes(buffer, Access::eTransferDst);
				static_cast<void>(builder_.readback(buffer));
			}
		};

		class HostReadGpu :
			public ExecutorGpu {
		public:
			BlockRegistry registry {};
			NoInterfaces source {};
			const FeatureSet features { feature("sceneView") };

			void SetUp() override {
				ExecutorGpu::SetUp();
				ASSERT_TRUE(registry.add(make_uptr<HostReadBlock>()).has_value());
			}

			void TearDown() override {
				mode = Mode::eBuffer;
				ExecutorGpu::TearDown();
			}

			[[nodiscard]] static TargetExtent extentOf(const u32 size_) {
				return TargetExtent { .extent = math::uivec3 { size_, size_, 1 } };
			}

			/** Repeats one frame until the async compile finished; a not-yet-rendered frame claims nothing. */
			[[nodiscard]] FrameResult drive(ref<GraphRenderer> renderer_, const u32 slot_, const u64 frame_) {
				FrameResult result {};
				for (auto attempt = 0uz; attempt < 100'000uz && not result.rendered; ++attempt) {
					device()->graphicsQueue()->extract();
					awaitOnFiber(
						[&] {
							result = renderer_.frame(
								FrameTarget { .key = targetKey, .extent = extentOf(64uL), .slot = slot_ },
								features,
								Settings {},
								frame_,
								SwitchState {},
								ImportMap {},
								FrameSync {}
							);
						}
					);
					std::this_thread::yield();
				}

				return result;
			}

			void wait(ref<GraphRenderer> renderer_, const u64 value_) {
				awaitOnFiber([&] { renderer_.vkTimeline().waitable(value_)->wait(); });
			}
		};

		[[nodiscard]] std::vector<u32> wordsOf(const std::span<const std::byte> bytes_) {
			std::vector<u32> out(bytes_.size() / 4uz);
			std::memcpy(out.data(), bytes_.data(), out.size() * 4uz);
			return out;
		}
	}

	TEST_F(HostReadGpu, BufferReadbackMatchesWhatAPassWrote) {
		mode = Mode::eBuffer;
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source };

		const auto result = drive(renderer, 0uL, 0uLL);
		ASSERT_TRUE(result.rendered);
		ASSERT_EQ(result.readbacks.size(), 1uz);

		const auto entry = result.readbacks[0];
		EXPECT_EQ(entry.name, "counters");
		EXPECT_EQ(entry.frame, 0uLL);
		wait(renderer, entry.value);

		const auto got = wordsOf(entry.ring->read(entry.slot));
		ASSERT_EQ(got.size(), words);
		for (auto i = 0uz; i < words; ++i) {
			EXPECT_EQ(got[i], i);
		}

		entry.ring->release(entry.slot);
	}

	TEST_F(HostReadGpu, ImageReadbackMatchesAClear) {
		mode = Mode::eImage;
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source };

		const auto result = drive(renderer, 0uL, 0uLL);
		ASSERT_TRUE(result.rendered);
		ASSERT_EQ(result.readbacks.size(), 1uz);

		const auto entry = result.readbacks[0];
		EXPECT_EQ(entry.name, "counters");
		wait(renderer, entry.value);

		const auto got = wordsOf(entry.ring->read(entry.slot));
		ASSERT_EQ(got.size(), static_cast<u64>(side * side));
		for (const auto word : got) {
			EXPECT_EQ(word, 0xFF0000FFuL);
		}

		entry.ring->release(entry.slot);
	}

	TEST_F(HostReadGpu, PersistentBufferReadsBack) {
		mode = Mode::ePersistentBuffer;
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source };

		const auto result = drive(renderer, 0uL, 0uLL);
		ASSERT_TRUE(result.rendered);
		ASSERT_EQ(result.readbacks.size(), 1uz);

		const auto entry = result.readbacks[0];
		EXPECT_EQ(entry.name, "counters");
		wait(renderer, entry.value);

		const auto got = wordsOf(entry.ring->read(entry.slot));
		ASSERT_EQ(got.size(), words);
		for (auto i = 0uz; i < words; ++i) {
			EXPECT_EQ(got[i], i);
		}

		entry.ring->release(entry.slot);
	}

	TEST_F(HostReadGpu, SteadyStateAllocatesNoRing) {
		mode = Mode::eBuffer;
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source };

		auto frame = 0uLL;
		for (; frame < 8uLL; ++frame) {
			const auto result = drive(renderer, 0uL, frame);
			ASSERT_TRUE(result.rendered);
			ASSERT_EQ(result.readbacks.size(), 1uz);
			EXPECT_EQ(renderer.counters().ringAllocations, 1uLL);

			wait(renderer, result.readbacks[0].value);
			result.readbacks[0].ring->release(result.readbacks[0].slot);
		}

		for (; frame < 16uLL; ++frame) {
			const auto result = drive(renderer, static_cast<u32>(frame % 2uLL), frame);
			ASSERT_TRUE(result.rendered);
			ASSERT_EQ(result.readbacks.size(), 1uz);
			EXPECT_EQ(renderer.counters().ringAllocations, 1uLL);

			wait(renderer, result.readbacks[0].value);
			result.readbacks[0].ring->release(result.readbacks[0].slot);
		}
	}

	TEST_F(HostReadGpu, GraphWithoutReadbackHasNoRingAndEmptySpan) {
		mode = Mode::eNone;
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source };

		for (auto frame = 0uLL; frame < 4uLL; ++frame) {
			const auto result = drive(renderer, 0uL, frame);
			ASSERT_TRUE(result.rendered);
			EXPECT_TRUE(result.readbacks.empty());
			wait(renderer, result.value);
		}

		EXPECT_EQ(renderer.counters().ringAllocations, 0uLL);
	}
}
