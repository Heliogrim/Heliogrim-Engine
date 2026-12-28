#include "../pch.h"

/**/

#include <Editor.Assets.Default/GraphicsMaterials/Default.hpp>
#include <Editor.Assets.Default/Meshes/Default.hpp>
#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/EditorSceneBoot.hpp"
#include "../Harness/ExecutorGpu.hpp"
#include "../Harness/FlatImage.hpp"
#include "../Harness/HostBuffer.hpp"
#include "../Harness/IblHelpers.hpp"
#include "../Harness/ReadbackProbe.hpp"
#include "../Harness/SceneTablesUpload.hpp"

import Engine.ACS;
import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Accel.Pipeline;
import Engine.Assets.Database;
import Engine.Assets.Type;
import Engine.Common;
import Engine.Core;
import Engine.Diagnostics;
import Engine.Driver.Vulkan;
import Engine.Graphics;
import Engine.Graphics.Components;
import Engine.Graphics.Loader;
import Engine.Graphics.Render;
import Engine.Graphics.Render.Command;
import Engine.Graphics.Render.Passes;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import Engine.Graphics.RenderGraph.Renderer;
import Engine.Graphics.Scene;
import Engine.Graphics.Scene.Gpu;
import Engine.Graphics.Scene.Model;
import Engine.Render.Scene;
import Engine.Resource;
import Engine.Scene;
import Heliogrim;
import glm;
import std;

using namespace hg;
using namespace hg::engine::graphics;
using namespace hg::engine::graphics::scene;
using namespace hg::engine::render::graph;
using namespace hg::test::gpu;

namespace gpuScene = hg::engine::graphics::scene;

namespace {
	constexpr auto initialInstances = 256u;
	constexpr auto budget = GpuSceneBudget { .initialInstances = initialInstances, .maximumInstances = 4096u, .growthFactor = 1.5F };
	constexpr auto importedBytes = initialInstances * sizeof(InstanceRefs);
	constexpr auto modelInstances = 300u;
	constexpr auto scriptSteps = 200uz;
	// Above modelInstances: no table may grow while a frame of the harness is in flight.
	constexpr auto modelBudget = GpuSceneBudget { .initialInstances = 512u, .maximumInstances = 4096u, .growthFactor = 1.5F };
	constexpr auto instanceTables = std::array {
		SceneTable::eInstanceTransform,
		SceneTable::eInstancePrevious,
		SceneTable::eInstanceStamps,
		SceneTable::eInstanceRefs
	};

	struct ModelSlot;

	struct ScriptStep;

	[[nodiscard]] constexpr u32 at(const SceneTable table_);

	template <typename Record_>
	[[nodiscard]] bool sameBytes(ref<const Record_> lhs_, ref<const Record_> rhs_);

	[[nodiscard]] InstanceTransform transformOf(const InstanceId id_);

	InstanceTransform movedOf(const InstanceId id_, const f32 step_);

	void expectMotion(
		ref<const Words> words_,
		const u32 index_,
		ref<const InstanceTransform> current_,
		ref<const InstanceTransform> previous_,
		const u32 stamp_
	);

	[[nodiscard]] InstanceRefs refsOf(const InstanceId id_);

	[[nodiscard]] InstanceTransform rowsOf(ref<const math::fmat4> world_);

	[[nodiscard]] GeometryId geometryOf(ref<const StaticGeometryComponent> component_);

	void allocateUpTo(ref<gpuScene::GpuSceneTables> tables_, ref<Vector<InstanceId>> ids_, const u64 count_);

	void expectInstances(ref<const Words> words_, std::span<const InstanceId> ids_);

	template <typename Record_>
	void expectMirrored(std::span<const u32> words_, ref<TableMirror<Record_>> mirror_);

	[[nodiscard]] Vector<ScriptStep> previousRecordScript();

	/** `draw_(uploads, model, step)` has to submit and accept the batch. */
	template <typename Draw_>
	void playScript(ref<gpuScene::GpuSceneTables> tables_, ref<RetireQueue> queue_, Draw_&& draw_);

	void expectModel(ref<const Words> words_, ref<const Vector<ModelSlot>> model_, const size_t step_);

	/** What the tables must hold for one instance, from the rules of the record and not from the tables. */
	struct ModelSlot {
		InstanceId id {};
		InstanceTransform current {};
		InstanceTransform previous {};
		InstanceTransform pending {};
		u32 stamp = 0u;
		bool dirty = false;
		bool discontinuity = false;

		void move(ref<const InstanceTransform> transform_) {
			if (not sameBytes(pending, transform_)) {
				pending = transform_;
				dirty = true;
			}
		}

		void teleport(ref<const InstanceTransform> transform_) {
			pending = transform_;
			dirty = true;
			discontinuity = true;
		}

		void draw(const u32 serial_) {
			if (not dirty) {
				return;
			}

			previous = discontinuity ? pending : current;
			current = pending;
			stamp = serial_;
			dirty = false;
			discontinuity = false;
		}
	};

	/** What happened to a slot since the last draw. */
	struct Since {
		size_t movedAt = 0uz;
		bool teleported = false;
		bool failed = false;
		bool movedAfterFailure = false;
	};

	/** One submitted frame and what it must read back. */
	struct InFlight {
		uptr<hg::test::TableReadback<ExecutorGpu>::Submission> submission;
		Vector<ModelSlot> model;
		size_t step = 0uz;
	};

	enum class StepKind : u8 {
		eUpdate,
		eTeleport,
		eRespawn,
		eDraw,
		eFailedDraw
	};

	struct ScriptMove {
		u32 instance = 0u;
		// Writes the drawn value again.
		bool back = false;
	};

	struct ScriptStep {
		StepKind kind = StepKind::eDraw;
		Vector<ScriptMove> moves {};
	};

	/** Holds the scene scatter pipeline back while `blocked`. */
	class LatePipelineSource final :
		public PipelineSource {
	public:
		explicit LatePipelineSource(ref<PipelineSource> inner_) :
			inner(inner_) {}

	public:
		ref<PipelineSource> inner;
		std::atomic<u32> scatter { PipelineHandle {}.index };
		bool blocked = false;

	public:
		[[nodiscard]] PipelineHandle prepare(ref<const PassPipelineDesc> desc_, const Urgency urgency_) override {
			const auto handle = inner.prepare(desc_, urgency_);
			if (desc_.effect != nullptr && desc_.effect->getName() == "sceneScatter") {
				scatter = handle.index;
			}
			return handle;
		}

		[[nodiscard]] u64 driverCreates() const noexcept override {
			return inner.driverCreates();
		}

		[[nodiscard]] u32 inflight() const noexcept override {
			return inner.inflight();
		}

		[[nodiscard]] nmpt<const accel::AccelerationPipeline> resolve(const PipelineHandle handle_) const noexcept override {
			if (blocked && handle_.index == scatter) {
				return nullptr;
			}

			return inner.resolve(handle_);
		}
	};

	class TableReadBlock final :
		public EffectBlock {
	public:
		[[nodiscard]] StringView name() const noexcept override {
			return "tableRead";
		}

		void declare(ref<BlockBuilder> builder_) const override {
			builder_.provides(feature("sceneView"));

			const auto table = builder_.import(
				"table",
				bufferDesc(importedBytes),
				RestingState { vk::ImageLayout::eUndefined, Access::eTransferDst }
			);
			const auto copy = builder_.resource(
				"tableCopy",
				bufferDesc(importedBytes),
				Lifetime::eTransient,
				Unwritten::eClear
			);
			builder_.pass(
				"copy",
				BodyFactory { [table, copy] {
					return makeBody<LambdaBody>(
						[table, copy](ref<PassContext> ctx_) { ctx_.commands().copyBuffer(table, copy, importedBytes); }
					);
				} }
			)
				.kind(PassKind::eTransfer)
				.reads(table, Access::eTransferSrc)
				.writes(copy, Access::eTransferDst);
			static_cast<void>(builder_.readback(copy));
		}
	};
}

