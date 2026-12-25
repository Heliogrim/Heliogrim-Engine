#include "../pch.h"

/**/

#include <Editor.Assets.Default/GraphicsMaterials/Default.hpp>
#include <Editor.Assets.Default/Meshes/Default.hpp>
#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/EditorSceneBoot.hpp"
#include "../Harness/ExecutorGpu.hpp"
#include "../Harness/HostBuffer.hpp"
#include "../Harness/IblHelpers.hpp"
#include "../Harness/ReadbackProbe.hpp"
#include "../Harness/SceneTablesUpload.hpp"

import Engine.ACS;
import Engine.Accel.Lang;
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
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import Engine.Graphics.RenderGraph.Renderer;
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
namespace ir = hg::engine::accel::lang::ir;

namespace {
	/** Words of every table after one frame, indexed as the uploads. */
	using Words = Vector<Vector<u32>>;

	// Instances of the first buffer; one block of the largest class.
	constexpr auto initialInstances = 256u;
	constexpr auto budget = GpuSceneBudget { .initialInstances = initialInstances, .maximumInstances = 4096u, .growthFactor = 1.5F };
	constexpr auto importedBytes = initialInstances * sizeof(InstanceRefs);

	[[nodiscard]] constexpr u32 at(const SceneTable table_);

	template <typename Record_>
	[[nodiscard]] Record_ recordAt(std::span<const u32> words_, const u64 index_);

	template <typename Record_>
	[[nodiscard]] bool sameBytes(ref<const Record_> lhs_, ref<const Record_> rhs_);

	[[nodiscard]] InstanceTransform transformOf(const InstanceId id_);

	[[nodiscard]] InstanceRefs refsOf(const InstanceId id_);

	[[nodiscard]] InstanceTransform rowsOf(ref<const math::fmat4> world_);

	[[nodiscard]] GeometryId geometryOf(ref<const StaticGeometryComponent> component_);

	void allocateUpTo(ref<gpuScene::GpuSceneTables> tables_, ref<Vector<InstanceId>> ids_, const u64 count_);

	void expectInstances(ref<const Words> words_, std::span<const InstanceId> ids_);

	template <typename Record_>
	void expectMirrored(std::span<const u32> words_, ref<TableMirror<Record_>> mirror_);

	[[nodiscard]] constexpr u32 at(const SceneTable table_);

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

	class CopyBody final :
		public PassBody {
	public:
		CopyBody(const ResourceHandle src_, const ResourceHandle dst_) :
			src(src_),
			dst(dst_) {}

		ResourceHandle src;
		ResourceHandle dst;

		void record(ref<PassContext> ctx_) override {
			ctx_.commands().copyBuffer(src, dst, importedBytes);
		}
	};

	/** Reads back the first records of the imported "table". */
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
				TableUploadPasses::bufferDesc(importedBytes),
				RestingState { vk::ImageLayout::eUndefined, Access::eTransferDst }
			);
			const auto copy = builder_.resource(
				"tableCopy",
				TableUploadPasses::bufferDesc(importedBytes),
				Lifetime::eTransient,
				Unwritten::eClear
			);
			builder_.pass("copy", BodyFactory { [table, copy] { return makeBody<CopyBody>(table, copy); } })
			        .kind(PassKind::eTransfer)
			        .reads(table, Access::eTransferSrc)
			        .writes(copy, Access::eTransferDst);
			static_cast<void>(builder_.readback(copy));
		}
	};
}

