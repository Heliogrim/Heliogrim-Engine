#pragma once

#include "LightGridConfig.hpp"
#include "LightGridEffects.hpp"
#include "LightGridHandles.hpp"
#include "LightGridParams.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Config;
import Engine.Graphics.RenderGraph;
import std;
#endif

namespace hg::engine::render::graph {
	inline constexpr u32 lightTileSize = 64uL;
	inline constexpr u32 lightSliceCount = 64uL;
	/** Slice 0 ends at `lightSliceNear`, the last one starts just before `lightSliceFar` and has no end. */
	inline constexpr float lightSliceNear = .5F;
	inline constexpr float lightSliceFar = 1000.F;
	inline constexpr u32 maxDirectionalLights = 4uL;
	inline constexpr u32 maxSceneLights = 65'536uL;

	[[nodiscard]] LightGridConfig clamped(const LightGridConfig config_) noexcept;

	[[nodiscard]] LightGridConfig lightGridConfigOf(ref<const Config> config_);

	[[nodiscard]] u64 lightGridBytes(const math::uivec2 extent_, const LightGridConfig config_) noexcept;

	/** The slice of a view depth, as the shaders compute it. */
	[[nodiscard]] u32 lightSliceOf(const float depth_) noexcept;

	/** `view_` looks along +z, the clip w of `projection_` is the view depth. */
	[[nodiscard]] LightGridParams makeLightGridParams(
		ref<const math::mat4> view_,
		ref<const math::mat4> projection_,
		const u32 lightCount_,
		const math::uivec2 extent_,
		const LightGridConfig config_
	) noexcept;

	[[nodiscard]] LightGridHandles declareLightGrid(ref<BlockBuilder> builder_, const LightGridConfig config_);

	[[nodiscard]] LightGridEffects makeLightGridEffects();
}
