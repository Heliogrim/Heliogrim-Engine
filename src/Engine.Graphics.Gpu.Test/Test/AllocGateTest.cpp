#include "../pch.h"

/**/

#include "../Harness/EditorSceneBoot.hpp"

import Engine.Assets;
import Engine.Assets.Type;
import Engine.Graphics.Loader;
import Engine.Memory;
import Engine.Reflow;
import Engine.Resource;
import Engine.Scheduler;
import std;

#if defined(HG_ALLOC_GATE)

import Engine.Memory.Gate;

using namespace hg::test::gpu;
using namespace hg::engine::memory;
using namespace hg;
using namespace hg::engine;

static_assert(_ITERATOR_DEBUG_LEVEL == 0, "the gate tree is RelWithDebInfo; a differing iterator level clashes with the vendor binaries");

namespace {
	class AllocHookScope :
		public ::testing::Test {};

	class AllocHook :
		public ExecutorGpu {};

	/** Escapes the pointer so the allocation cannot be elided. */
	std::atomic<int*> sink { nullptr };

	constexpr auto overAlignment = 4uz * __STDCPP_DEFAULT_NEW_ALIGNMENT__;

	struct alignas(overAlignment) OverAligned {
		int value;
	};

	std::atomic<ptr<OverAligned>> alignedSink { nullptr };

	void allocate(const std::size_t count_) {
		delete[] sink.exchange(new int[count_]);
	}
}

TEST_F(AllocHookScope, CountsOnlyInsideScope) {
	gate::resetCounts();

	delete sink.exchange(new int);
	EXPECT_EQ(gate::global().watchedAllocs, 0uLL);

	{
		auto scope = engine::scheduler::fiber::self::WatchScope {};
		delete sink.exchange(new int);
	}

	const auto counts = gate::global();
	EXPECT_EQ(counts.watchedAllocs, 1uLL);
	EXPECT_GE(counts.watchedBytes, 4uLL);
	EXPECT_EQ(gate::thisThread().watchedAllocs, 1uLL);
}

TEST_F(AllocHookScope, CountsFreesOfTheCallingThread) {
	delete sink.exchange(new int);
	const auto threadBefore = gate::thisThread().totalFrees;
	const auto globalBefore = gate::global().totalFrees;

	delete sink.exchange(nullptr);
	const auto threadAfter = gate::thisThread().totalFrees;
	const auto globalAfter = gate::global().totalFrees;

	::operator delete(nullptr);
	const auto threadAfterNull = gate::thisThread().totalFrees;

	::operator delete(nullptr, std::align_val_t { overAlignment });
	const auto threadAfterAlignedNull = gate::thisThread().totalFrees;

	delete alignedSink.exchange(new OverAligned);
	const auto alignedBefore = gate::thisThread().totalFrees;

	delete alignedSink.exchange(nullptr);
	const auto alignedAfter = gate::thisThread().totalFrees;

	EXPECT_EQ(threadAfter - threadBefore, 1uLL);
	EXPECT_GE(globalAfter - globalBefore, 1uLL);
	EXPECT_EQ(threadAfterNull - threadAfter, 0uLL);
	EXPECT_EQ(threadAfterAlignedNull - threadAfterNull, 0uLL);
	EXPECT_EQ(alignedAfter - alignedBefore, 1uLL);
}

TEST_F(AllocHook, FollowsFiberAcrossYield) {
	gate::resetCounts();

	std::latch done { 2 };
	_scheduler->exec(
		engine::scheduler::task::make_task(
			[&done] {
				{
					auto scope = engine::scheduler::fiber::self::WatchScope {};
					for (auto i = 0uz; i < 10uz; ++i) {
						engine::scheduler::fiber::self::yield();
						allocate(4uz);
					}
				}

				done.count_down();
			}
		)
	);
	_scheduler->exec(
		engine::scheduler::task::make_task(
			[&done] {
				for (auto i = 0uz; i < 100uz; ++i) {
					allocate(4uz);
				}

				done.count_down();
			}
		)
	);

	done.wait();
	// assumes yield() itself does not allocate
	EXPECT_EQ(gate::global().watchedAllocs, 10uLL);
}

namespace {
	/** Ui target to host buffer copy, so the reflow fragment has a contributor to `present`. */
	class AllocGateReadbackBlock final :
		public EffectBlock {
	public:
		[[nodiscard]] StringView name() const noexcept override {
			return "alloc-gate-ui-readback";
		}

		void declare(ref<BlockBuilder> builder_) const override {
			builder_.provides(feature("uiReadback"));
			const auto target = builder_.import(
				"target",
				ImageDesc {
					.format = vk::Format::eB8G8R8A8Unorm,
					.extent = ExtentRule { .mode = ExtentRule::Mode::eTargetRelative, .fixed = {}, .scale = 1.F },
					.layers = 1uL,
					.mips = 1uL,
					.samples = vk::SampleCountFlagBits::e1,
					.clear = None,
					.cube = false
				},
				RestingState { vk::ImageLayout::eShaderReadOnlyOptimal, Access::eSampled }
			);
			const SizeRule fixed {
				.mode = SizeRule::Mode::eFixed, .bytes = 4uLL * sceneSide * sceneSide, .stride = 0uLL, .countName = {}, .capacity = 0uLL, .growth = 1.F
			};
			const auto out = builder_.import(
				"uiReadback", BufferDesc { .size = fixed }, RestingState { vk::ImageLayout::eUndefined, Access::eTransferDst }
			);
			builder_.pass("uiReadback", [target, out] { return makeBody<ImageCopyBody>(target, out, sceneSide, sceneSide); })
			        .kind(PassKind::eTransfer)
			        .reads(target, Access::eTransferSrc)
			        .writes(out, Access::eTransferDst);
			builder_.slot(slot("present")).contributes(out);
		}
	};

