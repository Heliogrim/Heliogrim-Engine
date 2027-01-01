#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>
#include <Engine.Graphics.Render.Passes/ShaderStage.hpp>

#include "CullGpu.hpp"
#include "HostBuffer.hpp"
#include "TableSubmission.hpp"

import Engine.Accel.Compile;
import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Accel.Pipeline;
import Engine.Accel.Storage;
import Engine.Async;
import Engine.Common;
import Engine.Driver.Vulkan;
import Engine.Graphics;
import Engine.Graphics.Render.Command;
import Engine.Graphics.Render.Passes;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import Engine.Graphics.RenderGraph.Renderer;
import Engine.Graphics.Scene.Gpu;
import Engine.Scheduler;
import std;

using namespace hg;
using namespace hg::engine;
using namespace hg::engine::accel;
using namespace hg::engine::graphics;
using namespace hg::engine::graphics::scene;
using namespace hg::engine::render::graph;
using namespace hg::test::gpu;

namespace {
	// follows the consumer contract of the leaf list
	constexpr auto consumerSource = R"ASL(
@input (mode = bind, id = "args", class = storage, access = read) block args { u32[] values; };
@input (mode = bind, id = "leaves", class = storage, access = read) block leaves { u32[] values; };
@input (mode = bind, id = "marks", class = storage, access = read_write) block marks { u32[] values; };
@input (mode = bind, id = "limit", class = push) block params { u32 capacity; u32 markCount; };
@compute (local_size = [1, 1, 1])
fn main() {
	let n = min(args.values[0], params.capacity);
	let i = workgroup_id.y * 65535u + workgroup_id.x;
	// the slot past the last mark counts the leaves outside the range
	if (i < n) { atomic_add(marks.values[min(leaves.values[i * 2u] & 2147483647u, params.markCount)], 1u); }
}
)ASL"_asl;

	/** Indices of the host buffers of one batch. */
	struct Readback {
		std::size_t args = 0uz;
		std::size_t leaves = 0uz;
		std::size_t marks = 0uz;
		std::size_t pairs = 0uz;
		std::size_t cursors = 0uz;
		std::size_t slotCounts = 0uz;
		std::size_t records = 0uz;
		std::size_t commands = 0uz;
		std::size_t drawCounts = 0uz;
		std::size_t phases = 0uz;
		std::size_t secondSlotCounts = 0uz;
		std::size_t secondCommands = 0uz;
		std::size_t secondDrawCounts = 0uz;
		std::size_t counters = 0uz;
	};

	// One thread appends like `cull::instances`, then leaves stale pairs behind the end. Their ranks lie behind all
	// records of the phase.
	constexpr auto appendSource = R"ASL(
@input (mode = bind, id = "appendCursors", class = storage, access = read_write) block cursors { u32[] values; };
@input (mode = bind, id = "appendCounts", class = storage, access = read_write) block slotCounts { u32[] values; };
@input (mode = bind, id = "appendPairs", class = storage, access = read_write) block pairs { u32[] values; };
@input (mode = bind, id = "appendSource", class = storage, access = read) block source { u32[] values; };
@input (mode = bind, id = "appendParams", class = push) block params {
	u32 view; u32 first; u32 capacity; u32 countFirst; u32 slotFirst; u32 count; u32 stale; u32 staleInstance;
};
@compute (local_size = [1, 1, 1])
fn main() {
	for (let i = 0u; i < params.count; ++i) {
		let p = atomic_add(cursors.values[params.view * 8u], 1u);
		if (p < params.capacity) {
			let slot = source.values[i * 4u + 2u];
			let at = (params.first + p) * 4u;
			pairs.values[at] = source.values[i * 4u];
			pairs.values[at + 1u] = source.values[i * 4u + 1u];
			pairs.values[at + 2u] = slot;
			pairs.values[at + 3u] = atomic_add(slotCounts.values[params.countFirst + slot - params.slotFirst], 1u);
		}
	}

	let end = atomic_add(cursors.values[params.view * 8u], 0u);
	for (let k = 0u; k < params.stale; ++k) {
		if (end + k < params.capacity) {
			let at = (params.first + end + k) * 4u;
			pairs.values[at] = params.staleInstance;
			pairs.values[at + 1u] = 4294967295u;
			pairs.values[at + 2u] = source.values[2u];
			pairs.values[at + 3u] = params.count + k;
		}
	}
}
)ASL"_asl;

	struct Copy {
		ResourceHandle from {};
		ResourceHandle to {};
		u64 bytes = 0uLL;
	};
}

