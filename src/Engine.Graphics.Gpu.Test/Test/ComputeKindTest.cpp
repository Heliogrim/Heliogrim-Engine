#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/ComputeEffect.hpp"
#include "../Harness/ExecutorGpu.hpp"
#include "../Harness/GpuTest.hpp"
#include "../Harness/HostBuffer.hpp"
#include "../Harness/IblHelpers.hpp"
#include "../Harness/SceneGpu.hpp"
#include <deque>

import Engine.Accel.Command;
import Engine.Accel.Compile;
import Engine.Accel.Effect;
import Engine.Accel.Pipeline;
import Engine.Accel.Storage;
import Engine.Common;
import Engine.Core;
import Engine.Driver.Vulkan;
import Engine.Graphics;
import Engine.Graphics.Render.Command;
import Engine.Graphics.Render.Passes;
import Engine.Graphics.RenderGraph.Renderer;
import Engine.Graphics.Render;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import Engine.Scheduler;
import std;

using namespace hg;
using namespace hg::engine;
using namespace hg::engine::render::graph;
using namespace hg::engine::accel;

namespace hg::test::gpu {
	namespace {
		constexpr u32 count = 1000uL;
		constexpr u32 sentinel = 0xDEADBEEFuL;

		/** One compute pass: `dst[i] = src[i] * 3 + i` over the imported `src` and `dst`. */
		class ComputeSmokeBlock final :
			public EffectBlock {
		public:
			explicit ComputeSmokeBlock(EffectRef effect_) :
				effect(std::move(effect_)) {}

		public:
			EffectRef effect;

		public:
			[[nodiscard]] StringView name() const noexcept override {
				return "compute-smoke";
			}

			void declare(ref<BlockBuilder> builder_) const override {
				builder_.provides(feature("sceneView"));
				const auto size = [](const u64 bytes_) {
					return SizeRule {
						.mode = SizeRule::Mode::eFixed, .bytes = bytes_, .stride = 0uLL, .countName = {}, .capacity = 0uLL, .growth = 1.F
					};
				};
				const auto srcBytes = static_cast<u64>(count) * 4uLL;
				const auto dstBytes = static_cast<u64>(count + 1uL) * 4uLL;
				const auto src = builder_.import("src", BufferDesc { .size = size(srcBytes) }, RestingState { vk::ImageLayout::eUndefined, Access::eStorageRead });
				const auto dst = builder_.import("dst", BufferDesc { .size = size(dstBytes) }, RestingState { vk::ImageLayout::eUndefined, Access::eStorageWrite });
				builder_.pass(
					          "smoke", [src, dst] {
						          return makeBody<LambdaBody>(
							          [=](ref<PassContext> c_) {
								          const auto pipeline = c_.pipeline();
								          if (pipeline == nullptr) {
									          return;
								          }

								          auto& cmd = c_.commands();
								          const auto n = count;
								          cmd.bindPipeline(pipeline);
								          cmd.bindBuffer(StringView { "src" }, src, 0uLL, srcBytes);
								          cmd.bindBuffer(StringView { "dst" }, dst, 0uLL, dstBytes);
								          cmd.pushConstants(0u, std::as_bytes(std::span { &n, 1uz }));
								          cmd.dispatch((n + 63uL) / 64uL, 1uL, 1uL);
							          }
						          );
					          }
				          )
				        .effect(effect)
				        .kind(PassKind::eCompute)
				        .reads(src, Access::eStorageRead)
				        .writes(dst, Access::eStorageWrite);
				builder_.slot(slot("lighting")).contributes(dst);
			}
		};

		/** A compute stage next to a vertex stage: `pipelineKindOf` rejects it. */
		EffectRef makeMixedEffect() {
			auto stages = Vector<smr<Stage>> {};
			stages.push_back(make_smr<Stage>(StageFlagBits::eVertex));
			stages.push_back(make_smr<Stage>(StageFlagBits::eCompute));
			auto guid = Guid {};
			GuidGenerate(guid);
			return make_smr<const AccelerationEffect>(new AccelerationEffect { std::move(guid), String { "mixed" }, std::move(stages) });
		}

		/** Seeds `args` with zero groups so stale pool contents cannot satisfy the test if the producer never runs. */
		inline constexpr static StringView indirectSeedSource =
			"@output (mode = bind, id = \"args\", class = storage, access = write) block args { u32[] values; };\n"
			"@compute (local_size = [3, 1, 1])\n"
			"fn main() {\n"
			"\targs.values[local_invocation_id.x] = 0u;\n"
			"}\n";