namespace hg::test {
	/** Uploads scene tables and reads every table back, on a GPU fixture. */
	template <typename Base_>
	class TableReadback :
		public Base_ {
	public:
		/** Records copy, fill and runs, then copies every table to the host. */
		[[nodiscard]] Words run(ref<const TableUploads> uploads_) {
			Declaration decl {};
			BlockBuilder builder { decl };
			TableUploadPasses passes { builder, uploads_ };

			Vector<uptr<HostBuffer>> hosts {};
			Vector<ResourceHandle> outs {};
			for (auto idx = 0uz; idx < uploads_.size(); ++idx) {
				hosts.push_back(make_uptr<HostBuffer>(this->device(), uploads_[idx].size, VK_BUFFER_USAGE_TRANSFER_DST_BIT));
				outs.push_back(
					builder.import(
						std::format("tableHost{}", idx),
						TableUploadPasses::bufferDesc(uploads_[idx].size),
						RestingState { vk::ImageLayout::eUndefined, Access::eHostRead }
					)
				);
			}

			auto&& readPass = builder.pass<NoBody>("tableReadback");
			readPass.kind(PassKind::eTransfer);
			for (auto idx = 0uz; idx < uploads_.size(); ++idx) {
				readPass.reads(passes.target(static_cast<u32>(idx)), Access::eTransferSrc);
				readPass.writes(outs[idx], Access::eTransferDst);
			}
			LambdaBody readBody {
				[&](ref<PassContext> context_) {
					for (auto idx = 0uz; idx < uploads_.size(); ++idx) {
						context_.commands().copyBuffer(passes.target(static_cast<u32>(idx)), outs[idx], uploads_[idx].size);
					}
				}
			};

			auto compiled = compile(std::move(decl));
			DeviceBlockSource blockSource { this->device() };
			ResourcePool pool { blockSource };
			FrameState state {
				this->device(),
				pool,
				compiled,
				[](StringView) { return 0uLL; },
				TargetExtent { math::uivec3 { 256, 256, 1 } }
			};
			state.activate();

			const auto bodies = std::array<ptr<PassBody>, 3> { passes.copyBody(), passes.uploadBody(), &readBody };
			const Executor::ResolveFn resolve = [&](const ResourceHandle handle_) -> Opt<DeviceResource> {
				for (auto idx = 0uz; idx < outs.size(); ++idx) {
					if (handle_ == outs[idx]) {
						return SomeVal<DeviceResource>(
							DeviceResource {
								.image = vk::Image {},
								.buffer = vk::Buffer { hosts[idx]->buffer.buffer },
								.size = uploads_[idx].size
							}
						);
					}
				}
				return passes.resolve(handle_);
			};

			CommandPools pools { this->device() };
			Executor executor { this->device(), *this->_scheduler, pools, nullptr, make_uptr<::hg::driver::vk::VkRCmdTranslator>() };
			::hg::driver::vk::VkTimeline timeline { this->device()->vkDevice() };
			this->awaitOnFiber(
				[&] {
					const auto value = executor.execute(*compiled, state, 0uL, {}, bodies, timeline, 0uLL, {}, resolve);
					timeline.waitable(value)->wait();
					executor.retire(0uL, timeline);
				}
			);
			timeline.shutdown();
			EXPECT_TRUE(this->validation().messages().empty());

			Words result {};
			for (const auto& host : hosts) {
				const auto words = host->words();
				result.emplace_back(words.begin(), words.end());
			}
			return result;
		}

		/** One accepted frame with everything that is dirty. */
		Words frame(ref<gpuScene::GpuSceneTables> tables_) {
			auto uploads = tables_.takeUploads();
			auto words = run(uploads);
			tables_.accept(std::move(uploads));
			return words;
		}
	};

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
		ASSERT_EQ(uploads.size(), static_cast<std::size_t>(sceneTableCount));
		EXPECT_TRUE(uploads[at(SceneTable::eInstanceTransform)].regions.empty());
		ASSERT_EQ(uploads[at(SceneTable::eInstanceRefs)].regions.size(), 1uz);
		EXPECT_EQ(uploads[at(SceneTable::eInstanceRefs)].regions[0].size, sizeof(InstanceRefs));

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
		const auto& refs = uploads[at(SceneTable::eInstanceRefs)];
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
		EXPECT_EQ(uploads[at(SceneTable::eInstanceRefs)].copySize, initialInstances * sizeof(InstanceRefs));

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
		const auto copySize = dropped[at(SceneTable::eInstanceRefs)].copySize;
		const auto fillSize = dropped[at(SceneTable::eInstanceRefs)].fillSize;
		const auto regions = dropped[at(SceneTable::eInstanceRefs)].regions.size();
		tables.requeue(std::move(dropped));

		auto uploads = tables.takeUploads();
		EXPECT_EQ(uploads[at(SceneTable::eInstanceRefs)].copySize, copySize);
		EXPECT_EQ(uploads[at(SceneTable::eInstanceRefs)].fillSize, fillSize);
		EXPECT_EQ(uploads[at(SceneTable::eInstanceRefs)].regions.size(), regions);