namespace hg::test::gpu {
	ViewRecord makeView(const u32 index_) {
		constexpr auto diagonal = static_cast<f32>(1. / std::numbers::sqrt2);
		constexpr auto inf = std::numeric_limits<f32>::infinity();

		auto view = ViewRecord {};
		view.current.cameraOffset = math::fvec3 {
			static_cast<f32>(eye[0]), static_cast<f32>(eye[1]), static_cast<f32>(eye[2])
		};

		view.sphere = math::fvec4 { 0.F, 0.F, 0.F, inf };
		view.distanceOrigin = math::fvec3 { 0.F, 0.F, 0.F };
		view.cullDistanceScale = 1.F;
		view.flags = static_cast<u32>(ViewKind::ePrimary);

		if (index_ == 0u) {
			view.frustum = {
				math::fvec4 { diagonal, 0.F, -diagonal, 0.F },
				math::fvec4 { -diagonal, 0.F, -diagonal, 0.F },
				math::fvec4 { 0.F, diagonal, -diagonal, 0.F },
				math::fvec4 { 0.F, -diagonal, -diagonal, 0.F },
				math::fvec4 { 0.F, 0.F, -1.F, -1.F },
				math::fvec4 { 0.F, 0.F, 1.F, 1000.F }
			};

		} else if (index_ < 5u) {
			constexpr auto sizes = std::array { 10.F, 30.F, 100.F, 300.F };
			const auto size = sizes[index_ - 1u];
			view.flags = static_cast<u32>(ViewKind::eShadow);
			view.cullDistanceScale = index_ == 4u ? 2.F : 1.F;
			view.frustum = {
				math::fvec4 { 1.F, 0.F, 0.F, size },
				math::fvec4 { -1.F, 0.F, 0.F, size },
				math::fvec4 { 0.F, 1.F, 0.F, size },
				math::fvec4 { 0.F, -1.F, 0.F, size },
				math::fvec4 { 0.F, 0.F, -1.F, 0.F },
				math::fvec4 { 0.F, 0.F, 1.F, 2.F * size }
			};

		} else {
			view.sphere.w = 50.F;
			view.frustum.fill(math::fvec4 { 0.F, 0.F, 0.F, 1.0e6F });
		}

		return view;
	}

