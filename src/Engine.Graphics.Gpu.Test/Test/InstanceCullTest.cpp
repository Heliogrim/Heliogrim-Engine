#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/ComputeEffect.hpp"
#include "../Harness/ExecutorGpu.hpp"
#include "../Harness/HostBuffer.hpp"

import Engine.Accel.Compile;
import Engine.Accel.Effect;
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

namespace {
	// follows the consumer contract of the leaf list
	constexpr auto consumerSource = R"ASL(
@input (mode = bind, id = "args", class = storage, access = read) block args { u32[] values; };
@input (mode = bind, id = "leaves", class = storage, access = read) block leaves { u32[] values; };
@input (mode = bind, id = "marks", class = storage, access = read_write) block marks { u32[] values; };
@input (mode = bind, id = "limit", class = push) block params { u32 capacity; };
@compute (local_size = [1, 1, 1])
fn main() {
	let n = min(args.values[0], params.capacity);
	let i = workgroup_id.y * 65535u + workgroup_id.x;
	if (i < n) { atomic_add(marks.values[leaves.values[i * 2u] & 2147483647u], 1u); }
}
)ASL";

	struct BatchResult {
		CullArgs args {};
		Vector<CullLeaf> leaves {};
		Vector<u32> marks {};
	};

	struct Distance {
		f64 metres;
		u32 bits;
	};

	struct Node {
		std::array<f64, 3> centre {};
		std::array<f64, 3> extent { 2., 2., 2. };
		Distance camera { std::numeric_limits<f64>::infinity(), 0x7C00u };
		Distance shadow { std::numeric_limits<f64>::infinity(), 0x7C00u };
		u32 count = 1u;
		s32 cellX = 0;
		bool noCull = false;
		bool empty = false;
		bool escaped = false;
	};

	constexpr auto cellSize = 256.;
	constexpr auto eye = std::array { 3., -2., 5. };
	constexpr auto templateViews = 6u;

	[[nodiscard]] Vector<Node> makeNodes();

	[[nodiscard]] ViewRecord makeView(const u32 index_);

	[[nodiscard]] InstanceBlock makeBlock(ref<const Node> node_);

	/** Double precision reference; fails the test if a box is closer than 1 % to a border. */
	[[nodiscard]] bool referenceSees(ref<const Node> node_, ref<const ViewRecord> view_);
}

namespace hg::test::gpu {
	class CullGpu :
		public ExecutorGpu {
	protected:
		/** One frame of prepare, nodes, the indirect consumer and the readback. Aborts on a hang or a lost device. */
		[[nodiscard]] Vector<BatchResult> cull(
			ref<const CullInputs> inputs_,
			std::span<const InstanceBlock> blocks_,
			const u32 markCount_
		);

		void expectAllListed(const u32 rootCount_, const u32 leafLimit_);

		void expectMasks(const std::span<const CullBatch> batches_);
	};

	class InstanceCullArgs :
		public CullGpu {};

	class InstanceCullNodes :
		public CullGpu {};

	TEST_F(InstanceCullArgs, NoRoots) {
		expectAllListed(0u, std::numeric_limits<u32>::max());
	}

	TEST_F(InstanceCullArgs, OneRoot) {
		expectAllListed(1u, std::numeric_limits<u32>::max());
	}

	TEST_F(InstanceCullArgs, FullFirstRow) {
		expectAllListed(65535u, std::numeric_limits<u32>::max());
	}

	TEST_F(InstanceCullArgs, SecondRow) {
		expectAllListed(65536u, std::numeric_limits<u32>::max());
	}

	TEST_F(InstanceCullArgs, ManyRoots) {
		expectAllListed(70000u, std::numeric_limits<u32>::max());
	}

	TEST_F(InstanceCullArgs, DropsTheLeavesBeyondTheCapacity) {
		expectAllListed(70000u, 1000u);
	}

	TEST_F(InstanceCullNodes, MasksMatchTheReference) {
		const auto batches = std::array { CullBatch { .viewGroup = 0u, .firstView = 0u, .viewCount = templateViews } };
		expectMasks(batches);
	}