		/** Pass A writes `(3, 1, 1)` into the transient `args`; pass B dispatches indirect from it and marks each group. */
		inline constexpr static StringView indirectProducerSource =
			"@output (mode = bind, id = \"args\", class = storage, access = write) block args { u32[] values; };\n"
			"@compute (local_size = [1, 1, 1])\n"
			"fn main() {\n"
			"\targs.values[0] = 3u;\n"
			"\targs.values[1] = 1u;\n"
			"\targs.values[2] = 1u;\n"
			"}\n";

		inline constexpr static StringView indirectConsumerSource =
			"@output (mode = bind, id = \"marks\", class = storage, access = write) block marks { u32[] values; };\n"
			"@compute (local_size = [4, 1, 1])\n"
			"fn main() {\n"
			"\tif (local_invocation_id.x == 0u) { marks.values[workgroup_id.x] = workgroup_id.x + 1u; }\n"
			"}\n";

		class IndirectChainBlock final :
			public EffectBlock {
		public:
			IndirectChainBlock(EffectRef seed_, EffectRef producer_, EffectRef consumer_) :
				seed(std::move(seed_)),
				producer(std::move(producer_)),
				consumer(std::move(consumer_)) {}

		public:
			EffectRef seed;
			EffectRef producer;
			EffectRef consumer;

		public:
			[[nodiscard]] StringView name() const noexcept override {
				return "indirect-chain";
			}

			void declare(ref<BlockBuilder> builder_) const override {
				builder_.provides(feature("sceneView"));
				const auto size = [](const u64 bytes_) {
					return SizeRule {
						.mode = SizeRule::Mode::eFixed, .bytes = bytes_, .stride = 0uLL, .countName = {}, .capacity = 0uLL, .growth = 1.F
					};
				};
				constexpr auto argsBytes = 12uLL;
				constexpr auto marksBytes = 32uLL;
				const auto args = builder_.resource("args", BufferDesc { .size = size(argsBytes) }, Lifetime::eTransient);
				const auto marks = builder_.import("marks", BufferDesc { .size = size(marksBytes) }, RestingState { vk::ImageLayout::eUndefined, Access::eStorageWrite });
				builder_.pass(
					          "seed", [args] {
						          return makeBody<LambdaBody>(
							          [=](ref<PassContext> c_) {
								          const auto pipeline = c_.pipeline();
								          if (pipeline == nullptr) {
									          return;
								          }

								          auto& cmd = c_.commands();
								          cmd.bindPipeline(pipeline);
								          cmd.bindBuffer(StringView { "args" }, args, 0uLL, argsBytes);
								          cmd.dispatch(1uL, 1uL, 1uL);
							          }
						          );
					          }
				          )
				        .effect(seed)
				        .kind(PassKind::eCompute)
				        .writes(args, Access::eStorageWrite);
				builder_.pass(
					          "produce", [args] {
						          return makeBody<LambdaBody>(
							          [=](ref<PassContext> c_) {
								          const auto pipeline = c_.pipeline();
								          if (pipeline == nullptr) {
									          return;
								          }

								          auto& cmd = c_.commands();
								          cmd.bindPipeline(pipeline);
								          cmd.bindBuffer(StringView { "args" }, args, 0uLL, argsBytes);
								          cmd.dispatch(1uL, 1uL, 1uL);
							          }
						          );
					          }
				          )
				        .effect(producer)
				        .kind(PassKind::eCompute)
				        .writes(args, Access::eStorageWrite);
				builder_.pass(
					          "consume", [args, marks] {
						          return makeBody<LambdaBody>(
							          [=](ref<PassContext> c_) {
								          const auto pipeline = c_.pipeline();
								          if (pipeline == nullptr) {
									          return;
								          }

								          auto& cmd = c_.commands();
								          cmd.bindPipeline(pipeline);
								          cmd.bindBuffer(StringView { "marks" }, marks, 0uLL, marksBytes);
								          const auto argsBuffer = c_.buffer(args);
								          const auto argsView = engine::graphics::IndirectBufferView::forDispatch(
								          	argsBuffer.buffer,
								          	argsBuffer.size,
								          	0uLL
								          );
								          cmd.dispatchIndirect(argsView);
							          }
						          );
					          }
				          )
				        .effect(consumer)
				        .kind(PassKind::eCompute)
				        .reads(args, Access::eIndirectRead)
				        .writes(marks, Access::eStorageWrite);
				builder_.slot(slot("lighting")).contributes(marks);
			}
		};

