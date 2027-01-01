#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/CullGpu.hpp"
#include "../Harness/HostBuffer.hpp"
#include "../Harness/MillionScene.hpp"
#include "../Harness/TableSubmission.hpp"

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
using namespace hg::test::gpu;

/**/

namespace {
#ifdef NDEBUG
	constexpr auto buildType = "Release";
#else
	constexpr auto buildType = "Debug";
#endif

	constexpr auto repeats = 7uz;
	constexpr auto warmupFrames = 50u;
	constexpr auto timedFrames = 200u;
	constexpr auto viewSeed = 631u;
	constexpr auto lightRange = 50.F;
	constexpr auto cullBudget = u64 { 1uLL << 30u };

	/** prepare, all nodes passes, all instances passes, first to last timestamp */
	using Stages = std::array<f64, 4>;

	struct CullFrame {
		Stages millis {};
		u32 leaves = 0u;
		u32 droppedLeaves = 0u;
		Vector<DrawCursor> cursors {};
		Vector<CullCounters> counters {};
	};

	using FrameFn = std::function<CullFrame()>;

	struct ViewSet {
		Vector<ViewRecord> views {};
		Vector<BatchUnit> units {};
	};

	/** Camera, 4 cascades, then point lights of 6 faces and single range views; positions are camera relative. */
	[[nodiscard]] ViewSet makeViews(const u32 count_);

	/** The size of every cull buffer of one graph, as the render graph resolves it. */
	[[nodiscard]] Vector<u64> cullBufferSizes(ref<const CullInputs> inputs_);

	[[nodiscard]] f64 median(Vector<f64> values_);

	class InstanceCullBench :
		public CullRunner<hg::test::MillionSceneRunner> {
	protected:
		ImportMap _imports;
		NodeList _nodes;
		u32 _geometryCount = 0u;
		u32 _sectionCount = 0u;
		u32 _instanceCount = 0u;

	protected:
		[[nodiscard]] bool validated() const noexcept override {
			const auto* const info = ::testing::UnitTest::GetInstance()->current_test_info();
			return not StringView { info->name() }.starts_with("DISABLED_");
		}

	protected:
		/** Fills the scene, then uploads the geometry tables and computes the block bounds. */
		void load(const u32 instances_, const u32 geometries_);

		[[nodiscard]] CullInputs inputsFor(ref<const ViewSet> set_) const;

		/** Fails fatally if the GPU could leave a table or the cull buffers pass the budget. */
		void checkInputs(ref<const CullInputs> inputs_);

		/** Builds one cull graph over `inputs_`; `body_` gets a function that runs one frame of it. */
		void withCull(
			ref<const CullInputs> inputs_,
			const CullChecks checks_,
			ref<const std::function<void(ref<const FrameFn>)>> body_
		);

	protected:
		void measure(ref<const FrameFn> frame_, ref<const CullInputs> inputs_);
	};