	TEST_F(InstanceCullNodes, MasksOfTwoBatchesMatchTheReference) {
		const auto batches = std::array {
			CullBatch { .viewGroup = 0u, .firstView = 0u, .viewCount = 32u },
			CullBatch { .viewGroup = 1u, .firstView = 32u, .viewCount = 8u }
		};

		expectMasks(batches);
	}

	void CullGpu::expectAllListed(const u32 rootCount_, const u32 leafLimit_) {
		auto inputs = CullInputs {};
		inputs.views.push_back(makeView(0u));
		inputs.ranges.resize(1uz);
		inputs.batches.emplace_back(0u, 0u, 1u);
		inputs.visibleCapacity = 1u;
		inputs.leafLimit = leafLimit_;

		auto blocks = Vector<InstanceBlock> {};
		for (auto i = 0u; i < rootCount_; ++i) {
			inputs.roots.push_back(i);
			blocks.push_back(makeBlock(Node { .noCull = true }));
		}

		const auto results = cull(inputs, blocks, rootCount_);
		ASSERT_EQ(results.size(), 1uz);
		const auto& [args, leaves, marks] = results[0];

		const auto listed = std::min(rootCount_, leafLimit_);
		EXPECT_EQ(args.count, rootCount_);
		EXPECT_EQ(args.dropped, rootCount_ - listed);
		EXPECT_EQ(args.groups[0], std::min(listed, 65535u));
		EXPECT_EQ(args.groups[1], (listed + 65534u) / 65535u);
		EXPECT_EQ(args.groups[2], 1u);

		ASSERT_EQ(leaves.size(), listed);
		auto seen = Vector<u32>(rootCount_, 0u);
		for (const auto& leaf : leaves) {
			ASSERT_LT(leaf.node, rootCount_);
			EXPECT_EQ(leaf.mask, 1u);
			++seen[leaf.node];
		}

		for (auto i = 0u; i < rootCount_; ++i) {
			ASSERT_LE(seen[i], 1u) << i;
			ASSERT_EQ(marks[i], seen[i]) << i;
		}
	}

	void CullGpu::expectMasks(const std::span<const CullBatch> batches_) {
		const auto nodes = makeNodes();
		auto inputs = CullInputs {};
		for (const auto& batch : batches_) {
			inputs.batches.push_back(batch);
			for (auto v = 0u; v < batch.viewCount; ++v) {
				inputs.views.push_back(makeView(static_cast<u32>(inputs.views.size()) % templateViews));
			}
		}

		inputs.ranges.resize(inputs.views.size());
		inputs.visibleCapacity = 1u;

		auto blocks = Vector<InstanceBlock> {};
		for (const auto& node : nodes) {
			if (node.escaped) {
				inputs.roots.push_back(escapedNodeBit | static_cast<u32>(inputs.escaped.size()));
				inputs.escaped.push_back(makeBlock(node));

			} else {
				inputs.roots.push_back(static_cast<u32>(blocks.size()));
				blocks.push_back(makeBlock(node));
			}
		}

		const auto results = cull(inputs, blocks, static_cast<u32>(nodes.size()));
		ASSERT_EQ(results.size(), batches_.size());
		for (auto b = 0uz; b < batches_.size(); ++b) {
			auto expected = Vector<std::pair<u32, u32>> {};
			for (auto i = 0uz; i < nodes.size(); ++i) {
				auto mask = 0u;
				for (auto v = 0u; v < batches_[b].viewCount && nodes[i].count != 0u; ++v) {
					if (referenceSees(nodes[i], inputs.views[batches_[b].firstView + v])) {
						mask |= 1u << v;
					}
				}

				if (mask != 0u) {
					expected.emplace_back(inputs.roots[i], mask);
				}
			}

			auto actual = Vector<std::pair<u32, u32>> {};
			for (const auto& leaf : results[b].leaves) {
				actual.emplace_back(leaf.node, leaf.mask);
			}

			std::ranges::sort(expected);
			std::ranges::sort(actual);
			EXPECT_EQ(results[b].args.count, expected.size()) << "batch " << b;
			EXPECT_EQ(results[b].args.dropped, 0u) << "batch " << b;
			EXPECT_EQ(actual, expected) << "batch " << b;
		}
	}