	void expectFitsTables(
		ref<const CullInputs> inputs_,
		const std::span<const InstanceBlock> blocks_,
		const ptr<const CullScene> scene_
	) {
		EXPECT_EQ(inputs_.ranges.size(), inputs_.views.size()) << "view ranges";
		for (const auto& range : inputs_.ranges) {
			EXPECT_LE(u64 { range.first } + range.capacity, u64 { inputs_.pairCapacity })
				<< "view ranges, range at " << range.first;
			EXPECT_LE(u64 { range.countFirst } + range.slotCount, u64 { inputs_.slotCountCapacity })
				<< "view ranges, slot counts at " << range.countFirst;
		}

		for (const auto root : inputs_.roots) {
			if ((root & escapedNodeBit) != 0u) {
				EXPECT_LT(root & ~escapedNodeBit, inputs_.escaped.size()) << "roots, escaped node";

			} else {
				EXPECT_LT(root, blocks_.size()) << "roots, instance block";
			}
		}

		if (scene_ == nullptr) {
			return;
		}

		const auto slots = scene_->refs.size();
		EXPECT_EQ(scene_->transforms.size(), slots) << "instance transforms";
		EXPECT_LE(inputs_.instanceCount, slots) << "instance refs";
		EXPECT_GE(scene_->geometries.size(), inputs_.geometryCount) << "geometry entries";
		EXPECT_GE(scene_->geometryClasses.size() * 4uz, inputs_.geometryCount) << "geometry classes";
		for (const auto& geometry : scene_->geometries) {
			EXPECT_LE(u64 { geometry.payload[0] } + geometry.sectionCount, scene_->sections.size()) << "geometry sections";
		}

		for (const auto& slot : scene_->drawSlots) {
			EXPECT_TRUE(slot.section == u32_max || slot.section < scene_->sections.size()) << "draw slots";
		}

		for (const auto& range : inputs_.ranges) {
			EXPECT_LE(u64 { range.slotFirst } + range.slotCount, scene_->drawSlots.size()) << "draw slots";
			EXPECT_LE(u64 { range.drawBinFirst } + range.drawBinCount, inputs_.drawBins.size()) << "draw bins";
			auto next = range.slotFirst;
			for (auto i = 0u; i < range.drawBinCount; ++i) {
				const auto& bin = inputs_.drawBins[range.drawBinFirst + i];
				EXPECT_EQ(bin.first, next) << "draw bins, bin " << i;
				EXPECT_GT(bin.capacity, 0u) << "draw bins, bin " << i;
				next += bin.capacity;
			}

			EXPECT_EQ(next, range.slotFirst + range.slotCount) << "draw bins";
			EXPECT_LE(range.indexCapacity, scene_->slotIndex.size()) << "slot index";
			EXPECT_LE(range.binCount, scene_->slotBins.size()) << "slot bins";
			for (const auto& entry : scene_->slotIndex) {
				const auto shadow = (entry.bin & shadowSlotBit) != 0u;
				const auto view = inputs_.views[static_cast<size_t>(&range - inputs_.ranges.data())].flags & 15u;
				if (entry.next != 0u && shadow == (view == static_cast<u32>(ViewKind::eShadow))) {
					EXPECT_GE(entry.next - 1u, range.slotFirst) << "slot index, slot of another view kind";
					EXPECT_LT(entry.next - 1u, range.slotFirst + range.slotCount) << "slot index, slot of another view kind";
				}
			}
		}

		const auto classified = std::min<u64>(inputs_.geometryCount, scene_->geometryClasses.size() * 4uz);
		for (auto g = 0uz; g < classified; ++g) {
			const auto value = (scene_->geometryClasses[g / 4uz] >> (8uz * (g % 4uz))) & 0xFFu;
			EXPECT_LT(value, scene_->classes.size()) << "cull classes, geometry " << g;
		}

		const auto expectBlock = [&](ref<const InstanceBlock> block_) {
			const auto indirect = (block_.flags & static_cast<u32>(BlockFlag::eIndirect)) != 0u;
			const auto count = block_.count & 511u;
			EXPECT_LE(count, 256u) << "instance blocks, block at " << block_.first;
			EXPECT_LE(u64 { block_.first } + count, u64 { indirect ? scene_->escapedSlots.size() : slots })
				<< (indirect ? "escaped instances" : "instance blocks") << ", block at " << block_.first;
		};

		std::ranges::for_each(blocks_, expectBlock);
		std::ranges::for_each(inputs_.escaped, expectBlock);
		for (const auto slot : scene_->escapedSlots) {
			EXPECT_LT(slot, slots) << "escaped instances, slot values";
		}
	}