		const auto words = run(uploads);
		tables.accept(std::move(uploads));
		expectInstances(words, ids);
	}

	TEST_F(GpuSceneTables, FreshRecordsAreZero) {
		auto tables = gpuScene::GpuSceneTables { queue, device(), budget };
		auto ids = Vector<InstanceId> {};
		allocateUpTo(tables, ids, initialInstances);
		std::ignore = frame(tables);

		allocateUpTo(tables, ids, initialInstances + 1u);
		tables.write(ids.back(), InstanceTransform {}, InstanceRefs {});
		auto uploads = tables.takeUploads();

		for (const auto table : {
			SceneTable::eInstanceTransform,
			SceneTable::eInstancePrevious,
			SceneTable::eInstanceStamps,
			SceneTable::eInstanceRefs
			}) {
			EXPECT_GT(uploads[at(table)].fillSize, 0uLL);
			EXPECT_EQ(uploads[at(table)].fillSize, uploads[at(table)].size - uploads[at(table)].copySize);
		}

		// Fresh device memory is often zero already, so poison what the fill has to clear.
		auto poison = uploads;
		for (auto& upload : poison) {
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
		tables.accept(std::move(uploads));

		const auto written = recordAt<InstanceRefs>(words[at(SceneTable::eInstanceRefs)], ids.back().index);
		EXPECT_EQ(written.layerMask, InstanceRefs {}.layerMask);
		for (const auto table : { SceneTable::eInstanceTransform, SceneTable::eInstancePrevious, SceneTable::eInstanceRefs }) {
			const auto& got = words[at(table)];
			const auto stride = table == SceneTable::eInstanceRefs ? sizeof(InstanceRefs) : sizeof(InstanceTransform);
			const auto first = (ids.back().index + 1uz) * stride / sizeof(u32);
			ASSERT_GT(got.size(), first);
			EXPECT_TRUE(std::ranges::all_of(got | std::views::drop(first), [](const u32 word_) { return word_ == 0u; }));
		}
		EXPECT_TRUE(std::ranges::all_of(words[at(SceneTable::eInstanceStamps)], [](const u32 word_) { return word_ == 0u; }));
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
		const auto before = first[at(SceneTable::eInstanceRefs)];
		tables.accept(std::move(first));
		std::ignore = readImport(renderer, before, 0uL, 0uLL);
		const auto compiles = renderer.counters().compiles;

		allocateUpTo(tables, ids, initialInstances + 1u);
		auto changed = refsOf(ids[0]);
		changed.materialBase += 1000u;
		tables.write(ids[0], transformOf(ids[0]), changed);
		auto second = tables.takeUploads();
		std::ignore = run(second);
		const auto after = second[at(SceneTable::eInstanceRefs)];
		tables.accept(std::move(second));
		const auto words = readImport(renderer, after, 1uL, 1uLL);

		EXPECT_NE(after.generation, before.generation);
		EXPECT_EQ(tables.generation(SceneTable::eInstanceRefs), after.generation);
		EXPECT_EQ(renderer.counters().compiles, compiles);
		ASSERT_EQ(words.size(), importedBytes / sizeof(u32));
		EXPECT_TRUE(sameBytes(recordAt<InstanceRefs>(words, ids[0].index), changed));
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
		for (const auto& upload : uploads) {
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
		uptr<engine::render::RenderSceneSystem> system;

	private:
		/* Held so TearDown releases their views even after the models are gone */
		Vector<Arc<engine::graphics::MaterialResource>> _materials;

	public:
		void TearDown() override {
			gpu::releaseSparseViews(_materials, device()->vkDevice());
			_materials.clear();
			if (system != nullptr) {
				system->cleanup();
				system.reset();
			}
			sphere.reset();
			cube.reset();
			gpu::EditorSceneBoot::TearDown();
		}

		void build() {
			const auto cubeQuery = Heliogrim::assets().find<StaticGeometryAssetHandle>(editor::assets::meshes::default_cube_guid);
			const auto sphereQuery = Heliogrim::assets().find<StaticGeometryAssetHandle>(editor::assets::meshes::default_sphere_guid);
			const auto brdfQuery = Heliogrim::assets().find<GraphicsMaterialAssetHandle>(editor::assets::materials::default_brdf_guid);
			ASSERT_TRUE(static_cast<bool>(cubeQuery) && static_cast<bool>(sphereQuery) && static_cast<bool>(brdfQuery));

			const auto materials = AutoArray<ptr<const GraphicsMaterialAssetHandle>> { &brdfQuery.value };
			cube = make_uptr<StaticGeometryComponent>(ComponentGuid {}, CachedActorPointer {}, nullptr, cubeQuery.value, materials);
			sphere = make_uptr<StaticGeometryComponent>(ComponentGuid {}, CachedActorPointer {}, nullptr, sphereQuery.value, materials);
			sphere->getLocalTransform().location() = math::Location { 2.F, 0.F, 0.F };

			system = make_uptr<engine::render::RenderSceneSystem>();
			system->prepare();
			system->getRegistry().addTypeMapping<StaticGeometryComponent, gpuScene::StaticGeometryModel>();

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
		EXPECT_FALSE(first[at(SceneTable::eInstanceRefs)].regions.empty());
		tables.accept(std::move(first));

		sync([] {});
		auto second = tables.takeUploads();
		for (const auto& upload : second) {
			EXPECT_TRUE(upload.regions.empty());
			EXPECT_TRUE(upload.bytes.empty());
			EXPECT_EQ(upload.copySize, 0uLL);
			EXPECT_EQ(upload.fillSize, 0uLL);
		}
		tables.accept(std::move(second));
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
		EXPECT_TRUE(uploads[at(SceneTable::eInstanceTransform)].regions.empty());
		EXPECT_TRUE(uploads[at(SceneTable::eInstanceRefs)].regions.empty());
		tables.accept(std::move(uploads));
	}
}

/**/

namespace {
	constexpr u32 at(const SceneTable table_) {
		return static_cast<u32>(table_);
	}

	template <typename Record_>
	Record_ recordAt(std::span<const u32> words_, const u64 index_) {
		Record_ record {};
		const auto bytes = std::as_bytes(words_);
		if ((index_ + 1uLL) * sizeof(Record_) > bytes.size()) {
			ADD_FAILURE() << "Record " << index_ << " is past the end of the table";
			return record;
		}
		std::memcpy(&record, bytes.data() + index_ * sizeof(Record_), sizeof(Record_));
		return record;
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
}
