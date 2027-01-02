#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/ComputeEffect.hpp"
#include "../Harness/ExecutorGpu.hpp"
#include "../Harness/GpuTest.hpp"
#include "../Harness/HostBuffer.hpp"
#include "../Harness/IblHelpers.hpp"
#include "../Harness/ReadbackProbe.hpp"
#include "../Harness/SceneGpu.hpp"

import Engine.Accel.Command;
import Engine.Accel.Compile;
import Engine.Accel.Effect;
import Engine.Accel.Pipeline;
import Engine.Accel.Storage;
import Engine.Common;
import Engine.Core;
import Engine.Driver.Vulkan;
import Engine.Graphics;
import Engine.Graphics.Render;
import Engine.Graphics.Render.Command;
import Engine.Graphics.Render.Passes;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import Engine.Graphics.RenderGraph.Renderer;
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
		/** One group of the subgroup tests. */
		constexpr u32 invocations = 256uL;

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
				static_cast<void>(builder_.readback(dst));
			}
		};

		/** Each row: the subgroup id, the invocations of it in the same branch, all of it after the branch, `src[i]`.
		 *  Copied in IrSpirvGateTest.cpp, `SubgroupComputeGate`. */
		inline constexpr static StringView subgroupBranchSource =
			"@input (mode = bind, id = \"src\", class = storage, access = read) block src { u32[] values; };\n"
			"@output (mode = bind, id = \"dst\", class = storage, access = write) block dst { u32[] values; };\n"
			"@compute (local_size = [256, 1, 1])\n"
			"fn main() {\n"
			"\tlet at = local_invocation_index * 4u;\n"
			"\tlet same = 0u;\n"
			"\tif ((local_invocation_index & 1u) == 0u) { same = subgroup_add(1u); } else { same = subgroup_add(1u); }\n"
			"\tdst.values[at] = subgroup_id;\n"
			"\tdst.values[at + 1u] = same;\n"
			"\tdst.values[at + 2u] = subgroup_count(true);\n"
			"\tdst.values[at + 3u] = src.values[local_invocation_index];\n"
			"}\n";

		/** Subgroup ranks and sums of the subgroups before give each invocation its own slot and its sum over `src`.
		 *  Copied in IrSpirvGateTest.cpp, `SubgroupComputeGate`. */
		inline constexpr static StringView subgroupPrefixSumSource =
			"@input (mode = bind, id = \"src\", class = storage, access = read) block src { u32[] values; };\n"
			"@output (mode = bind, id = \"dst\", class = storage, access = write) block dst { u32[] values; };\n"
			"workgroup counts: u32[256];\n"
			"workgroup sums: u32[256];\n"
			"@compute (local_size = [256, 1, 1])\n"
			"fn main() {\n"
			"\tlet running = subgroup_count(true);\n"
			"\tif (subgroup_elect()) { counts[subgroup_id] = running; }\n"
			"\tbarrier();\n"
			"\tlet slot = subgroup_exclusive_count(true);\n"
			"\tfor (let s = 0u; s < subgroup_id; ++s) { slot += counts[s]; }\n"
			"\tlet value = src.values[slot];\n"
			"\tlet total = subgroup_add(value);\n"
			"\tif (subgroup_elect()) { sums[subgroup_id] = total; }\n"
			"\tbarrier();\n"
			"\tlet sum = subgroup_inclusive_add(value);\n"
			"\tfor (let s = 0u; s < subgroup_id; ++s) { sum += sums[s]; }\n"
			"\tdst.values[slot] = sum;\n"
			"}\n";

		/** One compute pass of a single group over the imported `src` and `dst`, without push constants. */
		class SubgroupBlock final :
			public EffectBlock {
		public:
			SubgroupBlock(EffectRef effect_, const u64 srcBytes_, const u64 dstBytes_) :
				effect(std::move(effect_)),
				srcBytes(srcBytes_),
				dstBytes(dstBytes_) {}

		public:
			EffectRef effect;
			u64 srcBytes;
			u64 dstBytes;

		public:
			[[nodiscard]] StringView name() const noexcept override {
				return "subgroup";
			}

			void declare(ref<BlockBuilder> builder_) const override {
				builder_.provides(feature("sceneView"));
				const auto size = [](const u64 bytes_) {
					return SizeRule {
						.mode = SizeRule::Mode::eFixed, .bytes = bytes_, .stride = 0uLL,
						.countName = {}, .capacity = 0uLL, .growth = 1.F
					};
				};
				const auto src = builder_.import(
					"src", BufferDesc { .size = size(srcBytes) }, RestingState { vk::ImageLayout::eUndefined, Access::eStorageRead }
				);
				const auto dst = builder_.import(
					"dst", BufferDesc { .size = size(dstBytes) }, RestingState { vk::ImageLayout::eUndefined, Access::eStorageWrite }
				);
				builder_.pass(
					"subgroup", [src, dst, srcSize = srcBytes, dstSize = dstBytes] {
						return makeBody<LambdaBody>(
							[=](ref<PassContext> c_) {
								const auto pipeline = c_.pipeline();
								if (pipeline == nullptr) {
									return;
								}

								auto& cmd = c_.commands();
								cmd.bindPipeline(pipeline);
								cmd.bindBuffer(StringView { "src" }, src, 0uLL, srcSize);
								cmd.bindBuffer(StringView { "dst" }, dst, 0uLL, dstSize);
								cmd.dispatch(1uL, 1uL, 1uL);
							}
						);
					}
				)
					.effect(effect)
					.kind(PassKind::eCompute)
					.reads(src, Access::eStorageRead)
					.writes(dst, Access::eStorageWrite);
				builder_.slot(slot("lighting")).contributes(dst);
				static_cast<void>(builder_.readback(dst));
			}
		};

		/** The subgroup tests need these features and one group of 256, Vulkan only guarantees 128. */
		[[nodiscard]] bool runsSubgroupTests(
			ref<const graphics::SubgroupSupport> support_,
			ref<const vk::PhysicalDeviceLimits> limits_
		) noexcept {
			return support_.arithmetic && support_.ballot && support_.maximalReconvergence &&
				limits_.maxComputeWorkGroupInvocations >= 256uL && limits_.maxComputeWorkGroupSize[0] >= 256uL;
		}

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
				static_cast<void>(builder_.readback(marks));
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
				auto last = ResourceHandle {};
				builder_.repeat(
					4,
					[&](ref<GroupBuilder> group_, const u32 i_) {
						const auto pp = group_.pingPong("chain", BufferDesc { .size = size });
						if (i_ == 0u) {
							// Imports are not reachable through `PassContext::buffer`, so the seed is a compute copy bound by name.
							group_.pass(
								"seed", [=] {
									return makeBody<LambdaBody>(
										[=](ref<PassContext> c_) {
											const auto pipeline = c_.pipeline();
											if (pipeline == nullptr) {
												return;
											}

											auto& cmd = c_.commands();
											cmd.bindPipeline(pipeline);
											cmd.bindBuffer(StringView { "prev" }, seed, 0uLL, chainBytes);
											cmd.bindBuffer(StringView { "next" }, pp.read, 0uLL, chainBytes);
											cmd.dispatch(chainWords / 64uL, 1uL, 1uL);
										}
									);
								}
							)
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
				static_cast<void>(builder_.readback(last));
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

		/** Dispatches `source_` once over `src[i] = i * 7 + 1` and a sentinel-filled `dst`; null after a failure. */
		uptr<ReadbackData> runSubgroupBlock(const StringView name_, const StringView source_, const u32 dstWords_) {
			constexpr u64 srcBytes = invocations * 4uLL;
			const auto dstBytes = static_cast<u64>(dstWords_) * 4uLL;

			const auto effect = makeComputeEffect(name_, source_);
			if (effect == nullptr || not registry.add(make_uptr<SubgroupBlock>(effect, srcBytes, dstBytes)).has_value()) {
				ADD_FAILURE() << "no effect or no block for the source";
				return {};
			}

			constexpr auto usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
			auto& src = hostBuffer(srcBytes, usage);
			auto& dst = hostBuffer(dstBytes, usage | VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
			for (u32 i = 0; i < invocations; ++i) {
				src.words()[i] = i * 7uL + 1uL;
			}
			std::ranges::fill(dst.words(), sentinel);

			ImportMap imports {};
			const auto import = [&](const StringView id_, ref<HostBuffer> buffer_, const u64 bytes_) {
				const auto resource = DeviceResource {
					.image = vk::Image {}, .buffer = vk::Buffer { buffer_.buffer.buffer }, .size = bytes_
				};
				imports.emplace(id_, ImportedResource { resource, 1uLL });
			};
			import("src", src, srcBytes);
			import("dst", dst, dstBytes);

			return probeReadback(makeRenderer(), "dst", imports, 1uL);
		}
	};

	TEST_F(ComputeKindGpu, SmokeMatchesCpu) {
		const auto effect = makeComputeEffect("smoke", smokeComputeSource);
		ASSERT_NE(effect, nullptr);
		ASSERT_TRUE(registry.add(make_uptr<ComputeSmokeBlock>(effect)).has_value());

		constexpr auto usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
		auto& src = hostBuffer(static_cast<u64>(count) * 4uLL, usage);
		auto& dst = hostBuffer(static_cast<u64>(count + 1uL) * 4uLL, usage | VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
		for (u32 i = 0; i < count; ++i) {
			src.words()[i] = i * 7uL + 1uL;
		}

		ImportMap imports {};
		imports.emplace("src", ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { src.buffer.buffer }, .size = static_cast<u64>(count) * 4uLL }, 1uLL });
		imports.emplace("dst", ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { dst.buffer.buffer }, .size = static_cast<u64>(count + 1uL) * 4uLL }, 1uLL });

		auto& renderer = makeRenderer();
		const auto check = [&] {
			const auto out = probeReadback(renderer, "dst", imports, 1uL);
			ASSERT_NE(out, nullptr);
			ASSERT_EQ(out->data.size(), count + 1uL);
			for (u32 i = 0; i < count; ++i) {
				ASSERT_EQ(out->data[i], (i * 7uL + 1uL) * 3uL + i) << "element " << i;
			}

			ASSERT_EQ(out->data[count], sentinel);
		};

		std::ranges::fill(dst.words(), sentinel);
		ASSERT_NO_FATAL_FAILURE(check());
		const auto compiles = cache->counters().fullCompiles;
		const auto creates = cache->counters().driverCreates;
		EXPECT_GE(creates, 1uL);

		std::ranges::fill(dst.words(), sentinel);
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

		auto& marks = hostBuffer(
			32uLL,
			VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT
		);
		std::ranges::fill(marks.words(), 0uL);

		ImportMap imports {};
		imports.emplace("marks", ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { marks.buffer.buffer }, .size = 32uLL }, 1uLL });

		auto& renderer = makeRenderer();
		const auto out = probeReadback(renderer, "marks", imports, 1uL);
		ASSERT_NE(out, nullptr);
		ASSERT_EQ(out->data.size(), 8uz);
		const std::array<u32, 8> expected { 1uL, 2uL, 3uL, 0uL, 0uL, 0uL, 0uL, 0uL };
		for (u32 i = 0; i < 8uL; ++i) {
			EXPECT_EQ(out->data[i], expected[i]) << "word " << i;
		}

		EXPECT_TRUE(validation().messages().empty());
	}

	TEST_F(ComputeKindGpu, FourRoundChainMultipliesBySixteen) {
		const auto effect = makeComputeEffect("double", doubleSource);
		const auto copier = makeComputeEffect("copy", copySource);
		ASSERT_NE(effect, nullptr);
		ASSERT_NE(copier, nullptr);
		ASSERT_TRUE(registry.add(make_uptr<PingPongChainBlock>(effect, copier)).has_value());

		auto& seed = hostBuffer(chainBytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT);
		for (u32 i = 0; i < chainWords; ++i) {
			seed.words()[i] = i + 1uL;
		}

		ImportMap imports {};
		imports.emplace("seed", ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { seed.buffer.buffer }, .size = chainBytes }, 1uLL });

		auto& renderer = makeRenderer();
		// the last round of four writes the second buffer of the pair
		const auto out = probeReadback(renderer, "chain#b", imports, 1uL);
		ASSERT_NE(out, nullptr);
		ASSERT_EQ(out->data.size(), chainWords);
		for (u32 i = 0; i < chainWords; ++i) {
			ASSERT_EQ(out->data[i], (i + 1uL) * 16uL) << "element " << i;
		}

		EXPECT_TRUE(validation().messages().empty());
	}

	TEST_F(ComputeKindGpu, SubgroupBranchKeepsItsInvocations) {
		if (not runsSubgroupTests(device()->subgroupSupport(), device()->limits())) {
			GTEST_SKIP() << "the GPU lacks subgroup arithmetic, ballot, maximal reconvergence or groups of 256";
		}

		const auto out = runSubgroupBlock("subgroup-branch", subgroupBranchSource, invocations * 4uL);
		ASSERT_NE(out, nullptr);
		ASSERT_EQ(out->data.size(), invocations * 4uz);

		// which invocations share a subgroup is up to the GPU, so the expected counts come from the ids it wrote
		auto splitBranch = false;
		for (u32 i = 0; i < invocations; ++i) {
			auto sameBranch = 0uL;
			auto whole = 0uL;
			for (u32 other = 0; other < invocations; ++other) {
				if (out->data[other * 4uL] != out->data[i * 4uL]) {
					continue;
				}

				++whole;
				sameBranch += (other & 1uL) == (i & 1uL) ? 1uL : 0uL;
			}

			splitBranch |= sameBranch != whole;
			EXPECT_EQ(out->data[i * 4uL + 1uL], sameBranch) << "invocation " << i;
			EXPECT_EQ(out->data[i * 4uL + 2uL], whole) << "invocation " << i;
			EXPECT_EQ(out->data[i * 4uL + 3uL], i * 7uL + 1uL) << "invocation " << i;
		}

		EXPECT_TRUE(validation().messages().empty());
		if (not splitBranch) {
			GTEST_SKIP() << "no subgroup holds both branches, so the counts prove nothing about reconvergence";
		}
	}

	TEST_F(ComputeKindGpu, SubgroupPrefixSumMatchesCpu) {
		if (not runsSubgroupTests(device()->subgroupSupport(), device()->limits())) {
			GTEST_SKIP() << "the GPU lacks subgroup arithmetic, ballot, maximal reconvergence or groups of 256";
		}

		const auto out = runSubgroupBlock("subgroup-prefix-sum", subgroupPrefixSumSource, invocations + 1uL);
		ASSERT_NE(out, nullptr);
		ASSERT_EQ(out->data.size(), invocations + 1uz);

		auto sum = 0uL;
		for (u32 i = 0; i < invocations; ++i) {
			sum += i * 7uL + 1uL;
			EXPECT_EQ(out->data[i], sum) << "element " << i;
		}

		EXPECT_EQ(out->data[invocations], sentinel);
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
		auto& dst = hostBuffer(static_cast<u64>(count + 1uL) * 4uLL, usage | VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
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
