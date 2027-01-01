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
	constexpr auto cullBudget = u64 { 3uLL << 30u };

	constexpr auto onePhaseStages = 7uz;
	constexpr auto stageNames = std::array {
		"prepare", "nodes", "instances", "scan", "scatter", "instances + scan + scatter", "first to last timestamp",
		// only with a second phase
		"second scan", "second scatter", "both scans"
	};

	/** Milliseconds by `stageNames`, each summed over the batches. */
	using Stages = std::array<f64, stageNames.size()>;

	struct CullFrame {
		Stages millis {};
		u32 leaves = 0u;
		u32 droppedLeaves = 0u;
		Vector<DrawCursor> cursors {};
		Vector<CullCounters> counters {};
		Vector<DrawPhaseEnds> phases {};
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
		void load(mref<MillionScene> scene_);

		[[nodiscard]] CullInputs inputsFor(ref<const ViewSet> set_) const;

		/** Fails fatally if the GPU could leave a table or the cull buffers pass the budget. */
		void checkInputs(ref<const CullInputs> inputs_);

		/** Builds one cull graph over `inputs_`; `body_` gets a function that runs one frame of it. */
		void withCull(
			ref<const CullInputs> inputs_,
			const CullChecks checks_,
			ref<const std::function<void(ref<const FrameFn>)>> body_,
			const u32 secondPairs_ = 0u
		);

	protected:
		/** `secondPairs_` has to match the one of the graph behind `frame_`. */
		void measure(ref<const FrameFn> frame_, ref<const CullInputs> inputs_, const u32 secondPairs_ = 0u);

		/** Measures `scene_` with 1 and 21 views. */
		void measureScene(mref<MillionScene> scene_);

		/** Host time and upload of one instance that brings new keys. */
		void measureNewKeys();
	};

	TEST_F(InstanceCullBench, Culls10K) {
		load(makeMillionScene(1uLL, 10'000u, 100u));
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
					EXPECT_EQ(frame.phases[i][1].pairs, frame.cursors[i].pairs) << "view " << inputs.viewOf[i];
					EXPECT_EQ(frame.phases[i][1].faults, 0u) << "view " << inputs.viewOf[i];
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
		measureScene(makeMillionScene(1uLL));
	}

	TEST_F(InstanceCullBench, DISABLED_CullsTheDecisionMix) {
		measureScene(makeDecisionMix(1uLL));
		if (not HasFailure()) {
			measureNewKeys();
		}
	}

	// the second phase gets a tenth of the main view's pairs again
	TEST_F(InstanceCullBench, DISABLED_CullsTheDecisionMixInTwoPhases) {
		load(makeDecisionMix(1uLL));
		if (HasFailure()) {
			return;
		}

		const auto inputs = inputsFor(makeViews(21u));
		ASSERT_NO_FATAL_FAILURE(checkInputs(inputs));
		// the appended pairs are read from the start of the pair list
		ASSERT_EQ(inputs.ranges[0].first, 0u);

		auto pairs = 0u;
		withCull(inputs, CullChecks::eNone, [&](ref<const FrameFn> frame_) { pairs = frame_().cursors[0].pairs; });
		if (HasFailure()) {
			return;
		}

		const auto secondPairs = pairs / 10u;
		ASSERT_GT(secondPairs, 0u);
		ASSERT_LE(u64 { pairs } + secondPairs, u64 { inputs.ranges[0].capacity });
		std::println("second phase: {} pairs, scans the {} slots of view 0", secondPairs, inputs.ranges[0].slotCount);

		withCull(
			inputs,
			CullChecks::eNone,
			[&](ref<const FrameFn> frame_) { measure(frame_, inputs, secondPairs); },
			secondPairs
		);
	}

	TEST(InstanceCullMemory, DISABLED_SlotStructures) {
		constexpr auto mebi = 1024. * 1024.;
		std::println("| geometries | flipped | keys | slots per view kind | 1 view MiB | 21 views MiB | shared tables MiB |");
		for (const auto geometries : { 1u, 1'000u, 10'000u, 160'300u }) {
			for (const auto flipped : { false, true }) {
				auto keys = Vector<DrawSlot> {};
				for (auto section = 0u; section < geometries * 2u; ++section) {
					for (const auto shadow : { false, true }) {
						keys.emplace_back(section, slotBinOf(0u, false, shadow));
						if (flipped) {
							keys.emplace_back(section, slotBinOf(0u, true, shadow));
						}
					}
				}

				auto slots = DrawSlots {};
				std::ignore = slots.add(keys);
				auto layout = SlotLayout { .indexCapacity = static_cast<u32>(slots.index().size()) };
				layout.ranges.assign_range(slots.ranges());
				EXPECT_GE(layout.slotCount(), keys.size());

				auto bytes = std::array<u64, 2> {};
				for (const auto& [views, size] : std::views::zip(std::array { 1u, 21u }, bytes)) {
					const auto set = makeViews(views);
					const auto inputs = makeCullInputs(set.views, set.units, NodeList { .slots = layout });
					size = u64 { inputs.slotCountCapacity } * (2uLL * sizeof(u32) + sizeof(DrawCommand));
				}

				const auto shared = slots.slots().size_bytes() + slots.index().size_bytes();
				std::println(
					"| {} | {} | {} | {} | {:.3f} | {:.3f} | {:.3f} |",
					geometries, flipped, keys.size(), layout.slotsOf(false).second,
					static_cast<f64>(bytes[0]) / mebi, static_cast<f64>(bytes[1]) / mebi, static_cast<f64>(shared) / mebi
				);
			}
		}
	}

	void InstanceCullBench::load(mref<MillionScene> scene_) {
		ASSERT_NO_FATAL_FAILURE(fill(std::move(scene_)));
		if (HasFailure()) {
			return;
		}

		const auto start = std::chrono::steady_clock::now();
		auto uploads = takeSceneTables(*_tables, _pool->geometryTables());
		const auto taken = std::chrono::steady_clock::now();
		std::println(
			"all keys collected and laid out: takeSceneTables {:.3f} ms",
			std::chrono::duration<f64, std::milli>(taken - start).count()
		);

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
		auto inputs = makeCullInputs(
			set_.views, set_.units, _nodes,
			device()->vkPhysicalDevice().getProperties().limits.maxStorageBufferRange / sizeof(DrawPair)
		);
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

		ASSERT_LE(total, cullBudget) << "the cull buffers of these views pass 3 GiB; nothing submitted";
		std::println("cull buffers: at most {:.1f} MiB", static_cast<f64>(total) / (1024. * 1024.));
	}

	void InstanceCullBench::withCull(
		ref<const CullInputs> inputs_,
		const CullChecks checks_,
		ref<const std::function<void(ref<const FrameFn>)>> body_,
		const u32 secondPairs_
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

		const auto outputs = declareInstanceCull(
			builder, batchCount, tables, makeCullNodesEffect(), makeCullInstancesEffect(checks_), &inputs_, checks_
		);
		const auto drawTables = DrawTables {
			.drawSlots = table("sceneDrawSlots"),
			.geometrySections = tables.geometrySections
		};
		const auto effects = makeDrawEffects();
		const auto buffers = declareDrawBuffers(builder, batchCount, secondPairs_ != 0u ? 2u : 1u, &inputs_);
		for (auto b = 0u; b < batchCount; ++b) {
			declareDrawGeneration(builder, b, 0u, outputs, drawTables, buffers, effects, &inputs_);
		}

		// view 0 is the main view, only it gets a second phase
		auto mainView = inputs_;
		mainView.batches[0].viewCount = 1u;
		if (secondPairs_ != 0u) {
			const auto bytes = u64 { secondPairs_ } * sizeof(DrawPair);
			const auto source = builder.resource("benchSecondPairs", bufferDesc(bytes), Lifetime::eTransient);
			auto copy = builder.pass(
				"cullCopySecond",
				[from = outputs.pairs[0], source, bytes] {
					return makeBody<LambdaBody>(
						[=](ref<PassContext> context_) { context_.commands().copyBuffer(from, source, bytes); }
					);
				}
			);
			copy.kind(PassKind::eTransfer);
			copy.reads(outputs.pairs[0], Access::eTransferSrc);
			copy.writes(source, Access::eTransferDst);

			const auto second = declareAppendSecond(builder, source, outputs, inputs_, 0u, secondPairs_, 0u);
			declareDrawGeneration(builder, 0u, 1u, second, drawTables, buffers, effects, &mainView);
		}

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

		const auto phaseBytes = u64 { inputs_.views.size() } * sizeof(DrawPhaseEnds);
		copies.emplace_back(buffers.phaseEnds, host("phasesHost", phaseBytes), phaseBytes);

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

		// two prepares, then nodes, instances, three scan passes and scatter of every batch, two timestamps each;
		// the second phase adds three scan passes and a scatter
		const auto queries = 4u + 12u * batchCount + (secondPairs_ != 0u ? 8u : 0u);
		auto timestamps = TimestampPool { device(), queries };
		// stage of every query pair, in execution order
		auto stages = Vector<u32> {};
		auto appended = false;
		const auto timed = [&](const StringView name_, const ptr<PassBody> pass_, ref<Vector<ErasedBody>> erased_) {
			appended = appended || name_ == "cullAppendSecond";
			if (not name_.starts_with("cull::") && not name_.starts_with("cmd::")) {
				return pass_;
			}

			const auto first = static_cast<u32>(stages.size() * 2uz);
			stages.push_back(
				name_.starts_with("cull::nodes") ? 1u :
				name_.starts_with("cull::instances") ? 2u :
				name_.starts_with("cmd::scan") ? (appended ? 7u : 3u) :
				name_.starts_with("cmd::scatter") ? (appended ? 8u : 4u) : 0u
			);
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
				// the three scans behind the append are the second phase
				ASSERT_EQ(std::ranges::count(stages, 7u), secondPairs_ != 0u ? 3 : 0);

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

						result.millis[5] = result.millis[2] + result.millis[3] + result.millis[4];
						result.millis[6] = millis(ticks.front(), ticks.back());
						if (secondPairs_ != 0u) {
							result.millis[9] = result.millis[3] + result.millis[7];
						}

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

						result.phases.resize(inputs_.views.size());
						std::ranges::copy(
							std::as_bytes(hosts[next++]->words()).first(phaseBytes),
							std::as_writable_bytes(std::span { result.phases }).begin()
						);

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

	void InstanceCullBench::measure(
		ref<const FrameFn> frame_,
		ref<const CullInputs> inputs_,
		const u32 secondPairs_
	) {
		const auto stageCount = secondPairs_ != 0u ? stageNames.size() : onePhaseStages;
		const auto properties = device()->vkPhysicalDevice().getProperties();
		auto last = CullFrame {};
		auto columns = std::array<Vector<f64>, stageNames.size()> {};

		std::println("device: {}, build: {}", properties.deviceName.data(), buildType);
		std::println(
			"views {}, batches {}, nodes {}",
			inputs_.views.size(), inputs_.batches.size(), inputs_.roots.size()
		);
		const auto row = [&](const auto& label_, const auto& valueOf_) {
			auto line = std::format("| {} |", label_);
			for (auto s = 0uz; s < stageCount; ++s) {
				line += std::format(" {} |", valueOf_(s));
			}

			std::println("{}", line);
		};

		std::println("milliseconds, each the median of {} frames", timedFrames);
		row("repeat", [](const std::size_t s_) { return std::string { stageNames[s_] }; });

		for (auto repeat = 0uz; repeat < repeats; ++repeat) {
			auto samples = std::array<Vector<f64>, stageNames.size()> {};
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

			row(repeat, [&](const std::size_t s_) { return std::format("{:.4f}", columns[s_].back()); });
		}

		row("median", [&](const std::size_t s_) { return std::format("{:.4f}", median(columns[s_])); });
		row("min", [&](const std::size_t s_) { return std::format("{:.4f}", std::ranges::min(columns[s_])); });
		row("max", [&](const std::size_t s_) { return std::format("{:.4f}", std::ranges::max(columns[s_])); });

		std::println("listed leaves {}", last.leaves);
		EXPECT_EQ(last.droppedLeaves, 0u);
		for (auto i = 0uz; i < last.cursors.size(); ++i) {
			std::println("view {} pairs {} items {}", inputs_.viewOf[i], last.cursors[i].pairs, last.cursors[i].items);
			EXPECT_EQ(last.cursors[i].droppedPairs, 0u);
			EXPECT_EQ(last.cursors[i].marked, 0u);
			EXPECT_EQ(last.cursors[i].misses, 0u);
			EXPECT_EQ(last.phases[i][1].faults, 0u);
			if (secondPairs_ != 0u && i == 0u) {
				const auto& [start, first, second] = last.phases[i];
				EXPECT_EQ(second.faults, 0u);
				EXPECT_EQ(second.pairs, last.cursors[i].pairs);
				EXPECT_EQ(second.pairs, first.pairs + secondPairs_);
				EXPECT_EQ(second.records, first.records + secondPairs_);
			}
		}
	}

	void InstanceCullBench::measureScene(mref<MillionScene> scene_) {
		load(std::move(scene_));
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

	void InstanceCullBench::measureNewKeys() {
		auto world = _scene.instances[0].world;
		world[0] = -world[0];
		writeInstance(*_tables, _ids[0], { .world = world, .geometry = _meshes[_scene.instances[0].geometry].geometry });

		const auto start = std::chrono::steady_clock::now();
		auto uploads = takeSceneTables(*_tables, _pool->geometryTables());
		const auto taken = std::chrono::steady_clock::now();

		auto bytes = 0uLL;
		for (const auto& upload : uploads.scene.tables) {
			bytes += upload.bytes.size();
		}

		std::println(
			"one mirrored instance: takeSceneTables {:.3f} ms, {} bytes",
			std::chrono::duration<f64, std::milli>(taken - start).count(), bytes
		);
		std::ignore = run(std::move(uploads));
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
			sized(sizeof(u32), 1024u, seen),
			sized(sizeof(DrawBin), 64u, inputs_.drawBins.size()),
			sized(sizeof(DrawPhaseEnds), maxBatchViews, views),
			sized(sizeof(u32), 1024u, inputs_.slotCountCapacity),
			sized(sizeof(DrawCommand), 1024u, inputs_.slotCountCapacity),
			sized(sizeof(u32), 64u, inputs_.drawCountCapacity),
			sized(sizeof(u32), 64u, inputs_.drawCountCapacity),
			sized(2uLL * sizeof(u32), 64u, inputs_.groupCapacity)
		};

		for (auto b = 0uz; b < inputs_.batches.size(); ++b) {
			sizes.push_back(sized(sizeof(CullLeaf), 256u, inputs_.roots.size()));
			sizes.push_back(sizeof(CullArgs));
			sizes.push_back(sized(sizeof(DrawPair), 1024u, inputs_.pairCapacity));
			sizes.push_back(sized(sizeof(DrawRecord), 1024u, inputs_.pairCapacity));
		}

		return sizes;
	}

	f64 median(Vector<f64> values_) {
		std::ranges::sort(values_);
		return values_[(values_.size() - 1uz) / 2uz];
	}
}
