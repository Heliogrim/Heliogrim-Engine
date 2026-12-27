#include "SceneTableUpload.hpp"

#include <Engine.Graphics/vkinc.hpp>
#include <Engine.Graphics.Render.Passes/ShaderStage.hpp>

import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Accel.Pipeline;
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Render.Command;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import Engine.Graphics.RenderGraph.Renderer;
import Engine.Graphics.Scene.Gpu;
import std;

using namespace hg::engine::render::graph;
using namespace hg::engine::graphics::scene;
using namespace hg::engine::graphics;
using namespace hg::engine;
using namespace hg;

namespace {
	constexpr auto tableCount = sceneTableCount + deviceTableCount;

	// shortcut: the shader is embedded, move it to the other shaders once those are tracked.
	constexpr auto scatterSource = R"ASL(
@input (mode = bind, id = "entries", class = storage, access = read) block src { u32[] values; };
@input (mode = bind, id = "current", class = storage, access = read_write) block curr { u32[] values; };
@input (mode = bind, id = "previous", class = storage, access = read_write) block prev { u32[] values; };
@output (mode = bind, id = "stamps", class = storage, access = write) block marks { u32[] values; };
@input (mode = bind, id = "scatter", class = push) block params { u32 count; u32 serial; };
@compute (local_size = [64, 1, 1])
fn main() {
	let i = global_invocation_id.x;
	if (i < params.count) {
		let base = i * 18u;
		let dst = src.values[base];
		let flags = src.values[base + 1u];
		for (let w = 0u; w < 16u; ++w) {
			let word = dst * 16u + w;
			let value = src.values[base + 2u + w];
			if ((flags & 1u) != 0u) { prev.values[word] = curr.values[word]; }
			if ((flags & 2u) != 0u) { prev.values[word] = value; }
			curr.values[word] = value;
		}
		marks.values[dst] = params.serial;
	}
}
)ASL"_asl;

	struct TableHandles {
		std::array<ResourceHandle, tableCount> targets {};
		std::array<ResourceHandle, tableCount> sources {};
		ResourceHandle entries;
	};

	/** Scene tables first, then geometry; null past the end of a batch. */
	[[nodiscard]] ptr<const TableUpload> tableOf(ref<const SceneTableInputs> inputs_, const u32 index_) noexcept;

	[[nodiscard]] StringView importNameOf(const u32 index_) noexcept;

	[[nodiscard]] SceneTableInputs takeBoth(
		ref<GpuSceneTables> scene_,
		ref<GeometryTables> geometry_,
		mref<SceneUploads> taken_,
		auto takeGeometry_
	);

	class CopyBody;
	class UploadBody;
	class ScatterBody;
}

SceneTableInputs hg::engine::render::graph::takeSceneTables(
	ref<GpuSceneTables> scene_,
	ref<GeometryTables> geometry_
) {
	return takeBoth(scene_, geometry_, scene_.takeUploads(geometry_), [&] { return geometry_.takeUploads(); });
}

SceneTableInputs hg::engine::render::graph::takeSceneTables(
	ref<GpuSceneTables> scene_,
	ref<GeometryTables> geometry_,
	TableAllocate geometryAllocate_
) {
	return takeBoth(
		scene_,
		geometry_,
		scene_.takeUploads(geometry_),
		[&] { return geometry_.takeUploads(geometryAllocate_); }
	);
}

SceneTableInputs hg::engine::render::graph::takeSceneTables(
	ref<GpuSceneTables> scene_,
	ref<GeometryTables> geometry_,
	TableAllocate sceneAllocate_,
	TableAllocate geometryAllocate_
) {
	return takeBoth(
		scene_,
		geometry_,
		scene_.takeUploads(sceneAllocate_, geometry_),
		[&] { return geometry_.takeUploads(geometryAllocate_); }
	);
}

bool hg::engine::render::graph::acceptSceneTables(
	ref<GpuSceneTables> scene_,
	ref<GeometryTables> geometry_,
	mref<SceneTableInputs> inputs_
) noexcept {
	if (not inputs_.scattered) {
		requeueSceneTables(scene_, geometry_, std::move(inputs_));
		return false;
	}

	scene_.accept(std::move(inputs_.scene));
	geometry_.accept(std::move(inputs_.geometry));
	return true;
}

void hg::engine::render::graph::requeueSceneTables(
	ref<GpuSceneTables> scene_,
	ref<GeometryTables> geometry_,
	mref<SceneTableInputs> inputs_
) {
	scene_.requeue(std::move(inputs_.scene));
	geometry_.requeue(std::move(inputs_.geometry));
}

