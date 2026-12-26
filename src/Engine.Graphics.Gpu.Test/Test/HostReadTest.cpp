#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/ExecutorGpu.hpp"
#include "../Harness/GpuTest.hpp"
#include "../Harness/IblHelpers.hpp"
#include "../Harness/ReadbackProbe.hpp"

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
			eNone,
			eSwitch,
			eImageRelative,
			eBufferPerPixel,
			eBufferSceneCount,
			eBufferZero
		};

		std::atomic<Mode> mode { Mode::eBuffer };

		/** Makes the next upload body throw once, which fails its frame inside `execute`. */
		std::atomic<bool> armThrow { false };

		std::atomic<u32> wordOffset { 0uL };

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

		/** Uploads 16 consecutive words starting at `wordOffset` into the buffer the pass writes. */
		class UploadBody final :
			public PassBody {
		public:
			explicit UploadBody(const ResourceHandle dst_) :
				dst(dst_) {}

			ResourceHandle dst;

			void record(ref<PassContext> ctx_) override {
				if (armThrow.exchange(false)) {
					throw std::runtime_error { "body failed" };
				}

				// static: the span must outlive translation of the frame
				static auto values = std::array<u32, words> {};
				std::iota(values.begin(), values.end(), wordOffset.load());
				static const auto regions = std::array<engine::graphics::BufferRegion, 1> { { { 0uLL, wordBytes } } };
				ctx_.commands().uploadBuffer(dst, regions, std::as_bytes(std::span<const u32> { values }));
			}
		};

		/** Clears the image the pass writes to (255, 0, 0, 255). */
		class ClearBody final :
			public PassBody {
		public:
			explicit ClearBody(const ResourceHandle dst_) :
				dst(dst_) {}

			ResourceHandle dst;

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
				const auto extent = ctx_.extent(dst);
				ctx_.beginRendering(engine::render::cmd::RenderingInfo {
					.colors = colors,
					.area = vk::Rect2D { { 0L, 0L }, { extent.x, extent.y } }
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

				if (selected == Mode::eBufferZero) {
					// a zero stride resolves to zero bytes: nothing to copy
					const auto empty = builder_.resource(
						"empty",
						BufferDesc { .size = SizeRule { .mode = SizeRule::Mode::eSceneCount, .stride = 0uLL, .countName = "n", .capacity = 16uLL, .growth = 2.F } },
						Lifetime::eTransient,
						Unwritten::eClear
					);
					builder_.pass<NoBody>("fill").kind(PassKind::eTransfer).writes(empty, Access::eTransferDst);
					static_cast<void>(builder_.readback(empty));
					return;
				}

				if (selected == Mode::eBufferPerPixel || selected == Mode::eBufferSceneCount) {
					const auto counted = selected == Mode::eBufferSceneCount;
					const auto pixels = builder_.resource(
						"counters",
						BufferDesc {
							.size = counted ?
							SizeRule { .mode = SizeRule::Mode::eSceneCount, .stride = 4uLL, .countName = "n", .capacity = 16uLL, .growth = 2.F } :
							SizeRule { .mode = SizeRule::Mode::ePerTargetPixel, .stride = 4uLL }
						},
						Lifetime::eTransient,
						Unwritten::eClear
					);
					builder_.pass("upload", BodyFactory { [pixels] { return makeBody<UploadBody>(pixels); } })
						.kind(PassKind::eTransfer)
						.writes(pixels, Access::eTransferDst);
					static_cast<void>(builder_.readback(pixels));
					return;
				}

				if (selected == Mode::eImage || selected == Mode::eImageRelative) {
					const auto relative = selected == Mode::eImageRelative;
					const auto image = builder_.resource(
						"counters",
						ImageDesc {
							.format = vk::Format::eR8G8B8A8Unorm,
							.extent = ExtentRule {
								.mode = relative ? ExtentRule::Mode::eTargetRelative : ExtentRule::Mode::eFixed,
								.fixed = math::uivec3 { side, side, 1 },
								.scale = 1.F
							},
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

				if (selected == Mode::eSwitch) {
					const auto probe = builder_.resource(
						"counters",
						BufferDesc { .size = SizeRule { .mode = SizeRule::Mode::eFixed, .bytes = wordBytes } },
						Lifetime::eTransient,
						Unwritten::eClear
					);
					builder_.switch_("probe", 2u)
						.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("idle").kind(PassKind::eTransfer).writes(probe, Access::eTransferDst); })
						.branch(
							1u,
							[&](ref<GroupBuilder> group_) {
								group_.pass("upload", BodyFactory { [probe] { return makeBody<UploadBody>(probe); } })
									.kind(PassKind::eTransfer)
									.writes(probe, Access::eTransferDst);
								static_cast<void>(group_.readback(probe));
							}
						);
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
				armThrow = false;
				wordOffset = 0uL;
				ExecutorGpu::TearDown();
			}

			/** Renders frames until no compile is outstanding or the frame cap; releases all but the last. */
			void renderUntilIdle(ref<GraphRenderer> renderer_, auto&& frame_, auto&& release_) {
				for (auto attempt = 1uz;; ++attempt) {
					const auto idleBefore = renderer_.inflightCompiles() == 0uL;
					const auto compilesBefore = renderer_.counters().compiles;
					frame_();
					const auto idle = idleBefore && renderer_.inflightCompiles() == 0uL && compilesBefore == renderer_.counters().compiles;
					if (idle || attempt >= ReadbackProbe::maxFrames) {
						return;
					}

					release_();
					std::this_thread::yield();
				}
			}

			/** Renders until idle and returns the last frame with its entries unreleased. */
			[[nodiscard]] FrameResult drive(ref<GraphRenderer> renderer_, const u32 slot_, const u64 frame_, const u32 branch_ = 0uL, const u32 size_ = 64uL, const u64 hash_ = 0uLL) {
				FrameResult result {};
				SwitchState switches {};
				switches.select("probe", branch_);
				renderUntilIdle(
					renderer_,
					[&] {
						device()->graphicsQueue()->extract();
						awaitOnFiber(
							[&] {
								result = renderer_.frame(
									FrameTarget { .key = targetKey, .extent = extentOf(size_), .slot = slot_ },
									features,
									Settings { .hash = hash_ },
									frame_,
									switches,
									ImportMap {},
									FrameSync {}
								);
							}
						);
					},
					[&] {
						for (const auto& entry : result.readbacks) {
							wait(renderer_, entry.value);
							entry.ring->release(entry.slot);
						}
					}
				);

				EXPECT_TRUE(result.rendered);
				return result;
			}

			/** One raw frame call; true when it threw. */
			[[nodiscard]] bool throws(ref<GraphRenderer> renderer_, const u32 slot_, const u64 frame_) {
				auto thrown = false;
				awaitOnFiber(
					[&] {
						try {
							std::ignore = renderer_.frame(
								FrameTarget { .key = targetKey, .extent = extentOf(64uL), .slot = slot_ },
								features,
								Settings {},
								frame_,
								SwitchState {},
								ImportMap {},
								FrameSync {}
							);
						} catch (const std::runtime_error&) {
							thrown = true;
						}
					}
				);
				return thrown;
			}

			void wait(ref<GraphRenderer> renderer_, const u64 value_) {
				awaitOnFiber([&] { renderer_.vkTimeline().waitable(value_)->wait(); });
			}
		};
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

	TEST_F(HostReadGpu, FullRingSkipsTheCopyAndResumesAfterRelease) {
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source };

		// depth 3: frames 0..2 hold their entries
		auto held = std::vector<ReadbackResult> {};
		for (auto frame = 0uLL; frame < 3uLL; ++frame) {
			const auto result = drive(renderer, static_cast<u32>(frame % 2uLL), frame);
			ASSERT_EQ(result.readbacks.size(), 1uz);
			held.push_back(result.readbacks[0]);
		}

		const auto full = drive(renderer, 1uL, 3uLL);
		EXPECT_TRUE(full.rendered);
		EXPECT_TRUE(full.readbacks.empty());
		wait(renderer, full.value);

		for (const auto& entry : held) {
			wait(renderer, entry.value);
			entry.ring->release(entry.slot);
		}

		const auto resumed = drive(renderer, 0uL, 4uLL);
		ASSERT_EQ(resumed.readbacks.size(), 1uz);
		EXPECT_EQ(resumed.readbacks[0].frame, 4uLL);
		wait(renderer, resumed.value);
		EXPECT_EQ(renderer.counters().ringAllocations, 1uLL);
	}

	TEST_F(HostReadGpu, ThrowingFrameReturnsItsSlots) {
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source };

		// warm up: compiles and builds the ring, then gives the slot back
		const auto warm = drive(renderer, 0uL, 0uLL);
		ASSERT_EQ(warm.readbacks.size(), 1uz);
		wait(renderer, warm.value);
		warm.readbacks[0].ring->release(warm.readbacks[0].slot);

		armThrow = true;
		ASSERT_TRUE(throws(renderer, 1uL, 1uLL));

		// all three slots must be claimable without any release
		for (auto frame = 2uLL; frame < 5uLL; ++frame) {
			const auto result = drive(renderer, static_cast<u32>(frame % 2uLL), frame);
			EXPECT_EQ(result.readbacks.size(), 1uz) << "frame " << frame;
		}
	}

	TEST_F(HostReadGpu, UnselectedBranchReadbackYieldsNoEntry) {
		mode = Mode::eSwitch;
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source };

		const auto off = drive(renderer, 0uL, 0uLL, 0uL);
		EXPECT_TRUE(off.rendered);
		EXPECT_TRUE(off.readbacks.empty());
		wait(renderer, off.value);

		// nothing is held: the unselected frame claimed no slot, so all three deliver without release
		for (auto frame = 1uLL; frame < 4uLL; ++frame) {
			const auto result = drive(renderer, static_cast<u32>(frame % 2uLL), frame, 1uL);
			EXPECT_EQ(result.readbacks.size(), 1uz) << "frame " << frame;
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

	TEST_F(HostReadGpu, ZeroByteBufferReadbackSkipsTheCopyWithoutAClaim) {
		mode = Mode::eBufferZero;
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source };

		for (auto frame = 0uLL; frame < 4uLL; ++frame) {
			const auto result = drive(renderer, 0uL, frame);
			ASSERT_TRUE(result.rendered);
			EXPECT_TRUE(result.readbacks.empty()) << "frame " << frame;
			wait(renderer, result.value);
		}
	}

	TEST_F(HostReadGpu, EntryOutlivesARemap) {
		mode = Mode::eImageRelative;
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source };

		const auto first = drive(renderer, 0uL, 0uLL, 0uL, 16uL);
		ASSERT_EQ(first.readbacks.size(), 1uz);
		const auto held = first.readbacks[0];
		wait(renderer, held.value);

		const auto second = drive(renderer, 0uL, 1uLL, 0uL, 8uL);
		ASSERT_EQ(second.readbacks.size(), 1uz);
		wait(renderer, second.value);
		EXPECT_EQ(second.readbacks[0].ring->bytes(), 8uLL * 8uLL * 4uLL);

		EXPECT_EQ(held.name, "counters");
		const auto got = wordsOf(held.ring->read(held.slot));
		ASSERT_EQ(got.size(), 16uz * 16uz);
		for (const auto word : got) {
			EXPECT_EQ(word, 0xFF0000FFuL);
		}

		held.ring->release(held.slot);
		second.readbacks[0].ring->release(second.readbacks[0].slot);

		// a held entry also survives the adoption of a new graph
		const auto third = drive(renderer, 0uL, 2uLL, 0uL, 8uL);
		ASSERT_EQ(third.readbacks.size(), 1uz);
		const auto kept = third.readbacks[0];
		wait(renderer, kept.value);

		const auto swapped = keyOf(Shape { "forward", { slot("lighting") } }, features, Settings { .hash = 1uLL });
		const auto result = drive(renderer, 0uL, 3uLL, 0uL, 8uL, 1uLL);
		wait(renderer, result.value);
		for (const auto& entry : result.readbacks) {
			entry.ring->release(entry.slot);
		}

		EXPECT_EQ(result.key, swapped);

		EXPECT_EQ(kept.name, "counters");
		const auto words8 = wordsOf(kept.ring->read(kept.slot));
		ASSERT_EQ(words8.size(), 8uz * 8uz);
		EXPECT_EQ(words8[0], 0xFF0000FFuL);
		kept.ring->release(kept.slot);
		EXPECT_EQ(renderer.counters().ringAllocations, 3uLL);
	}

	TEST_F(HostReadGpu, ShrinkingBufferRemapCopiesTheNewSize) {
		mode = Mode::eBufferPerPixel;
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source };

		for (const auto [frame, size, bytes] : { std::tuple { 0uLL, 16uL, 1024uz }, std::tuple { 1uLL, 8uL, 256uz } }) {
			const auto result = drive(renderer, 0uL, frame, 0uL, size);
			ASSERT_EQ(result.readbacks.size(), 1uz);
			wait(renderer, result.value);

			const auto got = wordsOf(result.readbacks[0].ring->read(result.readbacks[0].slot));
			ASSERT_EQ(got.size() * 4uz, bytes);
			for (auto i = 0uz; i < words; ++i) {
				EXPECT_EQ(got[i], i);
			}

			result.readbacks[0].ring->release(result.readbacks[0].slot);
		}

		EXPECT_EQ(renderer.counters().ringAllocations, 2uLL);
	}

	TEST_F(HostReadGpu, SceneCountShrinkRebuildsTheRing) {
		mode = Mode::eBufferSceneCount;
		auto count = std::atomic<u64> { 32uLL };
		GraphRenderer renderer {
			Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source, nullptr,
			[&count](const StringView) { return count.load(); }
		};

		for (const auto [frame, scene, bytes] : { std::tuple { 0uLL, 32uLL, 128uLL }, std::tuple { 1uLL, 16uLL, 64uLL } }) {
			count = scene;
			const auto result = drive(renderer, 0uL, frame, 0uL, 16uL);
			ASSERT_EQ(result.readbacks.size(), 1uz);
			wait(renderer, result.value);
			EXPECT_EQ(result.readbacks[0].ring->bytes(), bytes);
			result.readbacks[0].ring->release(result.readbacks[0].slot);
		}

		EXPECT_EQ(renderer.counters().ringAllocations, 2uLL);
	}

	TEST_F(HostReadGpu, SceneCountGrowthRebuildsTheRingWithinTheBuffer) {
		mode = Mode::eBufferSceneCount;
		auto count = std::atomic<u64> { 16uLL };
		GraphRenderer renderer {
			Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source, nullptr,
			[&count](const StringView) { return count.load(); }
		};

		// growth re-plans the buffer through outgrown(snapshot) and sizes the ring from the same snapshot, so the ring never exceeds the buffer (assertrt)
		for (const auto [frame, scene, bytes] : { std::tuple { 0uLL, 16uLL, 64uLL }, std::tuple { 1uLL, 64uLL, 256uLL } }) {
			count = scene;
			const auto result = drive(renderer, 0uL, frame, 0uL, 16uL);
			ASSERT_EQ(result.readbacks.size(), 1uz);
			wait(renderer, result.value);
			EXPECT_EQ(result.readbacks[0].ring->bytes(), bytes);
			result.readbacks[0].ring->release(result.readbacks[0].slot);
		}

		EXPECT_EQ(renderer.counters().ringAllocations, 2uLL);
	}

	TEST_F(HostReadGpu, SharedRingSurvivesOneSlotRemapping) {
		mode = Mode::eImageRelative;
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source };

		const auto zero = drive(renderer, 0uL, 0uLL, 0uL, 16uL);
		const auto one = drive(renderer, 1uL, 1uLL, 0uL, 16uL);
		ASSERT_EQ(zero.readbacks.size(), 1uz);
		ASSERT_EQ(one.readbacks.size(), 1uz);
		EXPECT_EQ(renderer.counters().ringAllocations, 1uLL);
		wait(renderer, zero.value);
		wait(renderer, one.value);
		zero.readbacks[0].ring->release(zero.readbacks[0].slot);

		// slot 0 remaps while slot 1's entry is still held
		const auto two = drive(renderer, 0uL, 2uLL, 0uL, 8uL);
		ASSERT_EQ(two.readbacks.size(), 1uz);
		wait(renderer, two.value);
		EXPECT_EQ(renderer.counters().ringAllocations, 2uLL);

		const auto held = wordsOf(one.readbacks[0].ring->read(one.readbacks[0].slot));
		ASSERT_EQ(held.size(), 16uz * 16uz);
		EXPECT_EQ(held[0], 0xFF0000FFuL);
		one.readbacks[0].ring->release(one.readbacks[0].slot);

		// slot 1 follows to the same extent: the ring is reused
		const auto three = drive(renderer, 1uL, 3uLL, 0uL, 8uL);
		ASSERT_EQ(three.readbacks.size(), 1uz);
		wait(renderer, three.value);
		EXPECT_EQ(renderer.counters().ringAllocations, 2uLL);
		EXPECT_EQ(three.readbacks[0].ring.get(), two.readbacks[0].ring.get());

		two.readbacks[0].ring->release(two.readbacks[0].slot);
		three.readbacks[0].ring->release(three.readbacks[0].slot);
	}

	TEST_F(HostReadGpu, SlotsAtDifferentExtentsDoNotChurnTheRing) {
		mode = Mode::eImageRelative;
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source };

		// slot 0 stays at 16, slot 1 at 8: the later remap owns the ring, the other slot's copy is skipped
		auto delivered = std::array<u32, 2uz> {};
		for (auto frame = 0uLL; frame < 8uLL; ++frame) {
			const auto slot = static_cast<u32>(frame % 2uLL);
			const auto result = drive(renderer, slot, frame, 0uL, slot == 0uL ? 16uL : 8uL);
			ASSERT_TRUE(result.rendered);
			wait(renderer, result.value);
			delivered[slot] += static_cast<u32>(result.readbacks.size());
			for (const auto& entry : result.readbacks) {
				entry.ring->release(entry.slot);
			}

			if (frame >= 1uLL) {
				EXPECT_EQ(renderer.counters().ringAllocations, 2uLL) << "frame " << frame;
			}
		}

		EXPECT_EQ(delivered[0], 1uL);
		EXPECT_EQ(delivered[1], 4uL);
	}

	TEST_F(HostReadGpu, BothSlotsChangingSizeRebuildOncePerSlotAndKeepOneRing) {
		mode = Mode::eImageRelative;
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source };

		const auto settle = [&](const u32 slot_, const u64 frame_, const u32 size_) {
			const auto result = drive(renderer, slot_, frame_, 0uL, size_);
			wait(renderer, result.value);
			for (const auto& entry : result.readbacks) {
				entry.ring->release(entry.slot);
			}
			return result;
		};

		settle(0uL, 0uLL, 16uL);
		settle(1uL, 1uLL, 16uL);
		EXPECT_EQ(renderer.counters().ringAllocations, 1uLL);

		// both slots move to a different size in the same round: each rebuilds over the other's record
		settle(0uL, 2uLL, 8uL);
		EXPECT_EQ(renderer.counters().ringAllocations, 2uLL);
		settle(1uL, 3uLL, 32uL);
		EXPECT_EQ(renderer.counters().ringAllocations, 3uLL);

		// slot 0's size did not change, so it does not rebuild again even though the shared ring follows slot 1
		settle(0uL, 4uLL, 8uL);
		EXPECT_EQ(renderer.counters().ringAllocations, 3uLL);
	}

	TEST_F(HostReadGpu, ResizeKeepsAFixedSizeRing) {
		mode = Mode::eBuffer;
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source };

		auto frame = 0uLL;
		for (const auto size : { 16uL, 8uL, 32uL }) {
			const auto result = drive(renderer, 0uL, frame++, 0uL, size);
			ASSERT_EQ(result.readbacks.size(), 1uz);
			wait(renderer, result.value);
			result.readbacks[0].ring->release(result.readbacks[0].slot);
			EXPECT_EQ(renderer.counters().ringAllocations, 1uLL);
		}
	}

	TEST_F(HostReadGpu, DriverHandsReadbacksToTheRenderedHook) {
		mode = Mode::eBuffer;
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source };

		auto delivered = std::vector<ReadbackResult> {};
		GraphFrameDriver driver {
			device(), renderer, features, Settings {}, InputsFn {}, {}, {},
			[&delivered](engine::render::RenderTargetKey, ref<const FrameResult> result_) { delivered.append_range(result_.readbacks); }
		};

		const auto step = [&](const u64 frame_) {
			device()->graphicsQueue()->extract();
			auto rendered = false;
			awaitOnFiber(
				[&] {
					auto request = engine::render::FrameRequest {
						.targetKey = targetKey, .extent = math::uivec2 { 64uL, 64uL }, .frame = frame_
					};
					rendered = driver.frame(request);
				}
			);
			return rendered;
		};
		const auto releaseDelivered = [&] {
			for (const auto& entry : delivered) {
				wait(renderer, entry.value);
				entry.ring->release(entry.slot);
			}

			delivered.clear();
		};

		auto frame = 0uLL;
		renderUntilIdle(renderer, [&] { std::ignore = step(frame++); }, releaseDelivered);
		releaseDelivered();

		// more frames than the ring is deep (`frameSlots + 1`), so a slot that is not released shows up
		for (const auto end = frame + 8uLL; frame < end; ++frame) {
			wordOffset = static_cast<u32>(frame);
			ASSERT_TRUE(step(frame));
			ASSERT_EQ(delivered.size(), 1uz) << "frame " << frame;

			const auto& entry = delivered.front();
			EXPECT_EQ(entry.frame, frame);
			wait(renderer, entry.value);

			const auto got = wordsOf(entry.ring->read(entry.slot));
			ASSERT_EQ(got.size(), words);
			for (auto i = 0uz; i < words; ++i) {
				EXPECT_EQ(got[i], frame + i);
			}

			releaseDelivered();
		}
	}
}