		/** Four rounds of `out[i] = in[i] * 2` over a graph ping-pong pair, seeded by a copy from the imported `seed`. */
		inline constexpr static StringView doubleSource =
			"@input (mode = bind, id = \"prev\", class = storage, access = read) block prev { u32[] values; };\n"
			"@output (mode = bind, id = \"next\", class = storage, access = write) block next { u32[] values; };\n"
			"@compute (local_size = [64, 1, 1])\n"
			"fn main() {\n"
			"\tlet i = global_invocation_id.x;\n"
			"\tnext.values[i] = prev.values[i] * 2u;\n"
			"}\n";

		inline constexpr static StringView copySource =
			"@input (mode = bind, id = \"prev\", class = storage, access = read) block prev { u32[] values; };\n"
			"@output (mode = bind, id = \"next\", class = storage, access = write) block next { u32[] values; };\n"
			"@compute (local_size = [64, 1, 1])\n"
			"fn main() {\n"
			"\tlet i = global_invocation_id.x;\n"
			"\tnext.values[i] = prev.values[i];\n"
			"}\n";

		inline constexpr static u32 chainWords = 256uL;
		inline constexpr static u64 chainBytes = chainWords * 4uLL;

		class PingPongChainBlock final :
			public EffectBlock {
		public:
			PingPongChainBlock(EffectRef effect_, EffectRef copy_) :
				effect(std::move(effect_)),
				copier(std::move(copy_)) {}

		public:
			EffectRef effect;
			EffectRef copier;

		public:
			[[nodiscard]] StringView name() const noexcept override {
				return "pingpong-chain";
			}

			void declare(ref<BlockBuilder> builder_) const override {
				builder_.provides(feature("sceneView"));
				const auto size = SizeRule {
					.mode = SizeRule::Mode::eFixed, .bytes = chainBytes, .stride = 0uLL, .countName = {}, .capacity = 0uLL, .growth = 1.F
				};
				const auto seed = builder_.import("seed", BufferDesc { .size = size }, RestingState { vk::ImageLayout::eUndefined, Access::eStorageRead });
				const auto readback = builder_.import("readback", BufferDesc { .size = size }, RestingState { vk::ImageLayout::eUndefined, Access::eStorageWrite });
				// Imports are not reachable through `PassContext::buffer`, so seed and readback are compute copies bound by name.
				const auto copyBody = [](const ResourceHandle from_, const ResourceHandle to_) {
					return BodyFactory {
						[=] {
							return makeBody<LambdaBody>(
								[=](ref<PassContext> c_) {
									const auto pipeline = c_.pipeline();
									if (pipeline == nullptr) {
										return;
									}

									auto& cmd = c_.commands();
									cmd.bindPipeline(pipeline);
									cmd.bindBuffer(StringView { "prev" }, from_, 0uLL, chainBytes);
									cmd.bindBuffer(StringView { "next" }, to_, 0uLL, chainBytes);
									cmd.dispatch(chainWords / 64uL, 1uL, 1uL);
								}
							);
						}
					};
				};

				auto last = ResourceHandle {};
				builder_.repeat(
					4,
					[&](ref<GroupBuilder> group_, const u32 i_) {
						const auto pp = group_.pingPong("chain", BufferDesc { .size = size });
						if (i_ == 0u) {
							group_.pass("seed", copyBody(seed, pp.read))
							      .effect(copier)
							      .kind(PassKind::eCompute)
							      .bind("prev", seed)
							      .bind("next", pp.read)
							      .reads(seed, Access::eStorageRead)
							      .writes(pp.read, Access::eStorageWrite);
						}

						group_.pass(
							      "round", [=] {
								      return makeBody<LambdaBody>(
									      [=](ref<PassContext> c_) {
										      const auto pipeline = c_.pipeline();
										      if (pipeline == nullptr) {
											      return;
										      }

										      auto& cmd = c_.commands();
										      cmd.bindPipeline(pipeline);
										      cmd.bindBuffer(StringView { "prev" }, pp.read, 0uLL, chainBytes);
										      cmd.bindBuffer(StringView { "next" }, pp.write, 0uLL, chainBytes);
										      cmd.dispatch(chainWords / 64uL, 1uL, 1uL);
									      }
								      );
							      }
						      )
						      .effect(effect)
						      .kind(PassKind::eCompute)
						      .bind("prev", pp.read)
						      .bind("next", pp.write)
						      .reads(pp.read, Access::eStorageRead)
						      .writes(pp.write, Access::eStorageWrite);
						last = pp.write;
					}
				);
				builder_.pass("readback", copyBody(last, readback))
				        .effect(copier)
				        .kind(PassKind::eCompute)
				        .bind("prev", last)
				        .bind("next", readback)
				        .reads(last, Access::eStorageRead)
				        .writes(readback, Access::eStorageWrite);
				builder_.slot(slot("lighting")).contributes(readback);
			}
		};
	}