	TEST_F(InstanceCullBench, Culls10K) {
		load(10'000u, 100u);
		if (HasFailure()) {
			return;
		}

		for (const auto viewCount : { 1u, 21u, 40u }) {
			const auto inputs = inputsFor(makeViews(viewCount));
			ASSERT_NO_FATAL_FAILURE(checkInputs(inputs));

			withCull(inputs, CullChecks::eCount, [&](ref<const FrameFn> frame_) {
				const auto frame = frame_();
				if (HasFailure()) {
					return;
				}

				EXPECT_EQ(frame.droppedLeaves, 0u);
				for (auto i = 0uz; i < inputs.views.size(); ++i) {
					EXPECT_EQ(frame.cursors[i].droppedPairs, 0u) << "view " << inputs.viewOf[i];
					EXPECT_EQ(frame.counters[i].duplicates, 0u) << "view " << inputs.viewOf[i];
					EXPECT_LE(frame.cursors[i].pairs, inputs.ranges[i].capacity) << "view " << inputs.viewOf[i];
					if (inputs.viewOf[i] == 0u) {
						EXPECT_GT(frame.cursors[i].pairs, 0u);
						EXPECT_LT(frame.cursors[i].pairs, 10'000u);
					}
				}
			});

			EXPECT_TRUE(validation().messages().empty());
			if (HasFailure()) {
				return;
			}
		}
	}

	TEST_F(InstanceCullBench, DISABLED_Culls1M) {
		load(1'000'000u, 1'000u);
		if (HasFailure()) {
			return;
		}

		for (const auto viewCount : { 1u, 21u }) {
			const auto inputs = inputsFor(makeViews(viewCount));
			ASSERT_NO_FATAL_FAILURE(checkInputs(inputs));

			withCull(inputs, CullChecks::eNone, [&](ref<const FrameFn> frame_) {
				measure(frame_, inputs);
			});

			if (HasFailure()) {
				return;
			}
		}
	}

	void InstanceCullBench::load(const u32 instances_, const u32 geometries_) {
		ASSERT_NO_FATAL_FAILURE(fill(instances_, geometries_));
		if (HasFailure()) {
			return;
		}

		auto uploads = takeSceneTables(*_tables, _pool->geometryTables());
		_nodes = uploads.scene.nodes;
		importSceneTables(uploads, _imports);
		auto kept = uploads;
		std::ignore = run(std::move(uploads));
		if (HasFailure()) {
			return;
		}

		kept.scattered = true;
		kept.bounded = true;
		ASSERT_TRUE(acceptSceneTables(*_tables, _pool->geometryTables(), std::move(kept)));

		_geometryCount = static_cast<u32>(_imports[String { "geometryEntries" }].resource.size / sizeof(GeometryEntry));
		_sectionCount = static_cast<u32>(_imports[String { "geometrySections" }].resource.size / sizeof(GeometrySection));
		for (const auto& id : _ids) {
			_instanceCount = std::max<u32>(_instanceCount, id.index + 1u);
		}
	}

	CullInputs InstanceCullBench::inputsFor(ref<const ViewSet> set_) const {
		auto inputs = makeCullInputs(set_.views, set_.units, _nodes);
		inputs.geometryCount = _geometryCount;
		inputs.instanceCount = _instanceCount;
		for (auto& range : inputs.ranges) {
			range.sectionCount = _sectionCount;
		}

		return inputs;
	}

	void InstanceCullBench::checkInputs(ref<const CullInputs> inputs_) {
		const auto limits = device()->vkPhysicalDevice().getProperties().limits;
		const auto blockCount = _imports[String { "sceneInstanceBlocks" }].resource.size / sizeof(InstanceBlock);
		ASSERT_GT(_geometryCount, 0u);
		ASSERT_GE(_imports[String { "geometryCullClasses" }].resource.size * 1uLL, u64 { _geometryCount });

		// the class values of the geometries live on the GPU only, they are not checked here
		const auto& transforms = _words[static_cast<u32>(SceneTable::eInstanceTransform)];
		const auto& refs = _words[static_cast<u32>(SceneTable::eInstanceRefs)];
		const auto& blocks = _words[static_cast<u32>(SceneTable::eInstanceBlocks)];
		const auto& escaped = _words[static_cast<u32>(SceneTable::eEscapedInstances)];
		const auto slots = std::min<u64>(
			transforms.size() * sizeof(u32) / sizeof(InstanceTransform),
			refs.size() * sizeof(u32) / sizeof(InstanceRefs)
		);
		ASSERT_LE(u64 { _instanceCount }, slots) << "instance transforms and refs";

		ASSERT_FALSE(inputs_.batches.empty());
		for (const auto& range : inputs_.ranges) {
			ASSERT_LE(u64 { range.first } + range.capacity, u64 { inputs_.pairCapacity });
			ASSERT_LE(u64 { range.countFirst } + range.slotCount, u64 { inputs_.slotCountCapacity });
			ASSERT_LE(
				u64 { range.indexCapacity } * sizeof(SlotIndexEntry),
				u64 { _imports[String { "sceneSlotIndex" }].resource.size }
			);
			ASSERT_LE(
				u64 { range.binCount } * sizeof(SlotBins),
				u64 { _imports[String { "sceneSlotBins" }].resource.size }
			);
		}

		for (const auto root : inputs_.roots) {
			if ((root & escapedNodeBit) != 0u) {
				ASSERT_LT(root & ~escapedNodeBit, inputs_.escaped.size());

			} else {
				ASSERT_LT(root, blockCount);
				const auto block = recordAt<InstanceBlock>(blocks, root);
				ASSERT_LE(block.count & 511u, 256u) << "instance blocks, block " << root;
				ASSERT_LE(u64 { block.first } + (block.count & 511u), slots) << "instance blocks, block " << root;
			}
		}

		for (const auto& block : inputs_.escaped) {
			ASSERT_LE(block.count & 511u, 256u) << "escaped nodes, node at " << block.first;
			const auto end = u64 { block.first } + (block.count & 511u);
			if ((block.flags & static_cast<u32>(BlockFlag::eIndirect)) == 0u) {
				ASSERT_LE(end, slots) << "instance blocks, escaped node at " << block.first;
				continue;
			}

			ASSERT_LE(end, u64 { escaped.size() }) << "escaped instances, block at " << block.first;
			for (auto i = u64 { block.first }; i < end; ++i) {
				ASSERT_LT(escaped[i], slots) << "escaped instances, slot value at " << i;
			}
		}

		auto total = 0uLL;
		for (const auto bytes : cullBufferSizes(inputs_)) {
			ASSERT_LE(bytes, u64 { limits.maxStorageBufferRange });
			total += bytes;
		}

		for (const auto& [name, imported] : _imports) {
			ASSERT_LE(u64 { imported.resource.size }, u64 { limits.maxStorageBufferRange }) << name.c_str();
		}

		ASSERT_LE(total, cullBudget) << "the cull buffers of these views pass 1 GiB; nothing submitted";
		std::println("cull buffers: at most {:.1f} MiB", static_cast<f64>(total) / (1024. * 1024.));
	}

	void InstanceCullBench::withCull(
		ref<const CullInputs> inputs_,
		const CullChecks checks_,
		ref<const std::function<void(ref<const FrameFn>)>> body_
	) {
		const auto batchCount = static_cast<u32>(inputs_.batches.size());
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		auto resources = Vector<std::pair<ResourceHandle, DeviceResource>> {};
		auto hosts = Vector<uptr<HostBuffer>> {};

		const auto import = [&](const StringView name_, const DeviceResource& resource_, const Access access_) {
			const auto handle = builder.import(
				name_,
				bufferDesc(resource_.size),
				RestingState { vk::ImageLayout::eUndefined, access_ }
			);
			resources.emplace_back(handle, resource_);
			return handle;
		};

		const auto table = [&](const StringView name_) {
			const auto resource = _imports[String { name_ }].resource;
			EXPECT_TRUE(resource.buffer) << String { name_ }.c_str();
			return import(name_, resource, Access::eStorageRead);
		};

		const auto host = [&](const StringView name_, const u64 bytes_) {
			hosts.push_back(make_uptr<HostBuffer>(device(), bytes_, VK_BUFFER_USAGE_TRANSFER_DST_BIT));
			return import(
				name_,
				DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { hosts.back()->buffer.buffer }, .size = bytes_ },
				Access::eHostRead
			);
		};

		const auto tables = CullSceneTables {
			.blocks = table("sceneInstanceBlocks"),
			.transforms = table("sceneInstanceTransform"),
			.refs = table("sceneInstanceRefs"),
			.escapedInstances = table("sceneEscapedInstances"),
			.geometryEntries = table("geometryEntries"),
			.geometrySections = table("geometrySections"),
			.geometryClasses = table("geometryCullClasses"),
			.cullClasses = table("sceneCullClasses"),
			.slotIndex = table("sceneSlotIndex"),
			.slotBins = table("sceneSlotBins")
		};

		if (HasFailure()) {
			return;
		}

		declareInstanceCull(
			builder, batchCount, tables, makeCullNodesEffect(), makeCullInstancesEffect(checks_), &inputs_, checks_
		);

		const auto find = [&](const StringView name_) {
			const auto found = std::ranges::find(decl.resources, name_, &DeclaredResource::name);
			return ResourceHandle { static_cast<u32>(found - decl.resources.begin()) };
		};

		const auto cursorBytes = u64 { inputs_.views.size() } * sizeof(DrawCursor);
		const auto counterBytes = u64 { inputs_.views.size() } * sizeof(CullCounters);
		auto copies = Vector<std::tuple<ResourceHandle, ResourceHandle, u64>> {};
		copies.emplace_back(find(cullDrawCursors), host("cursorsHost", cursorBytes), cursorBytes);
		if (checks_ == CullChecks::eCount) {
			copies.emplace_back(find(cullCounters), host("countersHost", counterBytes), counterBytes);
		}

		for (auto b = 0u; b < batchCount; ++b) {
			const auto args = find(std::format("{}{}", cullArgs, b));
			copies.emplace_back(args, host(std::format("argsHost{}", b), sizeof(CullArgs)), sizeof(CullArgs));
		}

		auto fetch = builder.pass(
			"benchFetch",
			[&copies] {
				return makeBody<LambdaBody>(
					[copies](ref<PassContext> context_) {
						for (const auto& [from, to, bytes] : copies) {
							context_.commands().copyBuffer(from, to, bytes);
						}
					}
				);
			}
		);
		fetch.kind(PassKind::eTransfer);
		for (const auto& [from, to, bytes] : copies) {
			fetch.reads(from, Access::eTransferSrc);
			fetch.writes(to, Access::eTransferDst);
		}

		// prepare once, then nodes and instances of every batch, two timestamps each
		const auto queries = 2u + 4u * batchCount;
		auto timestamps = TimestampPool { device(), queries };
		// stage of every query pair, in execution order
		auto stages = Vector<u32> {};
		const auto timed = [&](const StringView name_, const ptr<PassBody> pass_, ref<Vector<ErasedBody>> erased_) {
			if (not name_.starts_with("cull::")) {
				return pass_;
			}

			const auto first = static_cast<u32>(stages.size() * 2uz);
			stages.push_back(name_.starts_with("cull::prepare") ? 0u : name_.starts_with("cull::nodes") ? 1u : 2u);
			if (first + 2u > queries) {
				ADD_FAILURE() << "more cull passes than timestamp queries";
				return pass_;
			}

			erased_.push_back(makeBody<LambdaBody>(
				[inner = pass_, first, &timestamps](ref<PassContext> context_) {
					auto& commands = context_.commands();
					commands.resetTimestamps(timestamps, first, 2u);
					commands.writeTimestamp(timestamps, first, vk::PipelineStageFlagBits2::eBottomOfPipe);
					inner->record(context_);
					commands.writeTimestamp(timestamps, first + 1u, vk::PipelineStageFlagBits2::eBottomOfPipe);
				}
			));
			return static_cast<ptr<PassBody>>(erased_.back().get());
		};

		const auto frames = CullBodyFn {
			[&](ref<const CullSubmit> submit_) {
				ASSERT_EQ(stages.size() * 2uz, std::size_t { queries });

				const auto frame = FrameFn {
					[&] {
						submit_();

						auto result = CullFrame {};
						const auto ticks = timestamps.read();
						const auto millis = [&](const u64 from_, const u64 to_) {
							return timestampIntervalNs(from_, to_, timestamps.validBits(), timestamps.period()) * 1e-6;
						};

						for (auto i = 0uz; i < stages.size(); ++i) {
							result.millis[stages[i]] += millis(ticks[i * 2uz], ticks[i * 2uz + 1uz]);
						}

						result.millis[3] = millis(ticks.front(), ticks.back());

						auto next = 0uz;
						result.cursors.resize(inputs_.views.size());
						std::ranges::copy(
							std::as_bytes(hosts[next++]->words()).first(cursorBytes),
							std::as_writable_bytes(std::span { result.cursors }).begin()
						);

						if (checks_ == CullChecks::eCount) {
							result.counters.resize(inputs_.views.size());
							std::ranges::copy(
								std::as_bytes(hosts[next++]->words()).first(counterBytes),
								std::as_writable_bytes(std::span { result.counters }).begin()
							);
						}

						for (; next < hosts.size(); ++next) {
							auto args = CullArgs {};
							std::ranges::copy(
								std::as_bytes(hosts[next]->words()).first(sizeof(CullArgs)),
								std::as_writable_bytes(std::span { &args, 1uz }).begin()
							);
							result.leaves += args.count;
							result.droppedLeaves += args.dropped;
						}

						return result;
					}
				};

				body_(frame);
			}
		};

		runCull(
			CullGraph { .declaration = std::move(decl), .imports = std::move(resources), .wrap = timed },
			inputs_,
			frames
		);
	}

	void InstanceCullBench::measure(ref<const FrameFn> frame_, ref<const CullInputs> inputs_) {
		const auto properties = device()->vkPhysicalDevice().getProperties();
		auto last = CullFrame {};
		auto columns = std::array<Vector<f64>, 4> {};

		std::println("device: {}, build: {}", properties.deviceName.data(), buildType);
		std::println(
			"views {}, batches {}, nodes {}",
			inputs_.views.size(), inputs_.batches.size(), inputs_.roots.size()
		);
		std::println(
			"| repeat | prepare ms | nodes ms (all batches) | instances ms (all batches) "
			"| total ms (first to last cull timestamp) | each value: median of {} frames",
			timedFrames
		);

		for (auto repeat = 0uz; repeat < repeats; ++repeat) {
			auto samples = std::array<Vector<f64>, 4> {};
			for (auto i = 0u; i < warmupFrames + timedFrames; ++i) {
				last = frame_();
				if (HasFailure()) {
					return;
				}

				for (auto s = 0uz; i >= warmupFrames && s < samples.size(); ++s) {
					samples[s].push_back(last.millis[s]);
				}
			}

			for (auto s = 0uz; s < columns.size(); ++s) {
				columns[s].push_back(median(samples[s]));
			}

			std::println(
				"| {} | {:.3f} | {:.3f} | {:.3f} | {:.3f} |",
				repeat, columns[0].back(), columns[1].back(), columns[2].back(), columns[3].back()
			);
		}

		const auto print = [&](const StringView label_, const auto& pick_) {
			std::println(
				"| {} | {:.3f} | {:.3f} | {:.3f} | {:.3f} |",
				label_, pick_(columns[0]), pick_(columns[1]), pick_(columns[2]), pick_(columns[3])
			);
		};

		print("median", [](const Vector<f64>& values_) { return median(values_); });
		print("min", [](const Vector<f64>& values_) { return std::ranges::min(values_); });
		print("max", [](const Vector<f64>& values_) { return std::ranges::max(values_); });

		std::println("listed leaves {}", last.leaves);
		EXPECT_EQ(last.droppedLeaves, 0u);
		for (auto i = 0uz; i < last.cursors.size(); ++i) {
			std::println("view {} pairs {} items {}", inputs_.viewOf[i], last.cursors[i].pairs, last.cursors[i].items);
			EXPECT_EQ(last.cursors[i].droppedPairs, 0u);
			EXPECT_EQ(last.cursors[i].marked, 0u);
			EXPECT_EQ(last.cursors[i].misses, 0u);
		}
	}

/**/

	ViewSet makeViews(const u32 count_) {
		auto set = ViewSet {};
		auto random = std::mt19937 { viewSeed };
		const auto position = [&] {
			const auto x = static_cast<f32>(random() % 2048u);
			const auto y = static_cast<f32>(random() % 32u);
			const auto z = static_cast<f32>(random() % 2048u);
			return math::fvec3 { x, y, z };
		};

		const auto make = [](const math::fvec3 at_, const ViewKind kind_) {
			auto view = ViewRecord {};
			view.current.cameraOffset = at_;
			view.sphere = math::fvec4 { 0.F, 0.F, 0.F, std::numeric_limits<f32>::infinity() };
			view.distanceOrigin = math::fvec3 { 0.F, 0.F, 0.F };
			view.flags = static_cast<u32>(kind_);
			view.projScale = kind_ == ViewKind::ePrimary ? 1000.F : 100.F;
			return view;
		};

		const auto unit = [&](const u32 views_) {
			set.units.emplace_back(0u, static_cast<u32>(set.views.size()), views_);
		};

		const auto diagonal = 1.F / std::sqrt(2.F);
		const auto eye = math::fvec3 { 1024.F, 16.F, 1024.F };

		auto camera = make(eye, ViewKind::ePrimary);
		camera.frustum = makeView(0u).frustum;
		unit(1u);
		set.views.push_back(camera);

		for (auto i = 1u; i < 5u; ++i) {
			if (set.views.size() >= count_) {
				return set;
			}

			auto cascade = make(eye, ViewKind::eShadow);
			cascade.flags |= static_cast<u32>(ViewFlag::eOrthographic);
			cascade.projScale = 3.F;
			cascade.frustum = makeView(i).frustum;
			unit(1u);
			set.views.push_back(cascade);
		}

		const auto lights = (count_ - static_cast<u32>(set.views.size())) / 6u;
		for (auto light = 0u; light < lights; ++light) {
			const auto at = position();
			unit(6u);
			for (auto face = 0u; face < 6u; ++face) {
				const auto axis = face / 2u;
				const auto sign = (face % 2u) == 0u ? 1.F : -1.F;
				const auto plane = [&](const u32 side_, const f32 along_, const f32 across_, const f32 distance_) {
					auto normal = std::array<f32, 3> {};
					normal[axis] = along_;
					normal[(axis + side_) % 3u] += across_;
					return math::fvec4 { normal[0], normal[1], normal[2], distance_ };
				};

				auto view = make(at, ViewKind::eShadow);
				view.sphere.w = lightRange;
				view.frustum = {
					plane(1u, sign * diagonal, diagonal, 0.F), plane(1u, sign * diagonal, -diagonal, 0.F),
					plane(2u, sign * diagonal, diagonal, 0.F), plane(2u, sign * diagonal, -diagonal, 0.F),
					plane(1u, sign, 0.F, -0.1F), plane(1u, -sign, 0.F, lightRange)
				};

				set.views.push_back(view);
			}
		}

		while (set.views.size() < count_) {
			auto view = make(position(), ViewKind::eShadow);
			view.sphere.w = lightRange;
			view.frustum.fill(math::fvec4 { 0.F, 0.F, 0.F, 1e6F });
			unit(1u);
			set.views.push_back(view);
		}

		return set;
	}

	Vector<u64> cullBufferSizes(ref<const CullInputs> inputs_) {
		const auto sized = [](const u64 stride_, const u32 capacity_, const u64 count_) {
			return resolve(
				SizeRule {
					.mode = SizeRule::Mode::eSceneCount, .bytes = 0u, .stride = static_cast<u32>(stride_),
					.countName = {}, .capacity = capacity_, .growth = 2.F
				},
				count_
			);
		};

		const auto views = u64 { inputs_.views.size() };
		const auto seen = views * ((u64 { inputs_.instanceCount } + 31uLL) / 32uLL);
		auto sizes = Vector<u64> {
			sized(sizeof(ViewRecord), maxBatchViews, views),
			sized(sizeof(CullViewRange), maxBatchViews, views),
			sized(sizeof(u32), 256u, inputs_.roots.size()),
			sized(sizeof(CullNode), 16u, inputs_.escaped.size()),
			sized(sizeof(DrawCursor), maxBatchViews, views),
			sized(sizeof(u32), 1024u, inputs_.slotCountCapacity),
			sized(sizeof(CullCounters), maxBatchViews, views),
			sized(sizeof(u32), 1024u, seen)
		};

		for (auto b = 0uz; b < inputs_.batches.size(); ++b) {
			sizes.push_back(sized(sizeof(CullLeaf), 256u, inputs_.roots.size()));
			sizes.push_back(sizeof(CullArgs));
			sizes.push_back(sized(sizeof(DrawPair), 1024u, inputs_.pairCapacity));
		}

		return sizes;
	}

	f64 median(Vector<f64> values_) {
		std::ranges::sort(values_);
		return values_[(values_.size() - 1uz) / 2uz];
	}
}