	void runCullGraph(
		ref<const sptr<Device>> device_,
		ref<engine::Scheduler> scheduler_,
		ref<const CullFiber> fiber_,
		CullGraph graph_,
		ref<const CullInputs> inputs_,
		ref<const CullBodyFn> body_
	) {
		auto backend = VkPipelineBackend {};
		auto artifacts = ArtifactStore {};
		auto cache = make_uptr<PipelineCache>(scheduler_, backend, artifacts);

		auto graph = ExpandedGraph {};
		graph.declaration = std::move(graph_.declaration);
		auto source = CachedPipelineSource { *cache };
		for (const auto& diagnostic : bind(graph, source)) {
			ADD_FAILURE() << diagnostic.message();
		}

		const auto compiled = compile(std::move(graph.declaration));
		auto blockSource = DeviceBlockSource { device_ };
		auto pool = ResourcePool { blockSource };
		auto state = FrameState {
			device_,
			pool,
			compiled,
			[&inputs_](const StringView name_) {
				return std::max(instanceCullCount(inputs_, name_), drawGenerationCount(inputs_, name_));
			},
			TargetExtent { math::uivec3 { 256, 256, 1 } }
		};

		state.activate();

		const auto& declaration = compiled->graph().declaration;
		auto erased = Vector<ErasedBody> {};
		auto bodies = Vector<ptr<PassBody>> {};
		auto pipelines = Vector<nmpt<const AccelerationPipeline>> {};
		for (auto at = 0uz; at < compiled->passes().size(); ++at) {
			const auto& pass = declaration.passes[compiled->passes()[at].index];
			erased.push_back(pass.body());
			auto body = static_cast<ptr<PassBody>>(erased.back().get());
			if (graph_.wrap) {
				body = graph_.wrap(StringView { pass.name }, body, erased);
			}

			bodies.push_back(body);
			pipelines.emplace_back(nullptr);
			if (pass.effect == nullptr) {
				continue;
			}

			auto desc = PassPipelineDesc {
				pass.effect,
				Specialisation { .features = compiled->graph().features },
				compiled->passStates()[at]
			};

			desc.kind = pipelineKindOf(*pass.effect).value();
			pipelines[at] = hg::await(cache->await(cache->request(desc, Urgency::eVisible))).value();
			EXPECT_NE(pipelines[at], nullptr);
		}

		const auto resolve = Executor::ResolveFn {
			[&](const ResourceHandle handle_) -> Opt<DeviceResource> {
				const auto found = std::ranges::find(
					graph_.imports,
					handle_,
					&std::pair<ResourceHandle, DeviceResource>::first
				);

				if (found != graph_.imports.end()) {
					return SomeVal<DeviceResource>(DeviceResource { found->second });
				}

				return None;
			}
		};

		auto pools = CommandPools { device_ };
		auto executor = Executor {
			device_,
			scheduler_,
			pools,
			nullptr,
			make_uptr<::hg::driver::vk::VkRCmdTranslator>()
		};

		auto timeline = ::hg::driver::vk::VkTimeline { device_->vkDevice() };

		auto serial = 0uLL;
		const auto submit = CullSubmit {
			[&] {
				auto reached = std::atomic<bool> { false };
				const auto finished = fiber_.run(
					[&] {
						try {
							const auto value = executor.execute(
								*compiled, state, 0uL, {}, bodies, timeline, serial, {}, resolve, {}, {}, pipelines
							);
							timeline.waitable(value)->wait();
							// a lost device releases the wait too
							reached = timeline.completed() >= value;
						} catch (const std::exception& error_) {
							ADD_FAILURE() << error_.what();
						}
					}
				);

				// the run ends here: nothing may be submitted after a hang or a lost device
				if (not finished || not reached) {
					ADD_FAILURE() << "instance cull: the GPU hung or the device was lost";
					std::abort();
				}

				++serial;
				fiber_.wait([&] { executor.retire(0uL, timeline); });
			}
		};

		// bind diagnostics, a missing pipeline or tables that do not fit must not reach the GPU
		if (not ::testing::Test::HasFailure()) {
			body_(submit);
		}

		timeline.shutdown();
		cache.reset();
		backend.release();
	}

	CullOutputs declareAppendSecond(
		ref<BlockBuilder> builder_,
		const ResourceHandle source_,
		ref<const CullOutputs> outputs_,
		ref<const CullInputs> inputs_,
		const u32 view_,
		const u32 count_,
		const u32 stale_
	) {
		auto second = outputs_;
		const auto countBytes = u64 { inputs_.slotCountCapacity } * sizeof(u32);
		second.slotCounts = builder_.resource("secondSlotCounts", bufferDesc(countBytes), Lifetime::eTransient);

		auto clear = builder_.pass(
			"cullClearSecond",
			[counts = second.slotCounts, countBytes] {
				return makeBody<LambdaBody>(
					[=](ref<PassContext> context_) { context_.commands().fillBuffer(counts, 0uLL, countBytes); }
				);
			}
		);
		clear.kind(PassKind::eTransfer);
		clear.writes(second.slotCounts, Access::eTransferDst);

		const auto& range = inputs_.ranges[view_];
		const auto push = std::array {
			view_, range.first, range.capacity, range.countFirst, range.slotFirst, count_, stale_, staleInstance
		};
		auto append = builder_.pass(
			"cullAppendSecond",
			[push] {
				return makeBody<LambdaBody>(
					[push](ref<PassContext> context_) {
						const auto pipeline = context_.pipeline();
						if (pipeline == nullptr) {
							return;
						}

						context_.commands().bindPipeline(pipeline);
						context_.commands().pushConstants(0u, std::as_bytes(std::span { push }));
						context_.commands().dispatch(1u, 1u, 1u);
					}
				);
			}
		);
		append.effect(makeComputeEffect("cullAppend", { appendSource })).kind(PassKind::eCompute);
		append.reads(source_, Access::eStorageRead).bind("appendSource", source_);
		append.writes(outputs_.cursors, Access::eAtomic);
		append.bind("appendCursors", outputs_.cursors);
		append.writes(second.slotCounts, Access::eAtomic);
		append.bind("appendCounts", second.slotCounts);
		append.writes(outputs_.pairs[0], Access::eAtomic);
		append.bind("appendPairs", outputs_.pairs[0]);
		return second;
	}