namespace hg::test {
	class GpuSceneTables :
		public TableReadback<ExecutorGpu> {
	public:
		Arc<RetireQueue> queue = make_smr<RetireQueue>();

	public:
		void TearDown() override {
			queue->drain();
			ExecutorGpu::TearDown();
		}

		[[nodiscard]] Vector<u32> readImport(ref<GraphRenderer> renderer_, ref<const TableUpload> table_, const u32 slot_, const u64 frame_) {
			auto imports = ImportMap {};
			imports.emplace(
				"table",
				ImportedResource {
					DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { table_.buffer }, .size = table_.size },
					table_.generation
				}
			);

			auto result = FrameResult {};
			auto settled = false;
			for (auto attempt = 0uz; attempt < ReadbackProbe::maxFrames; ++attempt) {
				device()->graphicsQueue()->extract();
				const auto idleBefore = renderer_.inflightCompiles() == 0uL;
				const auto compilesBefore = renderer_.counters().compiles;
				awaitOnFiber(
					[&] {
						result = renderer_.frame(
							FrameTarget { .key = targetKey, .extent = extentOf(64uL), .slot = slot_ },
							FeatureSet { feature("sceneView") },
							Settings { .hash = 0uLL },
							frame_,
							SwitchState {},
							imports,
							FrameSync {}
						);
					}
				);
				if (idleBefore && renderer_.inflightCompiles() == 0uL && compilesBefore == renderer_.counters().compiles) {
					settled = true;
					break;
				}

				for (const auto& entry : result.readbacks) {
					awaitOnFiber([&] { renderer_.vkTimeline().waitable(entry.value)->wait(); });
					entry.ring->release(entry.slot);
				}

				std::this_thread::yield();
			}

			auto words = Vector<u32> {};
			if (not settled) {
				ADD_FAILURE() << "The renderer did not settle within the frame limit.";
				return words;
			}

			EXPECT_TRUE(result.rendered);
			EXPECT_EQ(result.readbacks.size(), 1uz);
			for (const auto& entry : result.readbacks) {
				awaitOnFiber([&] { renderer_.vkTimeline().waitable(entry.value)->wait(); });
				const auto bytes = entry.ring->read(entry.slot);
				words.resize(bytes.size() / sizeof(u32));
				std::memcpy(words.data(), bytes.data(), words.size() * sizeof(u32));
				entry.ring->release(entry.slot);
			}
			return words;
		}
	};

	TEST_F(GpuSceneTables, UploadsDirtyRecords) {
		auto tables = gpuScene::GpuSceneTables { queue, device(), budget };
		auto ids = Vector<InstanceId> {};
		allocateUpTo(tables, ids, 4uLL);
		expectInstances(frame(tables), ids);

		auto changed = refsOf(ids[2]);
		changed.materialBase = 99u;
		tables.write(ids[2], transformOf(ids[2]), changed);
		auto uploads = tables.takeUploads();
		ASSERT_EQ(uploads.tables.size(), static_cast<std::size_t>(sceneTableCount));
		EXPECT_TRUE(uploads.tables[at(SceneTable::eInstanceTransform)].regions.empty());
		EXPECT_TRUE(uploads.moves.empty());
		ASSERT_EQ(uploads.tables[at(SceneTable::eInstanceRefs)].regions.size(), 1uz);
		EXPECT_EQ(uploads.tables[at(SceneTable::eInstanceRefs)].regions[0].size, sizeof(InstanceRefs));

		const auto words = run(uploads);
		tables.accept(std::move(uploads));
		const auto got = recordAt<InstanceRefs>(words[at(SceneTable::eInstanceRefs)], ids[2].index);
		EXPECT_TRUE(sameBytes(got, changed));
	}

	TEST_F(GpuSceneTables, GrowthKeepsContent) {
		auto tables = gpuScene::GpuSceneTables { queue, device(), budget };
		auto ids = Vector<InstanceId> {};
		allocateUpTo(tables, ids, initialInstances);
		std::ignore = frame(tables);

		allocateUpTo(tables, ids, initialInstances + 1u);
		auto uploads = tables.takeUploads();
		const auto& refs = uploads.tables[at(SceneTable::eInstanceRefs)];
		EXPECT_EQ(refs.copySize, initialInstances * sizeof(InstanceRefs));
		ASSERT_EQ(refs.regions.size(), 1uz);
		EXPECT_EQ(refs.regions[0].size, sizeof(InstanceRefs));

		const auto words = run(uploads);
		tables.accept(std::move(uploads));
		expectInstances(words, ids);
	}

	TEST_F(GpuSceneTables, TwoGrowthsBeforeOneFrame) {
		auto tables = gpuScene::GpuSceneTables { queue, device(), budget };
		auto ids = Vector<InstanceId> {};
		allocateUpTo(tables, ids, initialInstances);
		std::ignore = frame(tables);

		allocateUpTo(tables, ids, 300uLL);
		tables.requeue(tables.takeUploads());
		allocateUpTo(tables, ids, 600uLL);
		auto uploads = tables.takeUploads();
		EXPECT_EQ(uploads.tables[at(SceneTable::eInstanceRefs)].copySize, initialInstances * sizeof(InstanceRefs));

		const auto words = run(uploads);
		tables.accept(std::move(uploads));
		expectInstances(words, ids);
	}

	TEST_F(GpuSceneTables, DroppedGrowthFrameIsRepeated) {
		auto tables = gpuScene::GpuSceneTables { queue, device(), budget };
		auto ids = Vector<InstanceId> {};
		allocateUpTo(tables, ids, initialInstances);
		std::ignore = frame(tables);

		allocateUpTo(tables, ids, initialInstances + 1u);
		auto dropped = tables.takeUploads();
		const auto copySize = dropped.tables[at(SceneTable::eInstanceRefs)].copySize;
		const auto fillSize = dropped.tables[at(SceneTable::eInstanceRefs)].fillSize;
		const auto regions = dropped.tables[at(SceneTable::eInstanceRefs)].regions.size();
		tables.requeue(std::move(dropped));

		auto uploads = tables.takeUploads();
		EXPECT_EQ(uploads.tables[at(SceneTable::eInstanceRefs)].copySize, copySize);
		EXPECT_EQ(uploads.tables[at(SceneTable::eInstanceRefs)].fillSize, fillSize);
		EXPECT_EQ(uploads.tables[at(SceneTable::eInstanceRefs)].regions.size(), regions);

		const auto words = run(uploads);
		tables.accept(std::move(uploads));
		expectInstances(words, ids);
	}

	TEST_F(GpuSceneTables, RemovalLandsWhileTheTablesCannotGrow) {
		auto tables = gpuScene::GpuSceneTables { queue, device(), budget };
		auto ids = Vector<InstanceId> {};
		allocateUpTo(tables, ids, initialInstances);
		std::ignore = frame(tables);

		// freed after the allocation, so the new instance needs a new slot
		allocateUpTo(tables, ids, initialInstances + 1u);
		tables.free(ids[1]);
		auto uploads = tables.takeUploads([](const u64, ref<const TableShape>) -> Opt<Buffer> { return None; });
		ASSERT_TRUE(uploads.tables[at(SceneTable::eInstanceRefs)].skipped);

		const auto words = run(uploads);
		tables.accept(std::move(uploads));
		const auto& refs = words[at(SceneTable::eInstanceRefs)];
		EXPECT_TRUE(sameBytes(recordAt<InstanceRefs>(refs, ids[1].index), InstanceRefs {}));
		EXPECT_TRUE(sameBytes(recordAt<InstanceRefs>(refs, ids[2].index), refsOf(ids[2])));
	}

	TEST_F(GpuSceneTables, FreshRecordsAreZero) {
		auto tables = gpuScene::GpuSceneTables { queue, device(), budget };
		auto ids = Vector<InstanceId> {};
		allocateUpTo(tables, ids, initialInstances);
		std::ignore = frame(tables);

		allocateUpTo(tables, ids, initialInstances + 1u);
		tables.write(ids.back(), InstanceTransform {}, InstanceRefs {});
		auto uploads = tables.takeUploads();

		for (const auto table : instanceTables) {
			EXPECT_GT(uploads.tables[at(table)].fillSize, 0uLL);
			const auto& upload = uploads.tables[at(table)];
			EXPECT_EQ(upload.fillSize, upload.size - upload.copySize);
		}

		// Fresh device memory is often zero already, so poison what the fill has to clear.
		auto poison = uploads;
		poison.moves.clear();
		for (auto& upload : poison.tables) {
			upload.regions.clear();
			upload.bytes.clear();
			if (upload.fillSize > 0uLL) {
				upload.regions.push_back({ .dstOffset = upload.copySize, .size = upload.fillSize });
				upload.bytes.resize(upload.fillSize, static_cast<decltype(upload.bytes)::value_type>(0xFF));
				upload.copySize = 0uLL;
				upload.fillSize = 0uLL;
			}
		}
		std::ignore = run(poison);

		const auto words = run(uploads);
		const auto serial = uploads.serial;
		tables.accept(std::move(uploads));

		const auto written = recordAt<InstanceRefs>(words[at(SceneTable::eInstanceRefs)], ids.back().index);
		EXPECT_EQ(written.layerMask, InstanceRefs {}.layerMask);
		for (const auto table : instanceTables) {
			const auto& got = words[at(table)];
			const auto stride = table == SceneTable::eInstanceRefs ? sizeof(InstanceRefs) :
				table == SceneTable::eInstanceStamps ? sizeof(u32) : sizeof(InstanceTransform);
			const auto first = (ids.back().index + 1uz) * stride / sizeof(u32);
			ASSERT_GT(got.size(), first);
			EXPECT_TRUE(std::ranges::all_of(got | std::views::drop(first), [](const u32 word_) { return word_ == 0u; }));
		}
		// spawns are stamped with the serial of their take
		EXPECT_EQ(words[at(SceneTable::eInstanceStamps)][ids.back().index], serial);
	}

	TEST_F(GpuSceneTables, GrowthChangesOnlyImportGeneration) {
		auto registry = BlockRegistry {};
		ASSERT_TRUE(registry.add(make_uptr<TableReadBlock>()).has_value());
		auto source = NoInterfaces {};
		auto renderer = GraphRenderer { Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source };

		auto tables = gpuScene::GpuSceneTables { queue, device(), budget };
		auto ids = Vector<InstanceId> {};
		allocateUpTo(tables, ids, initialInstances);
		auto first = tables.takeUploads();
		std::ignore = run(first);
		const auto before = first.tables[at(SceneTable::eInstanceRefs)];
		tables.accept(std::move(first));
		std::ignore = readImport(renderer, before, 0uL, 0uLL);
		const auto compiles = renderer.counters().compiles;

		allocateUpTo(tables, ids, initialInstances + 1u);
		auto changed = refsOf(ids[0]);
		changed.materialBase += 1000u;
		tables.write(ids[0], transformOf(ids[0]), changed);
		auto second = tables.takeUploads();
		std::ignore = run(second);
		const auto after = second.tables[at(SceneTable::eInstanceRefs)];
		tables.accept(std::move(second));
		const auto words = readImport(renderer, after, 1uL, 1uLL);

		EXPECT_NE(after.generation, before.generation);
		EXPECT_EQ(tables.generation(SceneTable::eInstanceRefs), after.generation);
		EXPECT_EQ(renderer.counters().compiles, compiles);
		ASSERT_EQ(words.size(), importedBytes / sizeof(u32));
		EXPECT_TRUE(sameBytes(recordAt<InstanceRefs>(words, ids[0].index), changed));
	}

	TEST_F(GpuSceneTables, GrowthKeepsOldBufferForFrameInFlight) {
		// no GPU work uses these tables: a lost deferral ends the test before any command buffer can read freed memory
		{
			auto probe = gpuScene::GpuSceneTables { queue, device(), budget };
			auto probeIds = Vector<InstanceId> {};
			allocateUpTo(probe, probeIds, initialInstances);
			probe.accept(probe.takeUploads());
			const auto deferred = queue->deferred();
			const auto ran = queue->ran();
			allocateUpTo(probe, probeIds, initialInstances + 1u);
			probe.accept(probe.takeUploads());
			ASSERT_GT(queue->deferred(), deferred);
			queue->extract([] { return 1uLL; }, 0uLL);
			ASSERT_EQ(queue->ran(), ran);
			queue->drain();
		}

		auto tables = gpuScene::GpuSceneTables { queue, device(), budget };
		auto ids = Vector<InstanceId> {};
		allocateUpTo(tables, ids, initialInstances);
		auto first = tables.takeUploads();
		std::ignore = run(first);
		const auto before = first.tables[at(SceneTable::eInstanceRefs)];
		tables.accept(std::move(first));
		queue->drain();

		const auto vkDevice = device()->vkDevice();
		auto readback = make_uptr<HostBuffer>(device(), importedBytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
		const auto pool = vkDevice.createCommandPool(vk::CommandPoolCreateInfo { {}, device()->graphicsQueue()->familyIdx() });
		const auto commands = vkDevice.allocateCommandBuffers(vk::CommandBufferAllocateInfo { pool, vk::CommandBufferLevel::ePrimary, 1u }).front();
		const auto fence = vkDevice.createFence({});

		commands.begin(vk::CommandBufferBeginInfo { vk::CommandBufferUsageFlagBits::eOneTimeSubmit });
		commands.copyBuffer(vk::Buffer { before.buffer }, vk::Buffer { readback->buffer.buffer }, vk::BufferCopy { 0uLL, 0uLL, importedBytes });
		const auto toHost = vk::MemoryBarrier2 {
			vk::PipelineStageFlagBits2::eCopy, vk::AccessFlagBits2::eTransferWrite,
			vk::PipelineStageFlagBits2::eHost, vk::AccessFlagBits2::eHostRead
		};
		commands.pipelineBarrier2(vk::DependencyInfo { {}, 1uL, &toHost });
		commands.end();

		// no ASSERT below: the gate releases on every exit, the handles are destroyed at the end
		auto hold = HostGate { device(), validation() };
		const auto frameId = queue->begin();
		const auto wait = vk::SemaphoreSubmitInfo { hold.semaphore, 0uLL, vk::PipelineStageFlagBits2::eAllCommands };
		const auto submitted = vk::CommandBufferSubmitInfo { commands };
		{
			concurrent::SpinLock submit { device()->graphicsQueue()->submitMutex() };
			(void)device()->graphicsQueue()->vkQueue().submit2(vk::SubmitInfo2 { {}, 1uL, &wait, 1uL, &submitted }, fence);
		}
		queue->end(frameId);

		const auto retire = [&] {
			queue->extract([] { return 1uLL; }, vkDevice.getFenceStatus(fence) == vk::Result::eSuccess ? 1uLL : 0uLL);
		};

		allocateUpTo(tables, ids, initialInstances + 1u);
		auto changed = refsOf(ids[0]);
		changed.materialBase += 1000u;
		tables.write(ids[0], transformOf(ids[0]), changed);
		auto uploads = tables.takeUploads();
		const auto deferred = queue->deferred();
		const auto ran = queue->ran();

		// the upload may queue behind the held read, so the gate opens before its wait
		const auto words = run(
			uploads,
			[&] {
				tables.accept(auto { uploads });
				retire();
				EXPECT_GT(queue->deferred(), deferred);
				EXPECT_EQ(queue->ran(), ran);
				hold.release();
			}
		);

		if (vkDevice.waitForFences(fence, true, 1'000'000'000uLL) != vk::Result::eSuccess) {
			// the copy may still run: leak the fence, the pool and its target instead of destroying them in use
			std::ignore = readback.release();
			FAIL() << "The held copy did not finish";
		}

		retire();
		EXPECT_EQ(queue->ran() - ran, queue->deferred() - deferred);

		EXPECT_TRUE(sameBytes(recordAt<InstanceRefs>(readback->words(), ids[0].index), refsOf(ids[0])));
		EXPECT_TRUE(sameBytes(recordAt<InstanceRefs>(words[at(SceneTable::eInstanceRefs)], ids[0].index), changed));
		expectInstances(words, std::span { ids }.subspan(1uz));
		EXPECT_TRUE(validation().messages().empty());

		vkDevice.destroyFence(fence);
		vkDevice.destroyCommandPool(pool);
	}

	TEST_F(GpuSceneTables, EscapedInstancesReadBack) {
		auto tables = gpuScene::GpuSceneTables { queue, device(), budget };
		auto ids = Vector<InstanceId> {};
		allocateUpTo(tables, ids, 4uLL);
		tables.markEscaped(ids[1]);
		tables.markEscaped(ids[3]);
		const auto words = frame(tables);

		const auto& escaped = words[at(SceneTable::eEscapedInstances)];
		ASSERT_GE(escaped.size(), 2uz);
		EXPECT_EQ(escaped[0], ids[1].index);
		EXPECT_EQ(escaped[1], ids[3].index);
		const auto counts = recordAt<gpuScene::SceneCounts>(words[at(SceneTable::eSceneCounts)], 0uLL);
		EXPECT_EQ(counts.escapedCount, 2u);
		EXPECT_EQ(counts.escapedHighWater, 2u);
		for (auto idx = 0uz; idx < ids.size(); ++idx) {
			const auto refs = recordAt<InstanceRefs>(words[at(SceneTable::eInstanceRefs)], ids[idx].index);
			EXPECT_EQ((refs.flags & static_cast<u32>(InstanceFlag::eEscaped)) != 0u, idx % 2uz == 1uz);
		}
	}

	TEST_F(GpuSceneTables, ShrunkEscapeListKeepsRunsInside) {
		auto tables = gpuScene::GpuSceneTables { queue, device(), budget };
		auto ids = Vector<InstanceId> {};
		allocateUpTo(tables, ids, initialInstances + 1u);
		for (const auto id : ids) {
			tables.markEscaped(id);
		}
		for (const auto id : ids) {
			tables.free(id);
		}

		auto uploads = tables.takeUploads();
		for (const auto& upload : uploads.tables) {
			for (const auto& region : upload.regions) {
				EXPECT_LE(region.dstOffset + region.size, upload.size);
			}
		}
		std::ignore = run(uploads);
		tables.accept(std::move(uploads));
	}

	TEST_F(GpuSceneTables, SceneCountsReadBack) {
		auto tables = gpuScene::GpuSceneTables { queue, device(), budget };
		auto ids = Vector<InstanceId> {};
		allocateUpTo(tables, ids, 5uLL);
		const auto centres = std::array<math::fvec3, 3> {};
		auto members = std::array<InstanceId, 3> {};
		ASSERT_TRUE(tables.allocateGroup(math::ivec3 { 0 }, true, centres, members).has_value());
		ASSERT_TRUE(tables.setCullClass(2u, CullClass { .maxDistance = 10.F }));
		tables.free(ids[0]);
		const auto words = frame(tables);

		const auto counts = recordAt<gpuScene::SceneCounts>(words[at(SceneTable::eSceneCounts)], 0uLL);
		const auto stats = tables.stats();
		EXPECT_EQ(counts.instanceCount, stats.instanceCount);
		EXPECT_EQ(counts.instanceHighWater, stats.instanceHighWater);
		EXPECT_EQ(counts.blockCount, stats.blockCount);
		EXPECT_EQ(counts.blockHighWater, stats.blockHighWater);
		EXPECT_EQ(counts.instanceCount, 7u);
		EXPECT_EQ(counts.cullClassCount, 1u);
		EXPECT_EQ(counts.cullClassHighWater, 3u);
		EXPECT_EQ(recordAt<CullClass>(words[at(SceneTable::eCullClasses)], 2uLL).maxDistance, 10.F);
	}

	TEST_F(GpuSceneTables, DeviceTablesReadBack) {
		auto tables = GeometryTables { queue, device() };
		const auto sections = std::array { IndexRange { 0u, 3u }, IndexRange { 3u, 6u } };
		const auto desc = GeometryDesc {
			.localSphere = math::fvec4 { 0.F, 0.F, 0.F, 1.F },
			.localMin = math::fvec3 { -1.F },
			.localMax = math::fvec3 { 1.F },
			.vertexOffset = 4u,
			.sections = sections
		};
		const auto limits = PoolLimits { .vertexCount = 1000uLL, .indexCount = 1000uLL };
		const auto first = tables.add(desc, limits);
		const auto second = tables.add(desc, limits);
		ASSERT_TRUE(first.has_value() && second.has_value());
		ASSERT_EQ(second->index % 2u, 1u);
		ASSERT_TRUE(tables.setCullClass(*second, 7u));

		auto uploads = tables.takeUploads();
		ASSERT_EQ(uploads.size(), static_cast<std::size_t>(deviceTableCount));
		const auto words = run(uploads);
		tables.accept(std::move(uploads));

		expectMirrored(std::span { words[static_cast<u32>(DeviceTable::eEntries)] }, tables.entries());
		expectMirrored(std::span { words[static_cast<u32>(DeviceTable::eSections)] }, tables.sections());
		expectMirrored(std::span { words[static_cast<u32>(DeviceTable::eCullClasses)] }, tables.cullClasses());
		expectMirrored(std::span { words[static_cast<u32>(DeviceTable::eMaterialSlots)] }, tables.materialSlots());
	}

	TEST_F(GpuSceneTables, ScatterMovesCurrentToPrevious) {
		auto tables = gpuScene::GpuSceneTables { queue, device(), budget };
		auto ids = Vector<InstanceId> {};
		allocateUpTo(tables, ids, 4uLL);
		auto first = tables.takeUploads();
		const auto firstSerial = static_cast<u32>(first.serial);
		std::ignore = run(first);
		tables.accept(std::move(first));

		const auto moved = movedOf(ids[1], 1.F);
		tables.write(ids[1], moved, refsOf(ids[1]));
		auto uploads = tables.takeUploads();
		ASSERT_EQ(uploads.moves.size(), 1uz);
		const auto serial = static_cast<u32>(uploads.serial);
		const auto words = run(uploads);
		tables.accept(std::move(uploads));

		expectMotion(words, ids[1].index, moved, transformOf(ids[1]), serial);
		expectMotion(words, ids[0].index, transformOf(ids[0]), transformOf(ids[0]), firstSerial);
		expectMotion(words, ids[2].index, transformOf(ids[2]), transformOf(ids[2]), firstSerial);
	}

	TEST_F(GpuSceneTables, DiscontinuityWritesBothTables) {
		auto tables = gpuScene::GpuSceneTables { queue, device(), budget };
		auto ids = Vector<InstanceId> {};
		allocateUpTo(tables, ids, 4uLL);
		auto first = tables.takeUploads();
		const auto firstSerial = static_cast<u32>(first.serial);
		std::ignore = run(first);
		tables.accept(std::move(first));

		const auto moved = movedOf(ids[1], 1.F);
		tables.write(ids[1], moved, refsOf(ids[1]), InstanceMotion::eDiscontinuous);
		auto uploads = tables.takeUploads();
		ASSERT_EQ(uploads.moves.size(), 1uz);
		const auto serial = static_cast<u32>(uploads.serial);
		const auto words = run(uploads);
		tables.accept(std::move(uploads));

		expectMotion(words, ids[1].index, moved, moved, serial);
		expectMotion(words, ids[0].index, transformOf(ids[0]), transformOf(ids[0]), firstSerial);
		expectMotion(words, ids[2].index, transformOf(ids[2]), transformOf(ids[2]), firstSerial);
	}

	TEST_F(GpuSceneTables, ScatterOfMoreThanOneArenaChunk) {
		constexpr auto moveCount = 2000uz;
		auto tables = gpuScene::GpuSceneTables { queue, device(), budget };
		auto ids = Vector<InstanceId> {};
		allocateUpTo(tables, ids, moveCount + 1uz);
		auto first = tables.takeUploads();
		const auto firstSerial = static_cast<u32>(first.serial);
		std::ignore = run(first);
		tables.accept(std::move(first));

		for (auto idx = 0uz; idx < moveCount; ++idx) {
			tables.write(ids[idx], movedOf(ids[idx], 1.F), refsOf(ids[idx]));
		}
		auto uploads = tables.takeUploads();
		ASSERT_EQ(uploads.moves.size(), moveCount);
		const auto serial = static_cast<u32>(uploads.serial);
		const auto words = run(uploads);
		tables.accept(std::move(uploads));

		for (auto idx = 0uz; idx < moveCount; ++idx) {
			ASSERT_NO_FATAL_FAILURE(
				expectMotion(words, ids[idx].index, movedOf(ids[idx], 1.F), transformOf(ids[idx]), serial)
			);
		}
		expectMotion(words, ids.back().index, transformOf(ids.back()), transformOf(ids.back()), firstSerial);
	}

	TEST_F(GpuSceneTables, ScatterOfSeveralDispatches) {
		constexpr auto moveCount = 150uz;
		auto tables = gpuScene::GpuSceneTables { queue, device(), budget };
		auto ids = Vector<InstanceId> {};
		allocateUpTo(tables, ids, moveCount + 1uz);
		auto first = tables.takeUploads();
		const auto firstSerial = static_cast<u32>(first.serial);
		std::ignore = run(first);
		tables.accept(std::move(first));

		for (auto idx = 0uz; idx < moveCount; ++idx) {
			tables.write(ids[idx], movedOf(ids[idx], 1.F), refsOf(ids[idx]));
		}
		auto inputs = engine::render::graph::SceneTableInputs { .scene = tables.takeUploads(), .geometry = {} };
		inputs.entriesPerDispatch = 64u;
		ASSERT_EQ(inputs.scene.moves.size(), moveCount);
		const auto serial = static_cast<u32>(inputs.scene.serial);
		const auto words = run(inputs);
		tables.accept(std::move(inputs.scene));

		for (auto idx = 0uz; idx < moveCount; ++idx) {
			ASSERT_NO_FATAL_FAILURE(
				expectMotion(words, ids[idx].index, movedOf(ids[idx], 1.F), transformOf(ids[idx]), serial)
			);
		}
		expectMotion(words, ids.back().index, transformOf(ids.back()), transformOf(ids.back()), firstSerial);
	}

	// Covers the plain copy path of long spawn runs: the scatter is never dispatched.
	TEST_F(GpuSceneTables, LongSpawnRunReadsBackInBothTables) {
		auto tables = gpuScene::GpuSceneTables { queue, device(), budget };
		auto ids = Vector<InstanceId> {};
		allocateUpTo(tables, ids, 100uLL);
		auto uploads = tables.takeUploads();
		ASSERT_TRUE(uploads.moves.empty());
		const auto serial = static_cast<u32>(uploads.serial);
		const auto words = run(uploads);
		tables.accept(std::move(uploads));

		for (const auto id : ids) {
			ASSERT_NO_FATAL_FAILURE(expectMotion(words, id.index, transformOf(id), transformOf(id), serial));
		}
		// The next slot is inside the capacity and was never allocated.
		auto zero = InstanceTransform {};
		std::memset(&zero, 0, sizeof(zero));
		expectMotion(words, ids.back().index + 1u, zero, zero, 0u);
	}

	TEST_F(GpuSceneTables, ScatterAfterGrowthInTheSameFrame) {
		auto tables = gpuScene::GpuSceneTables { queue, device(), budget };
		auto ids = Vector<InstanceId> {};
		allocateUpTo(tables, ids, initialInstances);
		auto first = tables.takeUploads();
		const auto firstSerial = static_cast<u32>(first.serial);
		std::ignore = run(first);
		tables.accept(std::move(first));

		const auto before = movedOf(ids[1], 1.F);
		tables.write(ids[1], before, refsOf(ids[1]));
		std::ignore = frame(tables);

		const auto after = movedOf(ids[1], 2.F);
		tables.write(ids[1], after, refsOf(ids[1]));
		allocateUpTo(tables, ids, initialInstances + 1u);
		auto uploads = tables.takeUploads();
		ASSERT_EQ(uploads.moves.size(), 2uz);
		EXPECT_GT(uploads.tables[at(SceneTable::eInstanceTransform)].copySize, 0uLL);
		const auto serial = static_cast<u32>(uploads.serial);
		const auto words = run(uploads);
		tables.accept(std::move(uploads));

		expectMotion(words, ids[1].index, after, before, serial);
		expectMotion(words, ids.back().index, transformOf(ids.back()), transformOf(ids.back()), serial);
		expectMotion(words, ids[0].index, transformOf(ids[0]), transformOf(ids[0]), firstSerial);
		expectMotion(words, ids[2].index, transformOf(ids[2]), transformOf(ids[2]), firstSerial);
	}

	TEST_F(GpuSceneTables, PreviousRecordMatchesTheModel) {
		auto tables = gpuScene::GpuSceneTables { queue, device(), modelBudget };
		playScript(
			tables,
			*queue,
			[&](mref<SceneUploads> uploads_, ref<const Vector<ModelSlot>> model_, const size_t step_) {
				const auto words = run(uploads_);
				tables.accept(std::move(uploads_));
				expectModel(words, model_, step_);
			}
		);
		ASSERT_FALSE(HasFailure());
	}

	TEST_F(GpuSceneTables, PreviousRecordMatchesWithFramesInFlight) {
		for (const auto limit : { 2uz, 3uz }) {
			SCOPED_TRACE(std::format("{} frames in flight", limit));
			auto tables = gpuScene::GpuSceneTables { queue, device(), modelBudget };
			// Destroyed before the tables: each entry waits for its frame.
			auto pending = std::deque<InFlight> {};
			auto reached = 0u;
			const auto readOldest = [&] {
				const auto& oldest = pending.front();
				const auto words = oldest.submission->read();
				ASSERT_NO_FATAL_FAILURE(expectModel(words, oldest.model, oldest.step));
				pending.pop_front();
			};

			ASSERT_NO_FATAL_FAILURE(
				playScript(
					tables,
					*queue,
					[&](mref<SceneUploads> uploads_, ref<const Vector<ModelSlot>> model_, const size_t step_) {
						if (pending.size() == limit) {
							++reached;
							ASSERT_NO_FATAL_FAILURE(readOldest());
							// no further submission after a failed frame
							ASSERT_FALSE(HasFailure());
						}

						pending.push_back(
							InFlight { submit(SceneTableInputs { .scene = uploads_, .geometry = {} }), model_, step_ }
						);
						tables.accept(std::move(uploads_));
					}
				)
			);

			ASSERT_FALSE(HasFailure());

			while (not pending.empty()) {
				ASSERT_NO_FATAL_FAILURE(readOldest());
			}
			EXPECT_GT(reached, 0u);
			ASSERT_FALSE(HasFailure());
		}
	}
}

/**/

namespace hg::test {
	/** The cube takes the first slot. */
	class EditorSceneBootTables :
		public TableReadback<gpu::EditorSceneBoot> {
	public:
		// Components outlive the system.
		uptr<StaticGeometryComponent> cube;
		uptr<StaticGeometryComponent> sphere;
		/* Set by the tests that add a third model */
		uptr<StaticGeometryComponent> extra;
		uptr<engine::render::RenderSceneSystem> system;

	private:
		/* Held so TearDown releases their views even after the models are gone */
		Vector<Arc<engine::graphics::MaterialResource>> _materials;

	protected:
		/* Set by openView, destroyed by TearDown before the system */
		uptr<FlatImage> target;
		uptr<graphics::scene::SceneView> view;
		sptr<SceneViewSource> viewSource;

		uptr<GraphRendererSpec> spec;
		uptr<LatePipelineSource> pipelines;
		uptr<GraphRenderer> renderer;

		ImportMap imports;
		ImportMap frameImports;
		Settings frameSettings;
		u64 frameNo = 0uLL;

	public:
		void TearDown() override {
			if (viewSource != nullptr) {
				device()->vkDevice().waitIdle();
				viewSource->settleUploads();
				renderer.reset();
				spec.reset();
				viewSource.reset();
				pipelines.reset();
				view.reset();
				target.reset();
			}
			gpu::releaseSparseViews(_materials, device()->vkDevice());
			_materials.clear();
			if (system != nullptr) {
				system->cleanup();
				system.reset();
			}
			extra.reset();
			sphere.reset();
			cube.reset();
			gpu::EditorSceneBoot::TearDown();
		}

		void build(const bool sphereUnderCube_ = false) {
			const auto cubeQuery = Heliogrim::assets().find<StaticGeometryAssetHandle>(editor::assets::meshes::default_cube_guid);
			const auto sphereQuery = Heliogrim::assets().find<StaticGeometryAssetHandle>(editor::assets::meshes::default_sphere_guid);
			const auto brdfQuery = Heliogrim::assets().find<GraphicsMaterialAssetHandle>(editor::assets::materials::default_brdf_guid);
			ASSERT_TRUE(static_cast<bool>(cubeQuery) && static_cast<bool>(sphereQuery) && static_cast<bool>(brdfQuery));

			const auto materials = AutoArray<ptr<const GraphicsMaterialAssetHandle>> { &brdfQuery.value };
			cube = make_uptr<StaticGeometryComponent>(ComponentGuid {}, CachedActorPointer {}, nullptr, cubeQuery.value, materials);
			sphere = make_uptr<StaticGeometryComponent>(
				ComponentGuid {},
				CachedActorPointer {},
				sphereUnderCube_ ? cube.get() : nullptr,
				sphereQuery.value,
				materials
			);

			auto next = sphere->getLocalTransform();
			next.setLocation(math::Location { 2.F, 0.F, 0.F });
			sphere->setLocalTransform(next);

			system = make_uptr<engine::render::RenderSceneSystem>();
			system->prepare();
			system->getRegistry().addTypeMapping<StaticGeometryComponent, gpuScene::StaticGeometryModel>();
			system->getRegistry().addTypeMapping<DirectionalLightComponent, graphics::scene::DirectionalLightModel>();
			system->getRegistry().addTypeMapping<SkyboxComponent, graphics::SkyboxModel>();

			sync([&] {
				for (const auto& component : { cube.get(), sphere.get() }) {
					const auto batch = std::array<ptr<SceneComponent>, 1uZ> { component };
					system->add(component->getMetaClass(), batch);
				}
			});
			system->getRegistry().forEach<gpuScene::StaticGeometryModel>(
				[&](ref<const gpuScene::StaticGeometryModel> model_) {
					if (model_.material(0uL) != nullptr) {
						_materials.push_back(clone(model_.material(0uL)));
					}
				}
			);
			ASSERT_FALSE(_materials.empty());
			ASSERT_NE(system->getGpuSceneTables(), nullptr);
			const auto pool = hg::engine::Graphics::get()->pool();
			ASSERT_NE(pool, nullptr);
			EXPECT_EQ(system->getGeometryTables().get(), std::addressof(pool->geometryTables()));
			ASSERT_EQ(system->getGpuSceneTables()->stats().instanceCount, 2u);
		}

		void sync(mref<std::function<void()>> action_) {
			awaitOnFiber(
				[&] {
					action_();
					system->update({});
				}
			);
		}

		/** The booted scene behind the scene view renderer. */
		void openView() {
			ASSERT_NO_FATAL_FAILURE(build());

			view = make_uptr<graphics::scene::SceneView>(nullptr, system.get());
			view->updateProjection(FixedCamera {}.projection);
			view->updateView(math::Location { 0.F, 0.F, -5.F }, math::Rotator {});

			target = make_uptr<FlatImage>(device(), std::array { 0.F, 0.F, 0.F, 0.F }, vk::Format::eB8G8R8A8Unorm, sceneSide);
			imports.emplace("target", ImportedResource { target->resource, contentSerial() });
			imports["target"].resource.views = target->views.get();

			viewSource = make_sptr<SceneViewSource>(device());
			const auto reader = ShaderReader { readShader };
			spec = make_uptr<GraphRendererSpec>(
				makeSceneViewRendererSpec("Editor-Viewport-Renderer", reader, sptr<SceneViewSource> { viewSource })
			);
			spec->blocks(registry);
			features = spec->features;
			pipelines = make_uptr<LatePipelineSource>(*source);
			renderer = make_uptr<GraphRenderer>(
				std::move(spec->shape),
				registry,
				GraphPolicy {},
				device(),
				*_scheduler,
				*source,
				pipelines.get()
			);
		}

		void inputs(const engine::render::RenderTargetKey targetKey_) {
			frameImports = imports;
			frameSettings = Settings {};
			auto request = engine::render::FrameRequest { .targetKey = targetKey_, .sceneView = view.get() };
			auto sync = FrameSync {};
			spec->inputs(request, frameImports, frameSettings, sync);
		}

		/** Frames until nothing is skipped, waits for compiles; an unanswered take may be drawn repeatedly. */
		[[nodiscard]] bool warmUp(const Opt<engine::render::RenderTargetKey> targetKey_ = None) {
			return pump(*renderer, ++frameNo, frameImports, frameSettings, noSync, 0uL, targetKey_);
		}

		[[nodiscard]] FrameResult drawOnce(const engine::render::RenderTargetKey targetKey_) {
			device()->graphicsQueue()->extract();
			auto result = FrameResult {};
			awaitOnFiber(
				[&] {
					result = renderer->frame(
						FrameTarget { .key = targetKey_, .extent = extentOf(64uL), .slot = 0uL },
						features,
						frameSettings,
						++frameNo,
						SwitchState {},
						frameImports,
						FrameSync {}
					);
				}
			);
			return result;
		}

		/** An empty take still reads every table back. */
		[[nodiscard]] Words readTables() {
			device()->vkDevice().waitIdle();
			return frame(*system->getGpuSceneTables());
		}

		[[nodiscard]] u32 slotOfCube(ref<const Words> words_) const {
			return recordAt<InstanceBlock>(words_[at(SceneTable::eInstanceBlocks)], 0uLL).first;
		}

		void expectMirrors(ref<const Words> words_) const {
			const auto components = std::array<ptr<const StaticGeometryComponent>, 2> { cube.get(), sphere.get() };
			for (auto idx = 0u; idx < components.size(); ++idx) {
				const auto slot = slotOfCube(words_) + idx;
				const auto transform = recordAt<InstanceTransform>(words_[at(SceneTable::eInstanceTransform)], slot);
				EXPECT_TRUE(sameBytes(transform, rowsOf(components[idx]->getUniverseMatrix()))) << "instance " << slot;

				auto expected = InstanceRefs {};
				expected.geometry = geometryOf(*components[idx]);
				expected.flags = static_cast<u32>(InstanceFlag::eVisible) |
					static_cast<u32>(InstanceFlag::eCastShadow) |
					static_cast<u32>(InstanceFlag::eUniformScale);
				const auto refs = recordAt<InstanceRefs>(words_[at(SceneTable::eInstanceRefs)], slot);
				EXPECT_TRUE(sameBytes(refs, expected)) << "instance " << slot;
			}
		}

		void moveCube() {
			sync([&] {
				auto next = cube->getLocalTransform();
				next.setLocation(math::Location { 1.F, 0.F, 0.F });
				cube->setLocalTransform(next);
			});
		}

		void remove(ref<const StaticGeometryComponent> component_) {
			sync([&] {
				const auto batch = std::array<ptr<const SceneComponent>, 1uZ> { std::addressof(component_) };
				system->remove(component_.getMetaClass(), batch);
			});
		}
	};

	TEST_F(EditorSceneBootTables, FillFromATestScene) {
		ASSERT_NO_FATAL_FAILURE(build());

		const auto words = frame(*system->getGpuSceneTables());

		const auto block = recordAt<InstanceBlock>(words[at(SceneTable::eInstanceBlocks)], 0uLL);
		EXPECT_EQ(block.count & 0x1FFu, 2u);
		EXPECT_EQ(block.flags, static_cast<u32>(BlockFlag::eNoBlockCull));

		const auto components = std::array<ptr<const StaticGeometryComponent>, 2> { cube.get(), sphere.get() };
		for (auto idx = 0u; idx < components.size(); ++idx) {
			const auto slot = block.first + idx;
			const auto transform = recordAt<InstanceTransform>(words[at(SceneTable::eInstanceTransform)], slot);
			EXPECT_TRUE(sameBytes(transform, rowsOf(components[idx]->getUniverseMatrix()))) << "instance " << slot;

			const auto refs = recordAt<InstanceRefs>(words[at(SceneTable::eInstanceRefs)], slot);
			EXPECT_NE(refs.geometry, GeometryId {});
			EXPECT_EQ(refs.geometry, geometryOf(*components[idx]));
			EXPECT_EQ(refs.materialBase, 0u);
			EXPECT_EQ(
				refs.flags,
				static_cast<u32>(InstanceFlag::eVisible) |
				static_cast<u32>(InstanceFlag::eCastShadow) |
				static_cast<u32>(InstanceFlag::eUniformScale)
			);
			EXPECT_EQ(refs.layerMask, defaultLayerMask);
		}
	}

	TEST_F(EditorSceneBootTables, GeometrySwapRewritesRefs) {
		ASSERT_NO_FATAL_FAILURE(build());
		static_cast<void>(frame(*system->getGpuSceneTables()));
		ASSERT_NE(geometryOf(*cube), geometryOf(*sphere));

		sync([&] { cube->setStaticGeometry(sphere->getStaticGeometry()); });
		const auto words = frame(*system->getGpuSceneTables());

		const auto& refs = words[at(SceneTable::eInstanceRefs)];
		EXPECT_EQ(recordAt<InstanceRefs>(refs, 0uLL).geometry, geometryOf(*sphere));
		EXPECT_EQ(recordAt<InstanceRefs>(refs, 1uLL).geometry, geometryOf(*sphere));
		EXPECT_EQ(recordAt<gpuScene::SceneCounts>(words[at(SceneTable::eSceneCounts)], 0uLL).instanceCount, 2u);
	}

	TEST_F(EditorSceneBootTables, MaterialSwapReadsBack) {
		ASSERT_NO_FATAL_FAILURE(build());
		auto& tables = *system->getGpuSceneTables();

		// Models still share the fallback material, so the swap goes through the seam on an instance of its own.
		const auto id = tables.allocateDynamic();
		ASSERT_TRUE(id.has_value());
		auto write = InstanceWrite { .geometry = geometryOf(*cube), .materialBase = 3u };
		writeInstance(tables, *id, write);
		auto words = frame(tables);
		EXPECT_EQ(recordAt<InstanceRefs>(words[at(SceneTable::eInstanceRefs)], id->index).materialBase, 3u);

		write.materialBase = 7u;
		writeInstance(tables, *id, write);
		words = frame(tables);
		EXPECT_EQ(recordAt<InstanceRefs>(words[at(SceneTable::eInstanceRefs)], id->index).materialBase, 7u);
	}

	TEST_F(EditorSceneBootTables, DestroyClearsVisible) {
		ASSERT_NO_FATAL_FAILURE(build());
		static_cast<void>(frame(*system->getGpuSceneTables()));

		remove(*sphere);
		const auto words = frame(*system->getGpuSceneTables());

		const auto& refs = words[at(SceneTable::eInstanceRefs)];
		EXPECT_NE(recordAt<InstanceRefs>(refs, 0uLL).flags & static_cast<u32>(InstanceFlag::eVisible), 0u);
		EXPECT_EQ(recordAt<InstanceRefs>(refs, 1uLL).flags, 0u);
		EXPECT_EQ(recordAt<InstanceBlock>(words[at(SceneTable::eInstanceBlocks)], 0uLL).count & 0x1FFu, 1u);
		const auto counts = recordAt<gpuScene::SceneCounts>(words[at(SceneTable::eSceneCounts)], 0uLL);
		EXPECT_EQ(counts.instanceCount, 1u);
		EXPECT_EQ(counts.blockCount, 1u);
	}

	TEST_F(EditorSceneBootTables, RemovalLeavesTheOtherRecord) {
		ASSERT_NO_FATAL_FAILURE(build());
		const auto before = frame(*system->getGpuSceneTables());

		remove(*cube);
		const auto after = frame(*system->getGpuSceneTables());

		EXPECT_EQ(recordAt<InstanceRefs>(after[at(SceneTable::eInstanceRefs)], 0uLL).flags, 0u);
		EXPECT_TRUE(
			sameBytes(
				recordAt<InstanceRefs>(after[at(SceneTable::eInstanceRefs)], 1uLL),
				recordAt<InstanceRefs>(before[at(SceneTable::eInstanceRefs)], 1uLL)
			)
		);
		EXPECT_TRUE(
			sameBytes(
				recordAt<InstanceTransform>(after[at(SceneTable::eInstanceTransform)], 1uLL),
				recordAt<InstanceTransform>(before[at(SceneTable::eInstanceTransform)], 1uLL)
			)
		);
	}

	TEST_F(EditorSceneBootTables, RepeatedUpdateUploadsNothing) {
		ASSERT_NO_FATAL_FAILURE(build());
		auto& tables = *system->getGpuSceneTables();

		auto first = tables.takeUploads();
		EXPECT_FALSE(first.tables[at(SceneTable::eInstanceRefs)].regions.empty());
		tables.accept(std::move(first));

		sync([] {});
		auto second = tables.takeUploads();
		EXPECT_TRUE(second.moves.empty());
		for (const auto& upload : second.tables) {
			EXPECT_TRUE(upload.regions.empty());
			EXPECT_TRUE(upload.bytes.empty());
			EXPECT_EQ(upload.copySize, 0uLL);
			EXPECT_EQ(upload.fillSize, 0uLL);
		}
		tables.accept(std::move(second));
	}

	TEST_F(EditorSceneBootTables, ParentMoveWritesTheChild) {
		ASSERT_NO_FATAL_FAILURE(build(true));
		auto words = frame(*system->getGpuSceneTables());
		const auto slot = slotOfCube(words) + 1u;
		const auto before = recordAt<InstanceTransform>(words[at(SceneTable::eInstanceTransform)], slot);

		moveCube();
		words = frame(*system->getGpuSceneTables());

		const auto after = recordAt<InstanceTransform>(words[at(SceneTable::eInstanceTransform)], slot);
		EXPECT_FALSE(sameBytes(after, before));
		EXPECT_TRUE(sameBytes(after, rowsOf(sphere->getUniverseMatrix())));
	}

	TEST_F(EditorSceneBootTables, MeshReloadRewritesRefs) {
		using Cow = engine::resource::CopyOnWriteResource<StaticGeometryResource::value_type>;

		ASSERT_NO_FATAL_FAILURE(build());
		auto words = frame(*system->getGpuSceneTables());
		const auto slot = slotOfCube(words);
		const auto cubeBefore = recordAt<InstanceRefs>(words[at(SceneTable::eInstanceRefs)], slot);
		const auto sphereBefore = recordAt<InstanceRefs>(words[at(SceneTable::eInstanceRefs)], slot + 1u);

		auto geometry = smr<StaticGeometryResource> {};
		system->getRegistry().forEach<gpuScene::StaticGeometryModel>(
			[&](ref<const gpuScene::StaticGeometryModel> model_) {
				if (model_.geometryAsset()->getAssetGuid() == editor::assets::meshes::default_cube_guid) {
					geometry = clone(model_.geometryResource());
				}
			}
		);
		ASSERT_NE(geometry.get(), nullptr);
		auto* const cow = Cast<Cow>(geometry.get());
		ASSERT_NE(cow, nullptr);
		const auto versionBefore = cow->version();

		/* Reload through the cache: same identity, a staged value. */
		const auto assetRef = cube->getStaticGeometry().getAssetRef();
		const auto asset = static_cast<ptr<const engine::assets::StaticGeometry>>(std::addressof(*assetRef));
		const auto base = engine::ResourceManager::get()->loader()
			.selectLoader(engine::assets::StaticGeometry::typeId, nullptr);
		auto* const loader = Cast<loader::StaticGeometryLoader>(base.get());
		ASSERT_NE(loader, nullptr);
		loader->cache.invalidate(editor::assets::meshes::default_cube_guid);
		awaitOnFiber([&] { static_cast<void>(engine::ResourceManager::get()->loader().load(asset, nullptr)); });

		device()->graphicsQueue()->extract();
		ASSERT_EQ(cow->version(), versionBefore + 1uLL);
		sync([] {});
		words = frame(*system->getGpuSceneTables());

		auto expected = cubeBefore;
		expected.geometry = geometryOf(*cube);
		ASSERT_NE(expected.geometry, cubeBefore.geometry);
		EXPECT_TRUE(sameBytes(recordAt<InstanceRefs>(words[at(SceneTable::eInstanceRefs)], slot), expected));
		EXPECT_TRUE(sameBytes(recordAt<InstanceRefs>(words[at(SceneTable::eInstanceRefs)], slot + 1u), sphereBefore));
	}

	/* Never takes or renders: the full tables would grow every GPU buffer to the maximum. */
	TEST_F(EditorSceneBootTables, RefusedModelRecovers) {
		constexpr auto batch = 64uz * 256uz;

		ASSERT_NO_FATAL_FAILURE(build());
		auto& tables = *system->getGpuSceneTables();

		auto ids = Vector<InstanceId>(batch);
		const auto centres = Vector<math::fvec3>(batch);
		const auto first = tables.allocateGroup({}, true, centres, ids);
		ASSERT_TRUE(first.has_value());
		while (tables.allocateGroup({}, true, centres, ids).has_value()) {}
		ids.resize(256uz);
		const auto rest = std::span { centres }.first(ids.size());
		while (tables.allocateGroup({}, true, rest, ids).has_value()) {}
		while (tables.allocateDynamic().has_value()) {}

		const auto full = tables.stats();
		extra = make_uptr<StaticGeometryComponent>(
			ComponentGuid {},
			CachedActorPointer {},
			nullptr,
			cube->getStaticGeometry(),
			AutoArray<ptr<const GraphicsMaterialAssetHandle>> {}
		);
		sync([&] {
			const auto added = std::array<ptr<SceneComponent>, 1uZ> { extra.get() };
			system->add(extra->getMetaClass(), added);
		});
		EXPECT_EQ(tables.stats().instanceCount, full.instanceCount);
		EXPECT_EQ(tables.stats().refused, full.refused + 2u);

		sync([] {});
		EXPECT_EQ(tables.stats().refused, full.refused + 3u);

		tables.freeGroup(*first);
		for (auto i = 0u; i < 2u; ++i) {
			device()->vkDevice().waitIdle();
			device()->graphicsQueue()->extract();
		}
		sync([] {});
		EXPECT_EQ(tables.stats().instanceCount, full.instanceCount - batch + 1u);
		EXPECT_EQ(tables.stats().refused, full.refused + 3u);
	}

	TEST_F(EditorSceneBootTables, CleanupWithoutClearStartsEmptyTables) {
		ASSERT_NO_FATAL_FAILURE(build());

		system->cleanup();
		EXPECT_EQ(system->getGpuSceneTables(), nullptr);

		auto modelCount = 0u;
		system->getRegistry().forEach<gpuScene::StaticGeometryModel>([&](ref<const gpuScene::StaticGeometryModel> model_) {
			EXPECT_TRUE(model_.markedAsDeleted());
			++modelCount;
		});
		EXPECT_EQ(modelCount, 2u);

		system->prepare();
		ASSERT_NE(system->getGpuSceneTables(), nullptr);
		sync([] {});

		auto& tables = *system->getGpuSceneTables();
		EXPECT_EQ(tables.stats().instanceCount, 0u);
		EXPECT_EQ(tables.stats().blockCount, 0u);
		auto uploads = tables.takeUploads();
		EXPECT_TRUE(uploads.tables[at(SceneTable::eInstanceTransform)].regions.empty());
		EXPECT_TRUE(uploads.tables[at(SceneTable::eInstanceRefs)].regions.empty());
		EXPECT_TRUE(uploads.moves.empty());
		tables.accept(std::move(uploads));
	}

	TEST_F(EditorSceneBootTables, LatePipelineLosesNoMove) {
		ASSERT_NO_FATAL_FAILURE(openView());
		inputs(targetKey);
		ASSERT_TRUE(warmUp());
		spec->rendered(targetKey, FrameResult {});
		const auto drawn = viewSource->lastDrawnSerial(targetKey);
		ASSERT_NE(drawn, 0u);
		const auto before = rowsOf(cube->getUniverseMatrix());

		moveCube();
		const auto after = rowsOf(cube->getUniverseMatrix());
		ASSERT_FALSE(sameBytes(before, after));

		pipelines->blocked = true;
		for (auto attempt = 0u; attempt < 2u; ++attempt) {
			inputs(targetKey);
			// the second attempt is held back
			ASSERT_EQ(viewSource->tables()->scene.moves.size(), attempt == 0u ? 1uz : 0uz);
			const auto result = drawOnce(targetKey);
			ASSERT_TRUE(result.rendered);
			EXPECT_NE(result.skipped, 0u);
			spec->rendered(targetKey, FrameResult {});
			EXPECT_EQ(viewSource->lastDrawnSerial(targetKey), drawn);
		}

		pipelines->blocked = false;
		// the first frame with a pipeline is still held back, its accept ends that
		inputs(targetKey);
		EXPECT_TRUE(viewSource->tables()->scene.moves.empty());
		const auto held = drawOnce(targetKey);
		ASSERT_TRUE(held.rendered);
		EXPECT_EQ(held.skipped, 0u);
		spec->rendered(targetKey, FrameResult {});
		EXPECT_EQ(viewSource->lastDrawnSerial(targetKey), drawn);

		inputs(targetKey);
		ASSERT_EQ(viewSource->tables()->scene.moves.size(), 1uz);
		const auto serial = viewSource->tables()->scene.serial;
		EXPECT_NE(serial, drawn);
		const auto result = drawOnce(targetKey);
		ASSERT_TRUE(result.rendered);
		EXPECT_EQ(result.skipped, 0u);
		spec->rendered(targetKey, FrameResult {});
		EXPECT_EQ(viewSource->lastDrawnSerial(targetKey), serial);

		// Nothing is left to send, the serial stays.
		inputs(targetKey);
		EXPECT_TRUE(viewSource->tables()->scene.moves.empty());
		ASSERT_TRUE(warmUp());
		spec->rendered(targetKey, FrameResult {});
		EXPECT_EQ(viewSource->lastDrawnSerial(targetKey), serial);

		const auto words = readTables();
		expectMotion(words, slotOfCube(words), after, before, serial);
		EXPECT_TRUE(this->validation().messages().empty());
	}

	TEST_F(EditorSceneBootTables, SceneViewUploadsTheTables) {
		ASSERT_NO_FATAL_FAILURE(openView());
		inputs(targetKey);
		const auto serial = viewSource->tables()->scene.serial;
		ASSERT_NE(serial, 0u);
		ASSERT_TRUE(warmUp());
		spec->rendered(targetKey, FrameResult {});
		EXPECT_EQ(viewSource->lastDrawnSerial(targetKey), serial);

		expectMirrors(readTables());
		EXPECT_TRUE(this->validation().messages().empty());

		viewSource->release(targetKey);
		EXPECT_EQ(viewSource->lastDrawnSerial(targetKey), 0u);
	}

	TEST_F(EditorSceneBootTables, FailedFrameUploadsAgain) {
		ASSERT_NO_FATAL_FAILURE(openView());
		inputs(targetKey);
		const auto first = *viewSource->tables();
		ASSERT_FALSE(first.scene.moves.empty());
		spec->failed(targetKey);
		EXPECT_TRUE(viewSource->tables()->scene.moves.empty());
		EXPECT_EQ(viewSource->lastDrawnSerial(targetKey), 0u);

		inputs(targetKey);
		const auto& again = *viewSource->tables();
		const auto serial = again.scene.serial;
		ASSERT_NE(serial, 0u);
		ASSERT_EQ(again.scene.moves.size(), first.scene.moves.size());
		for (auto idx = 0uz; idx < first.scene.moves.size(); ++idx) {
			EXPECT_TRUE(sameBytes(again.scene.moves[idx], first.scene.moves[idx])) << "move " << idx;
		}
		ASSERT_EQ(again.scene.tables.size(), first.scene.tables.size());
		for (auto idx = 0uz; idx < first.scene.tables.size(); ++idx) {
			EXPECT_TRUE(std::ranges::equal(again.scene.tables[idx].bytes, first.scene.tables[idx].bytes)) << "table " << idx;
		}
		ASSERT_EQ(again.geometry.size(), first.geometry.size());
		for (auto idx = 0uz; idx < first.geometry.size(); ++idx) {
			EXPECT_TRUE(std::ranges::equal(again.geometry[idx].bytes, first.geometry[idx].bytes)) << "geometry " << idx;
		}
		EXPECT_EQ(viewSource->lastDrawnSerial(targetKey), serial);

		ASSERT_TRUE(warmUp());
		EXPECT_EQ(viewSource->lastDrawnSerial(targetKey), serial);
		spec->rendered(targetKey, FrameResult {});
		EXPECT_EQ(viewSource->lastDrawnSerial(targetKey), serial);

		expectMirrors(readTables());
		EXPECT_TRUE(this->validation().messages().empty());
	}

	TEST_F(EditorSceneBootTables, TwoTargetsShareOneScene) {
		ASSERT_NO_FATAL_FAILURE(openView());
		const auto keyA = targetKey;
		inputs(targetKey);
		ASSERT_TRUE(warmUp());
		spec->rendered(keyA, FrameResult {});
		const auto serialA = viewSource->lastDrawnSerial(keyA);
		ASSERT_NE(serialA, 0u);

		const auto keyB = engine::render::generate_render_target_key();
		EXPECT_EQ(viewSource->lastDrawnSerial(keyB), 0u);
		inputs(keyB);
		EXPECT_TRUE(viewSource->tables()->scene.moves.empty());
		for (const auto& table : viewSource->tables()->scene.tables) {
			EXPECT_TRUE(table.regions.empty());
		}
		ASSERT_TRUE(warmUp(keyB));
		spec->rendered(keyB, FrameResult {});
		// An empty take carries the serial the scene was last drawn with.
		EXPECT_EQ(viewSource->lastDrawnSerial(keyB), serialA);
		EXPECT_EQ(viewSource->lastDrawnSerial(keyA), serialA);

		moveCube();
		inputs(keyA);
		const auto result = drawOnce(keyA);
		ASSERT_TRUE(result.rendered);
		EXPECT_EQ(result.skipped, 0u);
		spec->rendered(keyA, FrameResult {});
		EXPECT_NE(viewSource->lastDrawnSerial(keyA), serialA);
		EXPECT_EQ(viewSource->lastDrawnSerial(keyB), serialA);

		expectMirrors(readTables());
		EXPECT_TRUE(this->validation().messages().empty());
	}

	TEST_F(EditorSceneBootTables, HeldTargetSendsNoSpawnsThenEverything) {
		ASSERT_NO_FATAL_FAILURE(openView());
		inputs(targetKey);
		ASSERT_TRUE(warmUp());
		spec->rendered(targetKey, FrameResult {});

		auto spawned = InstanceId {};
		sync([&] {
			auto& tables = *system->getGpuSceneTables();
			const auto id = tables.allocateDynamic();
			ASSERT_TRUE(id.has_value());
			spawned = *id;
			writeInstance(tables, spawned, InstanceWrite { .geometry = geometryOf(*cube) });
		});

		pipelines->blocked = true;
		inputs(targetKey);
		ASSERT_EQ(viewSource->tables()->scene.moves.size(), 1uz);
		ASSERT_TRUE(drawOnce(targetKey).rendered);
		spec->rendered(targetKey, FrameResult {});

		const auto expectNothingSent = [&] {
			EXPECT_TRUE(viewSource->tables()->scene.moves.empty());
			const auto& sceneTables = viewSource->tables()->scene.tables;
			for (auto i = 0u; i < sceneTables.size(); ++i) {
				if (i != at(SceneTable::eInstanceRefs)) {
					EXPECT_TRUE(sceneTables[i].regions.empty());
					continue;
				}

				// the refused copies may have run: the spawn's refs record is blanked
				ASSERT_EQ(sceneTables[i].regions.size(), 1uz);
				EXPECT_EQ(sceneTables[i].regions.front().size, sizeof(InstanceRefs));
				ASSERT_EQ(sceneTables[i].bytes.size(), sizeof(InstanceRefs));
				const auto blank = InstanceRefs {};
				EXPECT_EQ(std::memcmp(sceneTables[i].bytes.data(), &blank, sizeof(blank)), 0);
			}
			for (const auto& table : viewSource->tables()->geometry) {
				EXPECT_TRUE(table.regions.empty());
			}
		};
		inputs(targetKey);
		expectNothingSent();
		ASSERT_TRUE(drawOnce(targetKey).rendered);
		spec->rendered(targetKey, FrameResult {});

		pipelines->blocked = false;
		inputs(targetKey);
		expectNothingSent();
		const auto held = drawOnce(targetKey);
		ASSERT_TRUE(held.rendered);
		EXPECT_EQ(held.skipped, 0u);
		spec->rendered(targetKey, FrameResult {});

		inputs(targetKey);
		ASSERT_EQ(viewSource->tables()->scene.moves.size(), 1uz);
		ASSERT_TRUE(drawOnce(targetKey).rendered);
		spec->rendered(targetKey, FrameResult {});

		const auto words = readTables();
		auto expected = InstanceRefs {};
		expected.geometry = geometryOf(*cube);
		expected.flags = static_cast<u32>(InstanceFlag::eVisible) |
			static_cast<u32>(InstanceFlag::eCastShadow) |
			static_cast<u32>(InstanceFlag::eUniformScale);
		EXPECT_TRUE(sameBytes(recordAt<InstanceRefs>(words[at(SceneTable::eInstanceRefs)], spawned.index), expected));
		const auto transform = recordAt<InstanceTransform>(words[at(SceneTable::eInstanceTransform)], spawned.index);
		EXPECT_TRUE(sameBytes(transform, rowsOf(InstanceWrite {}.world)));
		EXPECT_TRUE(this->validation().messages().empty());
	}

	TEST_F(EditorSceneBootTables, HeldTargetDoesNotBlockASecondTarget) {
		ASSERT_NO_FATAL_FAILURE(openView());
		inputs(targetKey);
		ASSERT_TRUE(warmUp());
		spec->rendered(targetKey, FrameResult {});

		moveCube();
		pipelines->blocked = true;
		inputs(targetKey);
		ASSERT_TRUE(drawOnce(targetKey).rendered);
		spec->rendered(targetKey, FrameResult {});

		pipelines->blocked = false;
		const auto keyB = engine::render::generate_render_target_key();
		inputs(keyB);
		ASSERT_EQ(viewSource->tables()->scene.moves.size(), 1uz);
		const auto serial = viewSource->tables()->scene.serial;
		ASSERT_TRUE(warmUp(keyB));
		spec->rendered(keyB, FrameResult {});
		EXPECT_EQ(viewSource->lastDrawnSerial(keyB), serial);
		EXPECT_TRUE(this->validation().messages().empty());
	}

	TEST_F(EditorSceneBootTables, FirstFrameOfASceneStartsAtTheOpenSerial) {
		ASSERT_NO_FATAL_FAILURE(openView());
		inputs(targetKey);
		const auto first = viewSource->tables()->scene.serial;
		ASSERT_NE(first, 0u);
		EXPECT_EQ(viewSource->lastDrawnSerial(targetKey), first);
		ASSERT_TRUE(warmUp());
		spec->rendered(targetKey, FrameResult {});

		moveCube();
		const auto keyB = engine::render::generate_render_target_key();
		inputs(keyB);
		const auto serial = viewSource->tables()->scene.serial;
		ASSERT_NE(serial, first);
		EXPECT_EQ(viewSource->lastDrawnSerial(keyB), serial);
		spec->failed(keyB);

		auto other = make_uptr<engine::render::RenderSceneSystem>();
		other->prepare();
		other->getRegistry().addTypeMapping<StaticGeometryComponent, gpuScene::StaticGeometryModel>();
		other->getRegistry().addTypeMapping<DirectionalLightComponent, graphics::scene::DirectionalLightModel>();
		other->getRegistry().addTypeMapping<SkyboxComponent, graphics::SkyboxModel>();
		auto& otherTables = *other->getGpuSceneTables();
		const auto otherId = otherTables.allocateDynamic();
		ASSERT_TRUE(otherId.has_value());
		writeInstance(otherTables, *otherId, InstanceWrite {});
		auto otherView = graphics::scene::SceneView { nullptr, other.get() };
		auto request = engine::render::FrameRequest { .targetKey = targetKey, .sceneView = std::addressof(otherView) };
		auto frameSync = FrameSync {};
		frameImports = imports;
		spec->inputs(request, frameImports, frameSettings, frameSync);
		const auto changed = viewSource->tables()->scene.serial;
		ASSERT_NE(changed, 0u);
		EXPECT_NE(changed, first);
		EXPECT_EQ(viewSource->lastDrawnSerial(targetKey), changed);
		// the batch goes back before its tables go
		spec->failed(targetKey);
		other->cleanup();
		EXPECT_TRUE(this->validation().messages().empty());
	}
}

/**/

namespace {
	constexpr u32 at(const SceneTable table_) {
		return static_cast<u32>(table_);
	}

	template <typename Record_>
	bool sameBytes(ref<const Record_> lhs_, ref<const Record_> rhs_) {
		return std::memcmp(&lhs_, &rhs_, sizeof(Record_)) == 0;
	}

	InstanceTransform transformOf(const InstanceId id_) {
		auto transform = InstanceTransform {};
		transform.row0 = math::fvec4 { static_cast<f32>(id_.index + 1u), 0.F, 0.F, 0.F };
		return transform;
	}

	InstanceTransform movedOf(const InstanceId id_, const f32 step_) {
		auto transform = transformOf(id_);
		transform.row1 = math::fvec4 { step_, 0.F, 0.F, 0.F };
		return transform;
	}

	void expectMotion(
		ref<const Words> words_,
		const u32 index_,
		ref<const InstanceTransform> current_,
		ref<const InstanceTransform> previous_,
		const u32 stamp_
	) {
		const auto current = recordAt<InstanceTransform>(words_[at(SceneTable::eInstanceTransform)], index_);
		const auto previous = recordAt<InstanceTransform>(words_[at(SceneTable::eInstancePrevious)], index_);
		ASSERT_TRUE(sameBytes(current, current_)) << "instance " << index_;
		ASSERT_TRUE(sameBytes(previous, previous_)) << "instance " << index_;
		ASSERT_EQ(recordAt<u32>(words_[at(SceneTable::eInstanceStamps)], index_), stamp_) << "instance " << index_;
	}

	InstanceRefs refsOf(const InstanceId id_) {
		auto refs = InstanceRefs {};
		refs.materialBase = id_.index + 1u;
		return refs;
	}

	InstanceTransform rowsOf(ref<const math::fmat4> world_) {
		return InstanceTransform {
			.row0 = { world_[0].x, world_[1].x, world_[2].x, world_[3].x },
			.row1 = { world_[0].y, world_[1].y, world_[2].y, world_[3].y },
			.row2 = { world_[0].z, world_[1].z, world_[2].z, world_[3].z }
		};
	}

	GeometryId geometryOf(ref<const StaticGeometryComponent> component_) {
		const auto assetRef = component_.getStaticGeometry().getAssetRef();
		const auto asset = static_cast<ptr<const engine::assets::StaticGeometry>>(std::addressof(*assetRef));
		const auto resource = engine::ResourceManager::get()->loader().load(asset, nullptr)
			.into<StaticGeometryResource>();
		const auto guard = resource->acquire(engine::resource::ResourceUsageFlag::eRead);
		const auto mesh = guard.imm();
		return mesh != nullptr ? mesh->geometry() : GeometryId {};
	}

	void allocateUpTo(ref<gpuScene::GpuSceneTables> tables_, ref<Vector<InstanceId>> ids_, const u64 count_) {
		while (ids_.size() < count_) {
			const auto id = tables_.allocateDynamic();
			ASSERT_TRUE(id.has_value());
			tables_.write(*id, transformOf(*id), refsOf(*id));
			ids_.push_back(*id);
		}
	}

	void expectInstances(ref<const Words> words_, std::span<const InstanceId> ids_) {
		for (const auto id : ids_) {
			const auto transform = recordAt<InstanceTransform>(words_[at(SceneTable::eInstanceTransform)], id.index);
			const auto refs = recordAt<InstanceRefs>(words_[at(SceneTable::eInstanceRefs)], id.index);
			ASSERT_TRUE(sameBytes(transform, transformOf(id))) << "instance " << id.index;
			ASSERT_TRUE(sameBytes(refs, refsOf(id))) << "instance " << id.index;
		}
	}

	template <typename Record_>
	void expectMirrored(std::span<const u32> words_, ref<TableMirror<Record_>> mirror_) {
		for (auto idx = 0u; idx < mirror_.size(); ++idx) {
			EXPECT_TRUE(sameBytes(recordAt<Record_>(words_, idx), mirror_.read(idx))) << "record " << idx;
		}
	}

	Vector<ScriptStep> previousRecordScript() {
		using enum StepKind;
		auto steps = Vector<ScriptStep> {
			// Draws the spawns.
			{ eDraw },
			// Two updates between two draws.
			{ eUpdate, { { 0u } } }, { eUpdate, { { 0u } } }, { eDraw },
			// A draw directly after a draw.
			{ eDraw },
			// A move of a slot whose draw failed.
			{ eUpdate, { { 1u } } }, { eFailedDraw }, { eUpdate, { { 1u } } }, { eDraw },
			// Teleport and move, in both orders.
			{ eTeleport, { { 2u } } }, { eUpdate, { { 2u } } }, { eDraw },
			{ eUpdate, { { 3u } } }, { eTeleport, { { 3u } } }, { eDraw },
			// Respawn into the freed slot.
			{ eRespawn, { { 4u } } }, { eDraw },
			// A move back to the drawn value.
			{ eUpdate, { { 5u } } }, { eUpdate, { { 5u, true } } }, { eDraw }
		};

		// Own modulo mapping: the standard distributions differ between libraries.
		auto rng = std::mt19937 { 0x5EEDu };
		const auto pick = [&](const u32 count_) {
			return static_cast<u32>(rng() % count_);
		};
		const auto movesOf = [&](const u32 count_) {
			auto moves = Vector<ScriptMove> {};
			for (auto i = 0u; i < count_; ++i) {
				// Half of the moves hit few slots, so one slot collects several changes per draw.
				const auto instance = pick(2u) == 0u ? pick(16u) : pick(modelInstances);
				moves.push_back(ScriptMove { instance, pick(8u) == 0u });
			}
			return moves;
		};

		while (steps.size() + 1uz < scriptSteps) {
			const auto roll = pick(10u);
			if (roll < 5u) {
				steps.push_back({ eUpdate, movesOf(1u + pick(40u)) });

			} else if (roll < 7u) {
				steps.push_back({ eDraw });

			} else if (roll == 7u) {
				steps.push_back({ eFailedDraw });

			} else if (roll == 8u) {
				steps.push_back({ eTeleport, movesOf(1u + pick(3u)) });

			} else {
				steps.push_back({ eRespawn, movesOf(1u + pick(2u)) });
			}
		}
		steps.push_back({ eDraw });
		return steps;
	}

	template <typename Draw_>
	void playScript(ref<gpuScene::GpuSceneTables> tables_, ref<RetireQueue> queue_, Draw_&& draw_) {
		const auto script = previousRecordScript();
		auto model = Vector<ModelSlot>(modelInstances);
		auto since = Vector<Since>(modelInstances);
		auto values = 0u;
		auto lastSerial = 0u;
		auto twoUpdates = 0u;
		auto redrawn = 0u;
		auto movedAfterFailure = 0u;
		auto teleportThenMove = 0u;
		auto moveThenTeleport = 0u;
		auto respawned = 0u;
		auto movedBack = 0u;

		const auto nextOf = [&](const InstanceId id_) {
			return movedOf(id_, static_cast<f32>(++values));
		};
		const auto spawn = [&](ref<ModelSlot> slot_) {
			const auto id = tables_.allocateDynamic();
			ASSERT_TRUE(id.has_value());
			const auto transform = nextOf(*id);
			tables_.write(*id, transform, refsOf(*id));
			slot_.id = *id;
			slot_.teleport(transform);
		};

		for (auto& slot : model) {
			ASSERT_NO_FATAL_FAILURE(spawn(slot));
		}

		for (auto step = 0uz; step < script.size(); ++step) {
			switch (script[step].kind) {
				case StepKind::eUpdate: {
					for (const auto [instance, back] : script[step].moves) {
						auto& slot = model[instance];
						auto& history = since[instance];
						const auto transform = back ? slot.current : nextOf(slot.id);
						const auto changed = not sameBytes(transform, slot.pending);
						tables_.write(slot.id, transform, refsOf(slot.id));
						slot.move(transform);
						if (not changed) {
							continue;
						}

						movedBack += back && not slot.discontinuity ? 1u : 0u;
						twoUpdates += history.movedAt != 0uz && history.movedAt != step + 1uz ? 1u : 0u;
						teleportThenMove += history.teleported ? 1u : 0u;
						history.movedAfterFailure = history.movedAfterFailure || history.failed;
						history.movedAt = step + 1uz;
					}
					break;
				}
				case StepKind::eTeleport: {
					for (const auto [instance, back] : script[step].moves) {
						auto& slot = model[instance];
						auto& history = since[instance];
						const auto transform = nextOf(slot.id);
						tables_.write(slot.id, transform, refsOf(slot.id), InstanceMotion::eDiscontinuous);
						slot.teleport(transform);
						moveThenTeleport += history.movedAt != 0uz ? 1u : 0u;
						history.teleported = true;
					}
					break;
				}
				case StepKind::eRespawn: {
					for (const auto [instance, back] : script[step].moves) {
						auto& slot = model[instance];
						const auto freed = slot.id;
						tables_.free(freed);
						queue_.drain();
						ASSERT_NO_FATAL_FAILURE(spawn(slot));
						ASSERT_EQ(slot.id.index, freed.index) << "step " << step;
						ASSERT_NE(slot.id.generation, freed.generation) << "step " << step;
						since[instance] = {};
						++respawned;
					}
					break;
				}
				case StepKind::eFailedDraw: {
					tables_.requeue(tables_.takeUploads());
					for (auto i = 0uz; i < model.size(); ++i) {
						since[i].failed = since[i].failed || (model[i].dirty && since[i].movedAt != 0uz);
					}
					break;
				}
				case StepKind::eDraw: {
					auto uploads = tables_.takeUploads();
					if (step > 0uz) {
						for (const auto& table : uploads.tables) {
							ASSERT_EQ(table.copySize, 0uLL) << "a table grew at step " << step;
						}
					}

					const auto serial = static_cast<u32>(uploads.serial);
					if (std::ranges::any_of(model, &ModelSlot::dirty)) {
						ASSERT_GT(serial, lastSerial) << "step " << step;
						lastSerial = serial;

					} else {
						ASSERT_TRUE(uploads.moves.empty()) << "step " << step;
						ASSERT_TRUE(uploads.tables[at(SceneTable::eInstanceTransform)].regions.empty()) << "step " << step;
						redrawn += step > 0uz && script[step - 1uz].kind == StepKind::eDraw ? 1u : 0u;
					}

					for (auto& slot : model) {
						slot.draw(serial);
					}
					for (auto& history : since) {
						movedAfterFailure += history.movedAfterFailure ? 1u : 0u;
						history = {};
					}

					draw_(std::move(uploads), std::as_const(model), step);
					if (::testing::Test::HasFailure()) {
						return;
					}

					break;
				}
			}
		}

		EXPECT_GT(twoUpdates, 0u);
		EXPECT_GT(redrawn, 0u);
		EXPECT_GT(movedAfterFailure, 0u);
		EXPECT_GT(teleportThenMove, 0u);
		EXPECT_GT(moveThenTeleport, 0u);
		EXPECT_GT(respawned, 0u);
		EXPECT_GT(movedBack, 0u);
	}

	void expectModel(ref<const Words> words_, ref<const Vector<ModelSlot>> model_, const size_t step_) {
		for (const auto& slot : model_) {
			SCOPED_TRACE(std::format("step {} slot {}", step_, slot.id.index));
			ASSERT_NO_FATAL_FAILURE(expectMotion(words_, slot.id.index, slot.current, slot.previous, slot.stamp));
		}
	}
}