	class ComputeKindGpu :
		public SceneGpu {
	protected:
		/** Fixture-owned so a failed ASSERT cannot destroy a buffer the GPU still reads; TearDown idles first. */
		std::deque<HostBuffer> buffers {};
		uptr<GraphRenderer> graph {};

	protected:
		void SetUp() override {
			SceneGpu::SetUp();
			features = FeatureSet { feature("sceneView") };
		}

		void TearDown() override {
			device()->vkDevice().waitIdle();
			graph.reset();
			buffers.clear();
			SceneGpu::TearDown();
		}

		ref<HostBuffer> hostBuffer(const u64 bytes_, const VkBufferUsageFlags usage_) {
			return buffers.emplace_back(device(), bytes_, usage_);
		}

		ref<GraphRenderer> makeRenderer() {
			graph = make_uptr<GraphRenderer>(makeSceneShape(), registry, GraphPolicy {}, device(), *_scheduler, *source, source.get());
			return *graph;
		}
	};

	TEST_F(ComputeKindGpu, SmokeMatchesCpu) {
		const auto effect = makeComputeEffect("smoke", smokeComputeSource);
		ASSERT_NE(effect, nullptr);
		ASSERT_TRUE(registry.add(make_uptr<ComputeSmokeBlock>(effect)).has_value());

		constexpr auto usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
		auto& src = hostBuffer(static_cast<u64>(count) * 4uLL, usage);
		auto& dst = hostBuffer(static_cast<u64>(count + 1uL) * 4uLL, usage);
		for (u32 i = 0; i < count; ++i) {
			src.words()[i] = i * 7uL + 1uL;
		}

		ImportMap imports {};
		imports.emplace("src", ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { src.buffer.buffer }, .size = static_cast<u64>(count) * 4uLL }, 1uLL });
		imports.emplace("dst", ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { dst.buffer.buffer }, .size = static_cast<u64>(count + 1uL) * 4uLL }, 1uLL });

		auto& renderer = makeRenderer();
		const auto check = [&] {
			// shortcut: readback relies on waitIdle + coherent memory, no host barrier; add one when the graph supports host-read access
			device()->vkDevice().waitIdle();
			const auto out = dst.words();
			for (u32 i = 0; i < count; ++i) {
				ASSERT_EQ(out[i], (i * 7uL + 1uL) * 3uL + i) << "element " << i;
			}

			ASSERT_EQ(out[count], sentinel);
		};

		std::ranges::fill(dst.words(), sentinel);
		ASSERT_TRUE(pump(renderer, 0uLL, imports));
		ASSERT_NO_FATAL_FAILURE(check());
		const auto compiles = cache->counters().fullCompiles;
		const auto creates = cache->counters().driverCreates;
		EXPECT_GE(creates, 1uL);

		std::ranges::fill(dst.words(), sentinel);
		ASSERT_TRUE(pump(renderer, 1uLL, imports));
		ASSERT_NO_FATAL_FAILURE(check());
		EXPECT_EQ(cache->counters().fullCompiles, compiles);
		EXPECT_EQ(cache->counters().driverCreates, creates);
		EXPECT_TRUE(validation().messages().empty());
	}

	TEST_F(ComputeKindGpu, IndirectChainRunsThreeGroups) {
		const auto seed = makeComputeEffect("indirect-seed", indirectSeedSource);
		const auto producer = makeComputeEffect("indirect-produce", indirectProducerSource);
		const auto consumer = makeComputeEffect("indirect-consume", indirectConsumerSource);
		ASSERT_NE(seed, nullptr);
		ASSERT_NE(producer, nullptr);
		ASSERT_NE(consumer, nullptr);
		ASSERT_TRUE(registry.add(make_uptr<IndirectChainBlock>(seed, producer, consumer)).has_value());

		auto& marks = hostBuffer(32uLL, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT);
		std::ranges::fill(marks.words(), 0uL);

		ImportMap imports {};
		imports.emplace("marks", ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { marks.buffer.buffer }, .size = 32uLL }, 1uLL });

		auto& renderer = makeRenderer();
		ASSERT_TRUE(pump(renderer, 0uLL, imports));
		// shortcut: readback relies on waitIdle + coherent memory, no host barrier; add one when the graph supports host-read access
		device()->vkDevice().waitIdle();
		const std::array<u32, 8> expected { 1uL, 2uL, 3uL, 0uL, 0uL, 0uL, 0uL, 0uL };
		for (u32 i = 0; i < 8uL; ++i) {
			EXPECT_EQ(marks.words()[i], expected[i]) << "word " << i;
		}

		EXPECT_TRUE(validation().messages().empty());
	}

	TEST_F(ComputeKindGpu, FourRoundChainMultipliesBySixteen) {
		const auto effect = makeComputeEffect("double", doubleSource);
		const auto copier = makeComputeEffect("copy", copySource);
		ASSERT_NE(effect, nullptr);
		ASSERT_NE(copier, nullptr);
		ASSERT_TRUE(registry.add(make_uptr<PingPongChainBlock>(effect, copier)).has_value());

		constexpr auto usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
		auto& seed = hostBuffer(chainBytes, usage);
		auto& readback = hostBuffer(chainBytes, usage);
		for (u32 i = 0; i < chainWords; ++i) {
			seed.words()[i] = i + 1uL;
		}

		std::ranges::fill(readback.words(), sentinel);
		ImportMap imports {};
		imports.emplace("seed", ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { seed.buffer.buffer }, .size = chainBytes }, 1uLL });
		imports.emplace("readback", ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { readback.buffer.buffer }, .size = chainBytes }, 1uLL });

		auto& renderer = makeRenderer();
		ASSERT_TRUE(pump(renderer, 0uLL, imports));
		// shortcut: readback relies on waitIdle + coherent memory, no host barrier; add one when the graph supports host-read access
		device()->vkDevice().waitIdle();
		const auto check = [&] {
			for (u32 i = 0; i < chainWords; ++i) {
				ASSERT_EQ(readback.words()[i], (i + 1uL) * 16uL) << "element " << i;
			}
		};
		ASSERT_NO_FATAL_FAILURE(check());
		EXPECT_TRUE(validation().messages().empty());
	}

	TEST_F(ComputeKindGpu, MixedStageEffectYieldsNoPipelineFromPassContext) {
		const auto mixed = makeMixedEffect();
		Declaration decl {};
		ExpandedGraph expanded {};
		expanded.declaration = decl;
		auto spans = lifetimes(order(expanded), expanded);
		auto compiled = Arci<CompiledGraph>::create(
			GraphKey {}, std::move(expanded), Vector<PassHandle> {}, std::move(spans), FrameBarriers {}, Vector<SwitchRange> {}, Vector<FixedState> {}
		);
		DeviceBlockSource blocks { device() };
		ResourcePool resources { blocks };
		constexpr TargetExtent extent { math::uivec3 { 256, 256, 1 } };
		FrameState state { device(), resources, compiled, [](StringView) { return 0uLL; }, extent };
		render::cmd::RenderCommandBuffer commands {};
		const FixedState fixed {};

		auto requests = 0uz;
		const Specialisation specialisation {};
		const PassContext::RequestFn request = [&](ref<const PassPipelineDesc>) {
			++requests;
			return nmpt<const AccelerationPipeline> {};
		};
		const PassContext context { state, commands, nullptr, fixed, 1uL, 0uLL, nullptr, mixed, &specialisation, &request };
		EXPECT_EQ(context.pipelineFor(1uL), nullptr);
		EXPECT_EQ(context.pipelineFor(mixed), nullptr);
		EXPECT_EQ(requests, 0uz);
	}

	TEST_F(ComputeKindGpu, MixedStageEffectIsSkippedByPrewarm) {
		const auto mixed = makeMixedEffect();
		ASSERT_TRUE(registry.add(make_uptr<ComputeSmokeBlock>(mixed)).has_value());

		constexpr auto usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
		auto& src = hostBuffer(static_cast<u64>(count) * 4uLL, usage);
		auto& dst = hostBuffer(static_cast<u64>(count + 1uL) * 4uLL, usage);
		ImportMap imports {};
		imports.emplace("src", ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { src.buffer.buffer }, .size = static_cast<u64>(count) * 4uLL }, 1uLL });
		imports.emplace("dst", ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { dst.buffer.buffer }, .size = static_cast<u64>(count + 1uL) * 4uLL }, 1uLL });

		auto& renderer = makeRenderer();
		// the pass never gets a pipeline, so the frame cannot finish; only the absence of any request matters
		EXPECT_FALSE(pump(renderer, 0uLL, imports));
		EXPECT_EQ(cache->counters().driverCreates, 0uL);
		EXPECT_EQ(cache->counters().fullCompiles, 0uL);
	}
}