	Vector<BatchResult> CullGpu::cull(
		ref<const CullInputs> inputs_,
		std::span<const InstanceBlock> blocks_,
		const u32 markCount_
	) {
		const auto batchCount = static_cast<u32>(inputs_.batches.size());
		const auto rootCount = static_cast<u32>(inputs_.roots.size());
		const auto capacity = std::min(rootCount, inputs_.leafLimit);
		const auto nodesEffect = makeCullNodesEffect();
		const auto consumerEffect = makeComputeEffect("cullConsumer", consumerSource);

		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		auto hosts = Vector<uptr<HostBuffer>> {};
		auto handles = Vector<std::pair<ResourceHandle, u64>> {};

		const auto import = [&](StringView name_, const u64 bytes_, const Access access_) {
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
				BufferDesc { .size = SizeRule {
					.mode = SizeRule::Mode::eFixed, .bytes = bytes, .stride = 0u,
					.countName = {}, .capacity = 0u, .growth = 1.F
				} },
				RestingState { vk::ImageLayout::eUndefined, access_ }
			);
			handles.emplace_back(handle, bytes);
			return handle;
		};

		const auto blocks = import("sceneInstanceBlocks", blocks_.size_bytes(), Access::eStorageRead);
		if (not blocks_.empty()) {
			std::ranges::copy(std::as_bytes(blocks_), std::as_writable_bytes(hosts.back()->words()).begin());
		}

		// no instance effect: these tables are empty, so that pass records nothing here
		const auto tables = CullSceneTables {
			.blocks = blocks,
			.transforms = import("sceneInstanceTransform", 0uLL, Access::eStorageRead),
			.refs = import("sceneInstanceRefs", 0uLL, Access::eStorageRead),
			.escapedInstances = import("sceneEscapedInstances", 0uLL, Access::eStorageRead),
			.geometryEntries = import("geometryEntries", 0uLL, Access::eStorageRead),
			.geometryClasses = import("geometryCullClasses", 0uLL, Access::eStorageRead),
			.cullClasses = import("sceneCullClasses", 0uLL, Access::eStorageRead)
		};

		declareInstanceCull(builder, batchCount, tables, nodesEffect, nullptr, &inputs_);
		const auto firstReadback = hosts.size();

		const auto find = [&](StringView name_) {
			const auto found = std::ranges::find(decl.resources, name_, &DeclaredResource::name);
			return ResourceHandle { static_cast<u32>(found - decl.resources.begin()) };
		};