	Vector<BatchResult> CullGpu::cull(
		ref<const CullInputs> inputs_,
		const std::span<const InstanceBlock> blocks_,
		const u32 markCount_,
		const ptr<const CullScene> scene_,
		const CullChecks checks_,
		ref<const DrawTest> test_
	) {
		const auto batchCount = static_cast<u32>(inputs_.batches.size());
		const auto rootCount = static_cast<u32>(inputs_.roots.size());
		const auto capacity = std::min(rootCount, inputs_.leafLimit);

		const auto nodesEffect = makeCullNodesEffect();
		const auto consumerEffect = makeComputeEffect("cullConsumer", { consumerSource });
		const auto instancesEffect = scene_ != nullptr ?
			makeCullInstancesEffect(checks_, test_.removed) :
			decltype(makeCullInstancesEffect()) {};

		expectFitsTables(inputs_, blocks_, scene_);

		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		auto hosts = Vector<uptr<HostBuffer>> {};
		auto handles = Vector<std::pair<ResourceHandle, DeviceResource>> {};

		const auto import = [&](const StringView name_, const u64 bytes_, const Access access_) {
			const auto bytes = std::max(bytes_, u64 { 48 });
			hosts.push_back(
				make_uptr<HostBuffer>(
					device(),
					bytes,
					VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT
				)
			);
			std::ranges::fill(hosts.back()->words(), 0u);

			const auto handle = builder.import(
				name_,
				bufferDesc(bytes),
				RestingState { vk::ImageLayout::eUndefined, access_ }
			);

			handles.emplace_back(
				std::piecewise_construct,
				std::forward_as_tuple(handle),
				std::forward_as_tuple(vk::Image {}, vk::Buffer { hosts.back()->buffer.buffer }, nullptr, bytes)
			);

			return handle;
		};

		const auto table = [&](const StringView name_, const std::span<const std::byte> data_) {
			const auto handle = import(name_, data_.size(), Access::eStorageRead);
			if (not data_.empty()) {
				std::ranges::copy(data_, std::as_writable_bytes(hosts.back()->words()).begin());
			}

			return handle;
		};

		// without a scene the other tables are empty and the instance pass records nothing
		const auto empty = CullScene {};
		const auto& scene = scene_ != nullptr ? *scene_ : empty;
		const auto tables = CullSceneTables {
			.blocks = table("sceneInstanceBlocks", std::as_bytes(blocks_)),
			.transforms = table("sceneInstanceTransform", std::as_bytes(std::span { scene.transforms })),
			.refs = table("sceneInstanceRefs", std::as_bytes(std::span { scene.refs })),
			.escapedInstances = table("sceneEscapedInstances", std::as_bytes(std::span { scene.escapedSlots })),
			.geometryEntries = table("geometryEntries", std::as_bytes(std::span { scene.geometries })),
			.geometrySections = table("geometrySections", std::as_bytes(std::span { scene.sections })),
			.geometryClasses = table("geometryCullClasses", std::as_bytes(std::span { scene.geometryClasses })),
			.cullClasses = table("sceneCullClasses", std::as_bytes(std::span { scene.classes })),
			.slotIndex = table("sceneSlotIndex", std::as_bytes(std::span { scene.slotIndex })),
			.slotBins = table("sceneSlotBins", std::as_bytes(std::span { scene.slotBins }))
		};

		const auto outputs = declareInstanceCull(
			builder, batchCount, tables, nodesEffect, instancesEffect, &inputs_, checks_
		);
		if (scene_ != nullptr) {
			const auto drawTables = DrawTables {
				.drawSlots = table("sceneDrawSlots", std::as_bytes(std::span { scene.drawSlots })),
				.geometrySections = tables.geometrySections
			};
			const auto effects = makeDrawEffects();
			const auto twoPhases = not test_.second.empty();
			const auto buffers = declareDrawBuffers(builder, batchCount, twoPhases ? 2u : 1u, &inputs_);

			if (twoPhases) {
				const auto records = buffers.records[0];
				const auto recordBytes = u64 { inputs_.pairCapacity } * sizeof(DrawRecord);
				auto clear = builder.pass(
					"cullClearSecondRecords",
					[records, recordBytes] {
						return makeBody<LambdaBody>(
							[=](ref<PassContext> context_) {
								context_.commands().fillBuffer(records, 0uLL, recordBytes);
							}
						);
					}
				);
				clear.kind(PassKind::eTransfer);
				clear.writes(records, Access::eTransferDst);
			}

			for (auto b = 0u; b < batchCount; ++b) {
				declareDrawGeneration(builder, b, 0u, outputs, drawTables, buffers, effects, &inputs_);
			}

			if (twoPhases && test_.resetCursors) {
				const auto bytes = inputs_.views.size() * sizeof(DrawCursor);
				auto reset = builder.pass(
					"cullResetCursors",
					[cursors = outputs.cursors, bytes] {
						return makeBody<LambdaBody>(
							[=](ref<PassContext> context_) { context_.commands().fillBuffer(cursors, 0uLL, bytes); }
						);
					}
				);
				reset.kind(PassKind::eTransfer);
				reset.writes(outputs.cursors, Access::eTransferDst);
			}

			if (twoPhases) {
				const auto source = table("secondPairs", std::as_bytes(std::span { test_.second }));
				const auto count = static_cast<u32>(test_.second.size());
				const auto second = declareAppendSecond(
					builder, source, outputs, inputs_, test_.view, count, stalePairs
				);

				// Only here: in phase 0 the pairs behind the end were never written.
				const auto unguarded = makeDrawEffects(test_.removed);
				for (auto b = 0u; b < batchCount; ++b) {
					declareDrawGeneration(builder, b, 1u, second, drawTables, buffers, unguarded, &inputs_);
				}
			}
		}

		const auto find = [&](const StringView name_) {
			const auto found = std::ranges::find(decl.resources, name_, &DeclaredResource::name);
			return ResourceHandle { static_cast<u32>(found - decl.resources.begin()) };
		};

		const auto pairBytes = u64 { inputs_.pairCapacity } * sizeof(DrawPair);
		const auto cursorBytes = u64 { inputs_.views.size() } * sizeof(DrawCursor);
		const auto slotCountBytes = u64 { inputs_.slotCountCapacity } * sizeof(u32);
		const auto counterBytes = u64 { inputs_.views.size() } * sizeof(CullCounters);
		auto readbacks = Vector<Readback> {};

		for (auto b = 0u; b < batchCount; ++b) {
			const auto args = find(std::format("{}{}", cullArgs, b));
			const auto leaves = find(std::format("{}{}", cullLeaves, b));

			// the indirect dispatch reads `args`, its shader reads this copy
			const auto argsCopy = builder.resource(
				std::format("argsCopy{}", b),
				bufferDesc(sizeof(CullArgs)),
				Lifetime::eTransient
			);

			auto readback = Readback {};
			readback.args = hosts.size();
			const auto argsHost = import(std::format("argsHost{}", b), sizeof(CullArgs), Access::eHostRead);

			readback.leaves = hosts.size();
			const auto leavesHost = import(
				std::format("leavesHost{}", b),
				u64 { rootCount } * sizeof(CullLeaf),
				Access::eHostRead
			);

			readback.marks = hosts.size();
			const auto marks = import(std::format("marks{}", b), (u64 { markCount_ } + 1u) * sizeof(u32), Access::eHostRead);

			auto copy = builder.pass(
				"cullCopy",
				[=] {
					return makeBody<LambdaBody>(
						[=](ref<PassContext> context_) {
							context_.commands().copyBuffer(args, argsCopy, sizeof(CullArgs));
							context_.commands().copyBuffer(args, argsHost, sizeof(CullArgs));
							if (rootCount != 0u) {
								context_.commands().copyBuffer(leaves, leavesHost, u64 { rootCount } * sizeof(CullLeaf));
							}
						}
					);
				}
			);
			copy.kind(PassKind::eTransfer);
			copy.reads(args, Access::eTransferSrc).reads(leaves, Access::eTransferSrc);
			copy.writes(argsCopy, Access::eTransferDst);
			copy.writes(argsHost, Access::eTransferDst);
			copy.writes(leavesHost, Access::eTransferDst);

			if (scene_ != nullptr) {
				const auto pairs = find(std::format("{}{}", cullPairs, b));
				const auto cursors = find(cullDrawCursors);
				const auto slotCounts = find(cullSlotCounts);
				readback.pairs = hosts.size();
				const auto pairsHost = import(std::format("pairsHost{}", b), pairBytes, Access::eHostRead);
				readback.cursors = hosts.size();
				const auto cursorsHost = import(std::format("cursorsHost{}", b), cursorBytes, Access::eHostRead);
				readback.slotCounts = hosts.size();
				const auto slotCountsHost = import(std::format("slotCountsHost{}", b), slotCountBytes, Access::eHostRead);

				auto fetch = builder.pass(
					"cullFetch",
					[=] {
						return makeBody<LambdaBody>(
							[=](ref<PassContext> context_) {
								context_.commands().copyBuffer(pairs, pairsHost, pairBytes);
								context_.commands().copyBuffer(cursors, cursorsHost, cursorBytes);
								if (slotCountBytes != 0uLL) {
									context_.commands().copyBuffer(slotCounts, slotCountsHost, slotCountBytes);
								}
							}
						);
					}
				);
				fetch.kind(PassKind::eTransfer);
				fetch.reads(pairs, Access::eTransferSrc).reads(cursors, Access::eTransferSrc);
				fetch.reads(slotCounts, Access::eTransferSrc);
				fetch.writes(pairsHost, Access::eTransferDst);
				fetch.writes(cursorsHost, Access::eTransferDst);
				fetch.writes(slotCountsHost, Access::eTransferDst);
			}

			if (scene_ != nullptr) {
				auto copies = Vector<Copy> {};
				const auto fetched = [&](const StringView name_, const u64 bytes_) {
					const auto at = hosts.size();
					const auto host = import(std::format("{}Host{}", name_, b), bytes_, Access::eHostRead);
					copies.emplace_back(find(name_), host, bytes_);
					return at;
				};

				readback.records = fetched(
					std::format("{}{}", drawRecords, b),
					u64 { inputs_.pairCapacity } * sizeof(DrawRecord)
				);
				readback.commands = fetched(
					std::format("{}0", drawCommands),
					u64 { inputs_.slotCountCapacity } * sizeof(DrawCommand)
				);
				readback.drawCounts = fetched(
					std::format("{}0", drawCounts),
					u64 { inputs_.drawCountCapacity } * sizeof(u32)
				);
				readback.phases = fetched(drawPhases, inputs_.views.size() * sizeof(DrawPhaseEnds));
				if (not test_.second.empty()) {
					readback.secondSlotCounts = fetched("secondSlotCounts", slotCountBytes);
					readback.secondCommands = fetched(
						std::format("{}1", drawCommands),
						u64 { inputs_.slotCountCapacity } * sizeof(DrawCommand)
					);
					readback.secondDrawCounts = fetched(
						std::format("{}1", drawCounts),
						u64 { inputs_.drawCountCapacity } * sizeof(u32)
					);
				}

				auto fetch = builder.pass(
					"cullFetchDraws",
					[copies] {
						return makeBody<LambdaBody>(
							[copies](ref<PassContext> context_) {
								for (const auto& copy : copies) {
									if (copy.bytes != 0uLL) {
										context_.commands().copyBuffer(copy.from, copy.to, copy.bytes);
									}
								}
							}
						);
					}
				);
				fetch.kind(PassKind::eTransfer);
				for (const auto& copy : copies) {
					fetch.reads(copy.from, Access::eTransferSrc);
					fetch.writes(copy.to, Access::eTransferDst);
				}
			}

			if (scene_ != nullptr && checks_ == CullChecks::eCount) {
				const auto counters = find(cullCounters);
				readback.counters = hosts.size();
				const auto countersHost = import(std::format("countersHost{}", b), counterBytes, Access::eHostRead);

				auto fetch = builder.pass(
					"cullFetchCounters",
					[=] {
						return makeBody<LambdaBody>(
							[=](ref<PassContext> context_) {
								context_.commands().copyBuffer(counters, countersHost, counterBytes);
							}
						);
					}
				);
				fetch.kind(PassKind::eTransfer);
				fetch.reads(counters, Access::eTransferSrc);
				fetch.writes(countersHost, Access::eTransferDst);
			}

			readbacks.push_back(readback);

			auto consume = builder.pass(
				"cullConsume",
				[=] {
					return makeBody<LambdaBody>(
						[=](ref<PassContext> context_) {
							const auto pipeline = context_.pipeline();
							if (pipeline == nullptr) {
								return;
							}

							const auto buffer = context_.buffer(args);
							auto& commands = context_.commands();
							commands.bindPipeline(pipeline);
							const auto limit = std::array { capacity, markCount_ };
							commands.pushConstants(0u, std::as_bytes(std::span { limit }));
							commands.dispatchIndirect(
								IndirectBufferView::forDispatch(buffer.buffer, buffer.size, offsetof(CullArgs, groups))
							);
						}
					);
				}
			);
			consume.effect(consumerEffect).kind(PassKind::eCompute);
			consume.reads(args, Access::eIndirectRead);
			consume.reads(argsCopy, Access::eStorageRead).bind("args", argsCopy);
			consume.reads(leaves, Access::eStorageRead).bind("leaves", leaves);
			consume.writes(marks, Access::eAtomic);
			consume.bind("marks", marks);
		}

		runCull(
			CullGraph { .declaration = std::move(decl), .imports = std::move(handles) },
			inputs_,
			[](ref<const CullSubmit> submit_) { submit_(); }
		);
		EXPECT_TRUE(validation().messages().empty());

		auto results = Vector<BatchResult> {};
		for (auto b = 0uz; b < batchCount; ++b) {
			const auto& at = readbacks[b];
			auto result = BatchResult {};
			std::ranges::copy(
				hosts[at.args]->words().first(sizeof(CullArgs) / sizeof(u32)),
				reinterpret_cast<ptr<u32>>(&result.args)
			);

			result.leaves.resize(std::min(result.args.count, capacity));
			const auto listed = std::as_bytes(hosts[at.leaves]->words());
			const auto target = std::as_writable_bytes(std::span { result.leaves });
			std::ranges::copy(listed.first(target.size()), target.begin());

			const auto marks = hosts[at.marks]->words();
			result.marks.assign(marks.begin(), marks.begin() + markCount_);
			EXPECT_EQ(marks[markCount_], 0u) << "leaves outside the mark range, batch " << b;

			if (scene_ != nullptr) {
				result.pairs.resize(inputs_.pairCapacity);
				const auto pairs = std::as_writable_bytes(std::span { result.pairs });
				std::ranges::copy(std::as_bytes(hosts[at.pairs]->words()).first(pairs.size()), pairs.begin());

				const auto slotCounts = hosts[at.slotCounts]->words().first(inputs_.slotCountCapacity);
				result.slotCounts.assign(slotCounts.begin(), slotCounts.end());

				const auto take = [&hosts](auto& to_, const std::size_t host_, const std::size_t count_) {
					to_.resize(count_);
					const auto to = std::as_writable_bytes(std::span { to_ });
					std::ranges::copy(std::as_bytes(hosts[host_]->words()).first(to.size()), to.begin());
				};
				take(result.records, at.records, inputs_.pairCapacity);
				take(result.commands, at.commands, inputs_.slotCountCapacity);
				take(result.drawCounts, at.drawCounts, inputs_.drawCountCapacity);
				take(result.phases, at.phases, inputs_.views.size());
				if (not test_.second.empty()) {
					take(result.secondSlotCounts, at.secondSlotCounts, inputs_.slotCountCapacity);
					take(result.secondCommands, at.secondCommands, inputs_.slotCountCapacity);
					take(result.secondDrawCounts, at.secondDrawCounts, inputs_.drawCountCapacity);
				}

				const auto& batch = inputs_.batches[b];
				result.cursors.resize(batch.viewCount);
				const auto cursors = std::as_writable_bytes(std::span { result.cursors });
				const auto from = std::as_bytes(hosts[at.cursors]->words())
					.subspan(batch.firstView * sizeof(DrawCursor), cursors.size());
				std::ranges::copy(from, cursors.begin());
			}

			if (scene_ != nullptr && checks_ == CullChecks::eCount) {
				const auto& batch = inputs_.batches[b];
				result.counters.resize(batch.viewCount);
				const auto counters = std::as_writable_bytes(std::span { result.counters });
				const auto from = std::as_bytes(hosts[at.counters]->words())
					.subspan(batch.firstView * sizeof(CullCounters), counters.size());
				std::ranges::copy(from, counters.begin());
			}

			results.push_back(std::move(result));
		}

		return results;
	}
}