	class AllocGate :
		public EditorSceneBoot {
	protected:
		/** Frames until the render pages stay unchanged for 5 frames (3 in flight + 2), then 100 counted frames. */
		template <typename Frame_>
		void gateFrames(Frame_&& frame_) {
			auto stable = 0uz;
			auto last = snapshot(Tag::eRender).pages;
			auto warmed = false;
			for (auto i = 0uz; i < 200uz && not warmed; ++i) {
				ASSERT_TRUE(frame_());
				const auto pages = snapshot(Tag::eRender).pages;
				stable = pages == last ? stable + 1uz : 0uz;
				last = pages;
				warmed = stable >= 5uz;
			}
			ASSERT_TRUE(warmed) << "render pages still changing after 200 frames";

			device()->vkDevice().waitIdle();
			gate::resetCounts();
			const auto u0 = snapshot(Tag::eRender).upstreamAllocs;
			for (auto i = 0uz; i < 100uz; ++i) {
				ASSERT_TRUE(frame_());
			}
			device()->vkDevice().waitIdle();

			const auto counts = gate::global();
			std::println("[allocgate] 100 frames: watched {} ({} B), total {} ({} per frame)", counts.watchedAllocs, counts.watchedBytes, counts.totalAllocs, counts.totalAllocs / 100uLL);
			EXPECT_EQ(counts.watchedAllocs, 0uLL);
			EXPECT_EQ(snapshot(Tag::eRender).upstreamAllocs - u0, 0uLL);
		}
	};
}

TEST_F(AllocGate, SceneFramesAllocateNothingWatched) {
	const ShaderReader reader { readShader };
	MaterialScene scene { device(), reader, FixedCamera {}.light };
	mustAdd(scene.registry, make_uptr<EndBlock>(sceneColorFormat));
	mustAdd(scene.registry, make_uptr<SceneReadbackBlock>(false, sceneSide, sceneSide, 8uLL * sceneSide * sceneSide));
	features = scene.features;
	features.push_back(feature("present"));
	features.push_back(feature("sceneReadback"));

	auto out = HostBuffer { device(), 8uLL * sceneSide * sceneSide, VK_BUFFER_USAGE_TRANSFER_DST_BIT };
	auto imports = scene.imports;
	imports.emplace("sceneReadback", ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { out.buffer.buffer }, .size = 8uLL * sceneSide * sceneSide }, contentSerial() });

	GraphRenderer renderer { makeSceneShape(), scene.registry, GraphPolicy {}, device(), *_scheduler, *source, source.get() };
	auto frame = 0uLL;
	gateFrames([&] { return pump(renderer, frame++, imports); });
}

// Open: text path (no default font asset is registered by the editor boot in tests), quads only here.
TEST_F(AllocGate, UiFramesAllocateNothingWatched) {
	const ShaderReader reader { readShader };
	ReflowCapture capture { device() };
	FlatImage target { device(), { 0.F, 0.F, 0.F, 0.F }, vk::Format::eB8G8R8A8Unorm, sceneSide };
	auto out = HostBuffer { device(), 4uLL * sceneSide * sceneSide, VK_BUFFER_USAGE_TRANSFER_DST_BIT };
	FlatImage white { device(), { 1.F, 1.F, 1.F, 1.F } };
	UiInputs inputs {};
	inputs.defaultImage = white.view();

	mustAdd(registry, make_uptr<ReflowFragment>(makeUiEffect(reader), &inputs));
	mustAdd(registry, make_uptr<AllocGateReadbackBlock>());
	features.push_back(feature("editorUi"));
	features.push_back(feature("uiReadback"));

	ImportMap imports {};
	imports.emplace("target", ImportedResource { target.resource, contentSerial() });
	imports["target"].resource.views = target.views.get();
	imports.emplace("uiReadback", ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { out.buffer.buffer }, .size = 4uLL * sceneSide * sceneSide }, contentSerial() });

	GraphRenderer renderer { Shape { "editor", { slot("ui"), slot("present") } }, registry, GraphPolicy {}, device(), *_scheduler, *source, source.get() };
	const auto key = targetKey;
	constexpr auto side = static_cast<float>(sceneSide);
	const math::Extent2f32 full { side, side, 0.F, 0.F };

	FrameSync sync {};
	auto frame = 0uLL;
	gateFrames(
		[&] {
			auto& records = capture.recordsOf(key);
			records.reset();
			records.pushRootScissor(full);
			records.pushScissor(full);
			for (auto i = 0uz; i < 400uz; ++i) {
				const auto x = static_cast<float>(i % 60uz);
				records.drawRect({ x, x }, { x + 2.F, x + 2.F }, { 255u, 128u, 0u, 255u });
			}
			records.pushRootScissor(full);

			capture.fill(key, records, inputs, sync);
			return pump(renderer, frame++, imports, Settings {}, sync);
		}
	);
}

#else

TEST(AllocHook, SkippedWithoutGate) {
	GTEST_SKIP() << "built without HELIOGRIM_ALLOC_GATE";
}

TEST(AllocHookScope, SkippedWithoutGate) {
	GTEST_SKIP() << "built without HELIOGRIM_ALLOC_GATE";
}

TEST(AllocGate, SkippedWithoutGate) {
	GTEST_SKIP() << "built without HELIOGRIM_ALLOC_GATE";
}

#endif
