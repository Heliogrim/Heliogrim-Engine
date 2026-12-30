#include "LightGridBlock.hpp"

#include <Engine.Graphics/vkinc.hpp>

#include "LightGridState.hpp"

import Engine.Common;
import Engine.Graphics.Render.Command;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import std;

using namespace hg::engine::render::graph;
using namespace hg;

namespace {
	class ClearBody;
	class DispatchBody;

	using GroupsOf = math::uivec3(ref<const LightGridParams>);

	[[nodiscard]] math::uivec3 testGroups(ref<const LightGridParams> params_) noexcept;

	[[nodiscard]] math::uivec3 compactGroups(ref<const LightGridParams> params_) noexcept;

	[[nodiscard]] math::uivec3 gridGroups(ref<const LightGridParams> params_) noexcept;
}

LightGridBlock::LightGridBlock(
	LightGridEffects effects_,
	const nmpt<const SceneInputs> inputs_,
	const vk::Format colorFormat_,
	const LightGridConfig config_,
	const bool readCounters_
) :
	_effects(std::move(effects_)),
	_inputs(inputs_),
	_colorFormat(colorFormat_),
	_config(clamped(config_)),
	_readCounters(readCounters_) {
	if (_effects.test == nullptr || _effects.compact == nullptr || _effects.grid == nullptr || _inputs == nullptr) {
		throw std::invalid_argument("LightGridBlock requires its three effects and scene inputs.");
	}
}

StringView LightGridBlock::name() const noexcept {
	return "light-grid";
}

/**/
namespace {
	/** Needs no pipeline, so the counters are valid even while a pipeline of the grid is not ready. */
	class ClearBody final :
		public PassBody {
	public:
		explicit ClearBody(const ResourceHandle state_) :
			state(state_) {}

	public:
		ResourceHandle state;

	public:
		void record(ref<PassContext> context_) override {
			context_.commands().fillBuffer(state, 0uLL, sizeof(LightGridState));
		}
	};

	class DispatchBody final :
		public PassBody {
	public:
		DispatchBody(
			const ResourceHandle color_,
			const nmpt<const SceneInputs> inputs_,
			const LightGridConfig config_,
			ref<GroupsOf> groups_
		) :
			color(color_),
			inputs(inputs_),
			config(config_),
			groups(groups_) {}

	public:
		/** Names the extent of the view only. */
		ResourceHandle color;
		nmpt<const SceneInputs> inputs;
		LightGridConfig config;
		ref<GroupsOf> groups;

	public:
		void record(ref<PassContext> context_) override {
			const auto pipeline = context_.pipeline();
			if (pipeline == nullptr) {
				return;
			}

			const auto extent = context_.extent(color);
			const auto params = makeLightGridParams(
				inputs->view,
				inputs->projection,
				inputs->lightInfo.lightCount,
				math::uivec2 { extent.x, extent.y },
				config
			);
			const auto count = groups(params);

			auto& commands = context_.commands();
			commands.bindPipeline(pipeline);
			commands.bindData(StringView { "light-grid" }, std::as_bytes(std::span { &params, 1uz }));
			commands.dispatch(count.x, count.y, count.z);
		}
	};
}

void LightGridBlock::declare(ref<BlockBuilder> builder_) const {
	builder_.provides(feature("sceneLights"));

	const auto color = declareSceneTargets(builder_, _colorFormat).color;
	const auto lights = importSceneLights(builder_, _inputs);
	const auto grid = declareLightGrid(builder_, _config);
	const auto words = builder_.resource(
		"lightWords",
		BufferDesc { .size = fixedSize(2uLL * (maxSceneLights / 32uL) * sizeof(u32)) },
		Lifetime::eTransient
	);
	const auto spheres = builder_.resource(
		"lightSpheres",
		BufferDesc { .size = fixedSize(static_cast<u64>(_config.maxVisibleLights) * sizeof(math::fvec4)) },
		Lifetime::eTransient
	);

	const auto body = [color, inputs = _inputs, config = _config](ref<GroupsOf> groups_) {
		return [color, inputs, config, &groups_] { return makeBody<DispatchBody>(color, inputs, config, groups_); };
	};
	const auto readWrite = AccessFlags { Access::eStorageRead } | Access::eStorageWrite;

	// a block without a slot is declared last, behind the passes that read the grid
	builder_.pass("lights::clear", [state = grid.state] { return makeBody<ClearBody>(state); })
		.kind(PassKind::eTransfer)
		.before(slot("lighting"))
		.writes(grid.state, Access::eTransferDst);

	auto test = builder_.pass("lights::test", body(testGroups));
	test.kind(PassKind::eCompute).effect(_effects.test);
	test.before(slot("lighting"));
	test.provides("light-grid");
	test.reads(lights, Access::eStorageRead);
	test.bind("lights", lights);
	test.writes(words, Access::eStorageWrite);
	test.bind("light-words", words);
	test.writes(grid.state, readWrite);
	test.bind("light-state", grid.state);

	auto compact = builder_.pass("lights::compact", body(compactGroups));
	compact.kind(PassKind::eCompute).effect(_effects.compact);
	compact.before(slot("lighting"));
	compact.provides("light-grid");
	compact.reads(lights, Access::eStorageRead);
	compact.bind("lights", lights);
	compact.reads(words, Access::eStorageRead);
	compact.bind("light-words", words);
	compact.writes(spheres, Access::eStorageWrite);
	compact.bind("light-spheres", spheres);
	compact.writes(grid.list, Access::eStorageWrite);
	compact.bind("light-list", grid.list);
	compact.writes(grid.state, readWrite);
	compact.bind("light-state", grid.state);

	auto cells = builder_.pass("lights::grid", body(gridGroups));
	cells.kind(PassKind::eCompute).effect(_effects.grid);
	cells.before(slot("lighting"));
	cells.provides("light-grid");
	cells.reads(spheres, Access::eStorageRead);
	cells.bind("light-spheres", spheres);
	cells.writes(grid.cells, Access::eStorageWrite);
	cells.bind("light-cells", grid.cells);
	cells.writes(grid.pool, Access::eStorageWrite);
	cells.bind("light-pool", grid.pool);
	cells.writes(grid.state, readWrite);
	cells.bind("light-state", grid.state);

	if (_readCounters) {
		std::ignore = builder_.readback(grid.state);
	}
}

/**/
namespace {
	math::uivec3 testGroups(ref<const LightGridParams> params_) noexcept {
		// one thread per word of 32 slots; a scene without lights still marks the pass as run
		const auto words = (params_.lightCount + 31uL) / 32uL;
		return math::uivec3 { std::max((words + 63uL) / 64uL, 1uL), 1uL, 1uL };
	}

	math::uivec3 compactGroups(ref<const LightGridParams>) noexcept {
		return math::uivec3 { 1uL, 1uL, 1uL };
	}

	math::uivec3 gridGroups(ref<const LightGridParams> params_) noexcept {
		return math::uivec3 { (params_.tiles.x + 3uL) / 4uL, (params_.tiles.y + 3uL) / 4uL, lightSliceCount / 4uL };
	}
}