		for (auto b = 0u; b < batchCount; ++b) {
			const auto args = find(std::format("{}{}", cullArgs, b));
			const auto leaves = find(std::format("{}{}", cullLeaves, b));
			// the indirect dispatch reads `args`, its shader reads this copy
			const auto argsCopy = builder.resource(
				std::format("argsCopy{}", b),
				BufferDesc {
					.size = SizeRule {
						.mode = SizeRule::Mode::eFixed, .bytes = sizeof(CullArgs), .stride = 0u,
						.countName = {}, .capacity = 0u, .growth = 1.F
					}
				},
				Lifetime::eTransient
			);
			const auto argsHost = import(std::format("argsHost{}", b), sizeof(CullArgs), Access::eHostRead);
			const auto leavesHost = import(
				std::format("leavesHost{}", b),
				u64 { rootCount } * sizeof(CullLeaf),
				Access::eHostRead
			);
			const auto marks = import(std::format("marks{}", b), u64 { markCount_ } * sizeof(u32), Access::eHostRead);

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
							commands.pushConstants(0u, std::as_bytes(std::span { &capacity, 1uz }));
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

		auto backend = VkPipelineBackend {};
		auto artifacts = ArtifactStore {};
		auto cache = make_uptr<PipelineCache>(*_scheduler, backend, artifacts);

		auto graph = ExpandedGraph {};
		graph.declaration = std::move(decl);
		auto source = CachedPipelineSource { *cache };
		for (const auto& diagnostic : bind(graph, source)) {
			ADD_FAILURE() << diagnostic.message();
		}

		const auto compiled = compile(std::move(graph.declaration));
		auto blockSource = DeviceBlockSource { device() };
		auto pool = ResourcePool { blockSource };
		auto state = FrameState {
			device(),
			pool,
			compiled,
			[&inputs_](StringView name_) {
				return instanceCullCount(inputs_, name_);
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
			bodies.push_back(static_cast<ptr<PassBody>>(erased.back().get()));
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
				for (auto i = 0uz; i < handles.size(); ++i) {
					if (handle_ == handles[i].first) {
						return SomeVal<DeviceResource>(
							DeviceResource {
								.image = vk::Image {},
								.buffer = vk::Buffer { hosts[i]->buffer.buffer },
								.size = handles[i].second
							}
						);
					}
				}

				return None;
			}
		};

		auto pools = CommandPools { device() };
		auto executor = Executor {
			device(),
			*_scheduler,
			pools,
			nullptr,
			make_uptr<::hg::driver::vk::VkRCmdTranslator>()
		};

		auto timeline = ::hg::driver::vk::VkTimeline { device()->vkDevice() };

		auto done = std::atomic<u32> { 0u };
		auto reached = std::atomic<bool> { false };
		onFiber(
			[&] {
				try {
					const auto value = executor.execute(
						*compiled, state, 0uL, {}, bodies, timeline, 0uLL, {}, resolve, {}, {}, pipelines
					);
					timeline.waitable(value)->wait();
					// a lost device releases the wait too
					reached = timeline.completed() >= value;
				} catch (const std::exception& error_) {
					ADD_FAILURE() << error_.what();
				}

				++done;
			}
		);

		// the run ends here: nothing may be submitted after a hang or a lost device
		if (not eventually(done, 1u) || not reached) {
			ADD_FAILURE() << "instance cull: the GPU hung or the device was lost";
			std::abort();
		}

		awaitOnFiber(
			[&] {
				executor.retire(0uL, timeline);
			}
		);
		timeline.shutdown();
		EXPECT_TRUE(validation().messages().empty());

		auto results = Vector<BatchResult> {};
		for (auto b = 0uz; b < batchCount; ++b) {
			// args, leaves and marks per batch
			const auto first = firstReadback + b * 3uz;
			auto result = BatchResult {};
			std::ranges::copy(
				hosts[first]->words().first(sizeof(CullArgs) / sizeof(u32)),
				reinterpret_cast<ptr<u32>>(&result.args)
			);
			result.leaves.resize(std::min(result.args.count, capacity));
			const auto listed = std::as_bytes(hosts[first + 1uz]->words());
			const auto target = std::as_writable_bytes(std::span { result.leaves });
			std::ranges::copy(listed.first(target.size()), target.begin());
			const auto marks = hosts[first + 2uz]->words();
			result.marks.assign(marks.begin(), marks.begin() + markCount_);
			results.push_back(std::move(result));
		}

		cache.reset();
		backend.release();
		return results;
	}
}

/**/