EffectRef hg::engine::render::graph::makeSceneScatterEffect() {
	auto stage = parseStage(
		"sceneScatter",
		scatterSource,
		[](const StringView) -> Opt<String> { return None; },
		accel::StageFlagBits::eCompute,
		accel::lang::ir::EntryKind::eCompute
	);
	if (stage == nullptr) {
		return {};
	}

	auto guid = Guid {};
	GuidGenerate(guid);
	return make_smr<const accel::AccelerationEffect>(
		new accel::AccelerationEffect { std::move(guid), String { "sceneScatter" }, Vector<smr<accel::Stage>> { std::move(stage) } }
	);
}

/**/
namespace {
	class CopyBody final :
		public PassBody {
	public:
		CopyBody(ref<const TableHandles> handles_, const nmpt<SceneTableInputs> inputs_) :
			handles(handles_),
			inputs(inputs_) {}

	public:
		TableHandles handles;
		nmpt<SceneTableInputs> inputs;

	public:
		void record(ref<PassContext> context_) override {
			for (auto idx = 0u; idx < tableCount; ++idx) {
				const auto table = tableOf(*inputs, idx);
				if (table == nullptr) {
					continue;
				}

				if (table->copySize > 0uLL) {
					context_.commands().copyBuffer(handles.sources[idx], handles.targets[idx], table->copySize);
				}
				if (table->fillSize > 0uLL) {
					context_.commands().fillBuffer(handles.targets[idx], table->copySize, table->fillSize, 0uL);
				}
			}
		}
	};

	class UploadBody final :
		public PassBody {
	public:
		UploadBody(ref<const TableHandles> handles_, const nmpt<SceneTableInputs> inputs_) :
			handles(handles_),
			inputs(inputs_) {}

	public:
		TableHandles handles;
		nmpt<SceneTableInputs> inputs;

	public:
		void record(ref<PassContext> context_) override {
			for (auto idx = 0u; idx < tableCount; ++idx) {
				const auto table = tableOf(*inputs, idx);
				if (table != nullptr && not table->regions.empty()) {
					context_.commands().uploadBuffer(
						handles.targets[idx],
						std::span { table->regions },
						std::as_bytes(std::span { table->bytes })
					);
				}
			}

			const auto& scene = inputs->scene;
			if (not scene.moves.empty()) {
				context_.commands().uploadBuffer(
					handles.entries,
					std::span { scene.entries.regions },
					std::as_bytes(std::span { scene.moves })
				);
			}
		}
	};

	class ScatterBody final :
		public PassBody {
	public:
		ScatterBody(const ResourceHandle entries_, const nmpt<SceneTableInputs> inputs_) :
			entries(entries_),
			inputs(inputs_) {}

	public:
		ResourceHandle entries;
		nmpt<SceneTableInputs> inputs;

	public:
		void record(ref<PassContext> context_) override {
			const auto count = static_cast<u32>(inputs->scene.moves.size());
			const auto pipeline = context_.pipeline();
			if (pipeline == nullptr) {
				return;
			}

			auto& cmd = context_.commands();
			cmd.bindPipeline(pipeline);
			for (auto first = 0u; first < count; first += inputs->entriesPerDispatch) {
				const auto params = std::array<u32, 2> { std::min(count - first, inputs->entriesPerDispatch), inputs->scene.serial };
				cmd.bindBuffer(
					StringView { "entries" },
					entries,
					u64 { first } * sizeof(ScatterEntry),
					u64 { params[0] } * sizeof(ScatterEntry)
				);
				cmd.pushConstants(0u, std::as_bytes(std::span { params }));
				cmd.dispatch((params[0] + 63u) / 64u, 1u, 1u);
			}
			inputs->scattered = true;
		}
	};
}