namespace {
	Vector<Node> makeNodes() {
		constexpr auto inf = std::numeric_limits<f64>::infinity();
		constexpr auto at50 = Distance { 50., 0x5240u };
		constexpr auto at100 = Distance { 100., 0x5640u };
		constexpr auto at10 = Distance { 10., 0x4900u };
		constexpr auto noCasters = Distance { -1., 0xBC00u };
		// 2^-20, a subnormal half
		constexpr auto subnormal = Distance { 0.00000095367431640625, 16u };
		constexpr auto none = Distance { inf, 0x7C00u };

		return Vector<Node> {
			Node { .centre = { 0., 0., -20. } },
			Node { .centre = { 0., 0., 20. } },
			Node { .centre = { -60., 0., -20. } },
			Node { .centre = { 60., 0., -20. } },
			Node { .centre = { 0., 60., -20. } },
			Node { .centre = { 0., -60., -20. } },
			Node { .centre = { 0., 0., -1100. } },
			Node { .centre = { 0., 0., -0.2 }, .extent = { 0.1, 0.1, 0.1 } },
			Node { .centre = { 0., 0., -100. }, .camera = at50, .shadow = at50 },
			Node { .centre = { 0., 0., -100. }, .camera = at100, .shadow = at100 },
			Node { .centre = { 0., 0., -900. } },
			Node { .centre = { 0., 0., -20. }, .shadow = noCasters },
			Node { .empty = true },
			Node { .centre = { 0., 0., -20. }, .count = 0u },
			Node { .centre = { 0., 0., 500. }, .camera = at10, .noCull = true },
			Node { .centre = { 0., 0., -25. }, .escaped = true },
			// in the next cell, 3 m right of the eye
			Node { .centre = { 3., 0., -30. }, .cellX = 1 },
			Node { .centre = { 0., 0., -70. } },
			Node { .centre = { -25., 0., -20. }, .extent = { 8., 2., 2. } },
			Node { .centre = { 0., 0., -40. }, .camera = at10, .shadow = none },
			Node { .centre = { 0., 0., -40. }, .camera = none, .shadow = at10 },
			Node { .centre = { 0., 0., -20. }, .camera = subnormal }
		};
	}

	// 0 is the camera, 1 to 4 are shadow cascades, 5 has a range sphere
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

	InstanceBlock makeBlock(ref<const Node> node_) {
		constexpr auto inf = std::numeric_limits<f32>::infinity();

		const auto corner = [&](const f64 sign_) {
			const auto axis = [&](const std::size_t at_) {
				const auto cell = at_ == 0uz ? node_.cellX * cellSize : 0.;
				return static_cast<f32>(eye[at_] + node_.centre[at_] + sign_ * node_.extent[at_] - cell);
			};

			return math::fvec3 { axis(0uz), axis(1uz), axis(2uz) };
		};

		auto block = InstanceBlock {};
		block.cell = math::ivec3 { node_.cellX, 0, 0 };
		block.min = node_.empty ? math::fvec3 { inf, inf, inf } : corner(-1.);
		block.max = node_.empty ? math::fvec3 { -inf, -inf, -inf } : corner(1.);
		block.count = node_.count | (node_.camera.bits << 16u);
		block.flags = (node_.noCull ? 1u : 0u) | (node_.shadow.bits << 16u);
		return block;
	}

	bool referenceSees(ref<const Node> node_, ref<const ViewRecord> view_) {
		if (node_.noCull) {
			return true;
		}

		if (node_.empty) {
			return false;
		}

		const auto shadow = (view_.flags & 15u) == static_cast<u32>(ViewKind::eShadow);
		const auto distance = shadow ? node_.shadow.metres : node_.camera.metres;
		if (shadow && distance < 0.) {
			return false;
		}

		auto seen = true;
		const auto check = [&](const f64 slack_, const f64 scale_) {
			EXPECT_GE(std::abs(slack_), 0.01 * scale_) << "a box is too close to a border";
			seen = seen && slack_ >= 0.;
		};

		auto squared = 0.;
		for (auto axis = 0uz; axis < 3uz; ++axis) {
			const auto gap = std::max(std::abs(node_.centre[axis]) - node_.extent[axis], 0.);
			squared += gap * gap;
		}

		for (const auto limit : { distance * static_cast<f64>(view_.cullDistanceScale), f64 { view_.sphere.w } }) {
			if (std::isfinite(limit)) {
				check(limit - std::sqrt(squared), limit);
			}
		}

		for (const auto& plane : view_.frustum) {
			const auto normal = std::array { f64 { plane.x }, f64 { plane.y }, f64 { plane.z } };
			auto reach = f64 { plane.w };
			for (auto axis = 0uz; axis < 3uz; ++axis) {
				reach += normal[axis] * node_.centre[axis] + std::abs(normal[axis]) * node_.extent[axis];
			}

			const auto length = std::hypot(node_.centre[0], node_.centre[1], node_.centre[2]);
			check(reach, std::max(length, 1.) * 0.5);
		}

		return seen;
	}
}