void hg::engine::render::graph::declareSceneTableUpload(
	ref<BlockBuilder> builder_,
	EffectRef scatter_,
	const nmpt<SceneTableInputs> inputs_
) {
	// a floor, not the size: the compile must not key on the table capacities; the import binds its whole buffer
	const auto import = [&](const StringView name_) {
		return builder_.import(
			name_,
			BufferDesc {
				.size = SizeRule {
					.mode = SizeRule::Mode::eFixed,
					.bytes = sizeof(u32),
					.stride = 0uLL,
					.countName = {},
					.capacity = 0uLL,
					.growth = 1.F
				}
			},
			RestingState { vk::ImageLayout::eUndefined, Access::eStorageRead }
		);
	};

	auto handles = TableHandles {};
	for (auto idx = 0u; idx < tableCount; ++idx) {
		const auto name = importNameOf(idx);
		handles.targets[idx] = import(name);
		handles.sources[idx] = import(String { name }.append(tableSourceSuffix));
	}
	handles.entries = import(sceneScatterEntriesImport);

	auto copy = builder_.pass("sceneTableCopy", [handles, inputs_] { return makeBody<CopyBody>(handles, inputs_); });
	copy.kind(PassKind::eTransfer);
	for (auto idx = 0u; idx < tableCount; ++idx) {
		copy.reads(handles.sources[idx], Access::eTransferSrc);
		copy.writes(handles.targets[idx], Access::eTransferDst);
	}

	auto upload = builder_.pass("sceneTableUpload", [handles, inputs_] { return makeBody<UploadBody>(handles, inputs_); });
	upload.kind(PassKind::eTransfer);
	for (const auto target : handles.targets) {
		upload.writes(target, Access::eTransferDst);
	}
	upload.writes(handles.entries, Access::eTransferDst);

	const auto current = handles.targets[static_cast<u32>(SceneTable::eInstanceTransform)];
	const auto previous = handles.targets[static_cast<u32>(SceneTable::eInstancePrevious)];
	const auto stamps = handles.targets[static_cast<u32>(SceneTable::eInstanceStamps)];

	auto scatter = builder_.pass(
		"scene::scatter",
		[entries = handles.entries, inputs_] { return makeBody<ScatterBody>(entries, inputs_); }
	);
	const auto readWrite = AccessFlags { Access::eStorageRead } | Access::eStorageWrite;
	scatter.effect(std::move(scatter_)).kind(PassKind::eCompute);
	scatter.reads(handles.entries, Access::eStorageRead).bind("entries", handles.entries);
	scatter.writes(current, readWrite);
	scatter.writes(previous, readWrite);
	scatter.writes(stamps, Access::eStorageWrite);
	scatter.bind("current", current).bind("previous", previous).bind("stamps", stamps);
}

void hg::engine::render::graph::importSceneTables(ref<const SceneTableInputs> inputs_, ref<ImportMap> imports_) {
	const auto add = [&](const StringView name_, const VkBuffer buffer_, const u64 size_, const u64 generation_) {
		imports_[String { name_ }] = ImportedResource {
			.resource = DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { buffer_ }, .size = size_ },
			.identity = generation_
		};
	};

	for (auto idx = 0u; idx < tableCount; ++idx) {
		const auto table = tableOf(inputs_, idx);
		if (table == nullptr || table->buffer == nullptr) {
			continue;
		}

		const auto name = importNameOf(idx);
		add(name, table->buffer, table->size, table->generation);

		// without a pending copy the source is the table itself and the copy is skipped
		const auto copies = table->source != nullptr;
		add(
			String { name }.append(tableSourceSuffix),
			copies ? table->source : table->buffer,
			copies ? table->copySize : table->size,
			table->generation
		);
	}

	const auto& entries = inputs_.scene.entries;
	if (entries.buffer != nullptr) {
		add(sceneScatterEntriesImport, entries.buffer, entries.size, entries.generation);
	}
}

/**/

namespace {
	ptr<const TableUpload> tableOf(ref<const SceneTableInputs> inputs_, const u32 index_) noexcept {
		const auto& tables = index_ < sceneTableCount ? inputs_.scene.tables : inputs_.geometry;
		const auto at = index_ < sceneTableCount ? index_ : index_ - sceneTableCount;
		return at < tables.size() ? &tables[at] : nullptr;
	}

	StringView importNameOf(const u32 index_) noexcept {
		return index_ < sceneTableCount ? sceneTableImports[index_] : geometryTableImports[index_ - sceneTableCount];
	}

	SceneTableInputs takeBoth(
		ref<GpuSceneTables> scene_,
		ref<GeometryTables> geometry_,
		mref<SceneUploads> taken_,
		auto takeGeometry_
	) {
		auto inputs = SceneTableInputs { .scene = std::move(taken_) };
		try {
			inputs.geometry = takeGeometry_();
		} catch (...) {
			// requeue alone would count the never sent ref slots as on the GPU
			scene_.withhold(inputs.scene);
			scene_.requeue(std::move(inputs.scene));
			throw;
		}

		if (std::ranges::any_of(inputs.geometry, &TableUpload::skipped)) {
			scene_.withhold(inputs.scene);

		} else if (std::ranges::any_of(inputs.scene.tables, &TableUpload::skipped)) {
			// removals must not reach the GPU before the instances that name them
			geometry_.withhold(inputs.geometry);
		}

		try {
			scene_.refreshBounds(inputs.scene, geometry_);
		} catch (...) {
			scene_.withhold(inputs.scene);
			requeueSceneTables(scene_, geometry_, std::move(inputs));
			throw;
		}
		return inputs;
	}
}
