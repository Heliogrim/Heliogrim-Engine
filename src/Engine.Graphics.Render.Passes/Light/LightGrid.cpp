#include "LightGrid.hpp"

#include "LightGridState.hpp"
#include "../ShaderStage.hpp"

import Engine.Accel.Lang;
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.RenderGraph;
import std;

using namespace hg::engine::accel::lang;
using namespace hg::engine::render::graph;
using namespace hg::engine;
using namespace hg;

namespace {
	// The parameters every shader of the grid shares. `LightGridParams`, `LightGridState` and `GlslLight` mirror the blocks.
	constexpr auto paramsSource = R"ASL(
const LIGHT_TILE: u32 = 64u;
const LIGHT_SLICES: u32 = 64u;
const LIGHT_DIRECTIONALS: u32 = 4u;
struct SceneLight {
	f32vec4 luminance;
	f32vec4 position;
	f32vec4 direction;
	f32 limit;
	u32 kind;
	f32 cosInner;
	f32 cosOuter;
};
@input (mode = bind, id = "light-grid", class = uniform) block grid {
	f32mat4 view;
	f32vec4 slope;
	f32vec2 size;
	u32vec2 tiles;
	u32 lightCount;
	u32 maxVisible;
	u32 poolWords;
	f32 sliceNear;
	f32 sliceScale;
};
)ASL"_asl;

	constexpr auto cullSource = R"ASL(
// Slopes of the side planes over the pixels [p0, p1]: low x, high x, low y, high y.
fn rectSlopes(p0: f32vec2, p1: f32vec2) -> f32vec4 {
	let a = p0 * grid.slope.xy + grid.slope.zw;
	let b = p1 * grid.slope.xy + grid.slope.zw;
	return f32vec4(min(a.x, b.x), max(a.x, b.x), min(a.y, b.y), max(a.y, b.y));
}
// The margin covers the rounding of the pixel's own position against the cell.
fn cullRadius(limit: f32) -> f32 {
	return limit * 1.0001 + 0.001;
}
fn sphereInRect(c: f32vec3, r: f32, s: f32vec4) -> bool {
	return c.z + r >= 0.0
		&& (c.x - s.x * c.z) >= -r * sqrt(1.0 + s.x * s.x)
		&& (s.y * c.z - c.x) >= -r * sqrt(1.0 + s.y * s.y)
		&& (c.y - s.z * c.z) >= -r * sqrt(1.0 + s.z * s.z)
		&& (s.w * c.z - c.y) >= -r * sqrt(1.0 + s.w * s.w);
}
)ASL"_asl;

	constexpr auto testSource = R"ASL(
@input (mode = bind, id = "lights", class = storage, access = read) block pool { SceneLight[] lights; };
@output (mode = bind, id = "light-words", class = storage, access = write) block words { u32[] values; };
@input (mode = bind, id = "light-state", class = storage, access = read_write) block state { u32[] values; };
@compute (local_size = [64, 1, 1])
fn main() {
	let word = global_invocation_id.x;
	if (word == 0u) { state.values[6] = 1u; }
	if (word * 32u < grid.lightCount) {
		let view = rectSlopes(f32vec2(0.0), grid.size);
		let local = 0u;
		let directional = 0u;
		let count = min(grid.lightCount - word * 32u, 32u);
		for (let b = 0u; b < count; ++b) {
			let i = word * 32u + b;
			let kind = pool.lights[i].kind;
			if (kind == 1u) {
				directional |= 1u << b;
			} else if (kind != 0u && pool.lights[i].limit > 0.0) {
				let c = (grid.view * f32vec4(pool.lights[i].position.xyz, 1.0)).xyz;
				if (sphereInRect(c, cullRadius(pool.lights[i].limit), view)) { local |= 1u << b; }
			}
		}
		words.values[word] = local;
		words.values[2048u + word] = directional;
	}
}
)ASL"_asl;

	// One workgroup: every thread counts a run of words, the counts before it are where its first light goes.
	constexpr auto compactSource = R"ASL(
@input (mode = bind, id = "lights", class = storage, access = read) block pool { SceneLight[] lights; };
@input (mode = bind, id = "light-words", class = storage, access = read) block words { u32[] values; };
@output (mode = bind, id = "light-spheres", class = storage, access = write) block spheres { f32vec4[] values; };
@output (mode = bind, id = "light-list", class = storage, access = write) block list { u32[] slots; };
@input (mode = bind, id = "light-state", class = storage, access = read_write) block state { u32[] values; };
workgroup localCounts: u32[64];
workgroup directionalCounts: u32[64];
fn bitCount(m: u32) -> u32 {
	let a = m - ((m >> 1u) & 0x55555555u);
	let b = (a & 0x33333333u) + ((a >> 2u) & 0x33333333u);
	return (((b + (b >> 4u)) & 0x0f0f0f0fu) * 0x01010101u) >> 24u;
}
@compute (local_size = [64, 1, 1])
fn main() {
	let id = local_invocation_index;
	let wordCount = min((grid.lightCount + 31u) / 32u, 2048u);
	// the words hold garbage while the test is not ready
	if (state.values[6] == 0u) { wordCount = 0u; }
	let run = (wordCount + 63u) / 64u;
	let first = min(id * run, wordCount);
	let end = min(first + run, wordCount);
	let locals = 0u;
	let directionals = 0u;
	for (let w = first; w < end; ++w) {
		locals += bitCount(words.values[w]);
		directionals += bitCount(words.values[2048u + w]);
	}
	localCounts[id] = locals;
	directionalCounts[id] = directionals;
	memory_barrier_shared();
	barrier();
	let localAt = 0u;
	let directionalAt = 0u;
	let localTotal = 0u;
	let directionalTotal = 0u;
	for (let t = 0u; t < 64u; ++t) {
		if (t < id) {
			localAt += localCounts[t];
			directionalAt += directionalCounts[t];
		}
		localTotal += localCounts[t];
		directionalTotal += directionalCounts[t];
	}
	for (let w = first; w < end; ++w) {
		let local = words.values[w];
		let directional = words.values[2048u + w];
		for (let b = 0u; b < 32u; ++b) {
			let slot = w * 32u + b;
			if (((local >> b) & 1u) != 0u) {
				if (localAt < grid.maxVisible) {
					list.slots[LIGHT_DIRECTIONALS + localAt] = slot;
					let c = (grid.view * f32vec4(pool.lights[slot].position.xyz, 1.0)).xyz;
					spheres.values[localAt] = f32vec4(c, pool.lights[slot].limit);
				}
				localAt += 1u;
			}
			if (((directional >> b) & 1u) != 0u) {
				if (directionalAt < LIGHT_DIRECTIONALS) { list.slots[directionalAt] = slot; }
				directionalAt += 1u;
			}
		}
	}
	if (id == 0u) {
		let visible = min(localTotal, grid.maxVisible);
		let lit = min(directionalTotal, LIGHT_DIRECTIONALS);
		state.values[0] = visible;
		state.values[1] = lit;
		state.values[2] = localTotal - visible;
		state.values[3] = directionalTotal - lit;
	}
}
)ASL"_asl;

	// Every 4^3 block of cells first reduces the lights to a bit mask, then its cells test only those.
	constexpr auto gridSource = R"ASL(
struct Box { f32vec3 lo; f32vec3 hi; f32vec4 slopes; };
@input (mode = bind, id = "light-spheres", class = storage, access = read) block spheres { f32vec4[] values; };
@output (mode = bind, id = "light-cells", class = storage, access = write) block cells { u32vec2[] headers; };
@output (mode = bind, id = "light-pool", class = storage, access = write) block ids { u32[] words; };
@input (mode = bind, id = "light-state", class = storage, access = read_write) block state { u32[] values; };
workgroup blockMask: u32[128];
// exact: the float exponent of the lowest set bit, m != 0
fn lowestBit(m: u32) -> u32 {
	return (bitcast<u32>(f32(m & (0u - m))) >> 23u) - 127u;
}
fn sliceStart(k: u32) -> f32 {
	if (k == 0u) { return 0.0; }
	if (k >= LIGHT_SLICES) { return 1.0e20; }
	return grid.sliceNear * exp(f32(k - 1u) / grid.sliceScale);
}
fn cellBox(c0: u32vec3, c1: u32vec3) -> Box {
	let s = rectSlopes(
		f32vec2(f32(c0.x), f32(c0.y)) * f32(LIGHT_TILE),
		f32vec2(f32(c1.x), f32(c1.y)) * f32(LIGHT_TILE)
	);
	let z0 = sliceStart(c0.z) * 0.9999;
	let z1 = sliceStart(c1.z) * 1.0001;
	let b: Box;
	b.slopes = s;
	b.lo = f32vec3(min(s.x * z0, s.x * z1), min(s.z * z0, s.z * z1), z0);
	b.hi = f32vec3(max(s.y * z0, s.y * z1), max(s.w * z0, s.w * z1), z1);
	return b;
}
fn touches(i: u32, b: Box) -> bool {
	let c = spheres.values[i].xyz;
	let r = cullRadius(spheres.values[i].w);
	let d = max(b.lo - c, f32vec3(0.0)) + max(c - b.hi, f32vec3(0.0));
	return dot(d, d) <= r * r && sphereInRect(c, r, b.slopes);
}
@compute (local_size = [4, 4, 4])
fn main() {
	let n = min(state.values[0], min(grid.maxVisible, 4096u));
	let wordCount = (n + 31u) / 32u;
	let area = cellBox(workgroup_id * 4u, workgroup_id * 4u + 4u);
	for (let w = local_invocation_index; w < wordCount; w += 64u) {
		let m = 0u;
		let count = min(n - w * 32u, 32u);
		for (let b = 0u; b < count; ++b) {
			if (touches(w * 32u + b, area)) { m |= 1u << b; }
		}
		blockMask[w] = m;
	}
	memory_barrier_shared();
	barrier();
	let c = global_invocation_id;
	if (c.x == 0u && c.y == 0u && c.z == 0u) { state.values[7] = 1u; }
	if (c.x < grid.tiles.x && c.y < grid.tiles.y && c.z < LIGHT_SLICES) {
		let cell = cellBox(c, c + 1u);
		let count = 0u;
		for (let w = 0u; w < wordCount; ++w) {
			let m = blockMask[w];
			for (let k = 0u; k < 32u && m != 0u; ++k) {
				if (touches(min(w * 32u + lowestBit(m), n - 1u), cell)) { count += 1u; }
				m &= m - 1u;
			}
		}
		let first = 0u;
		if (count != 0u) {
			let need = (count + 1u) / 2u;
			first = atomic_add(state.values[4], need);
			if (first + need > grid.poolWords) {
				atomic_add(state.values[5], 1u);
				first = 0u;
				count = 0u;
			}
		}
		// the high half of the count is reserved for decals
		cells.headers[(c.z * grid.tiles.y + c.y) * grid.tiles.x + c.x] = u32vec2(first, count);
		let written = 0u;
		let low = 0u;
		for (let w = 0u; w < wordCount && written < count; ++w) {
			let m = blockMask[w];
			for (let k = 0u; k < 32u && m != 0u; ++k) {
				let i = min(w * 32u + lowestBit(m), n - 1u);
				if (written < count && touches(i, cell)) {
					if ((written & 1u) == 0u) {
						low = i;
					} else {
						ids.words[first + written / 2u] = low | (i << 16u);
					}
					written += 1u;
				}
				m &= m - 1u;
			}
		}
		if ((written & 1u) == 1u) { ids.words[first + written / 2u] = low; }
	}
}
)ASL"_asl;

	const auto sliceScale = static_cast<float>(lightSliceCount - 1uL) / std::log(lightSliceFar / lightSliceNear);

	[[nodiscard]] BufferDesc bytesPerTile(const u64 bytes_) noexcept;

	[[nodiscard]] u64 cellCount(const math::uivec2 extent_) noexcept;

	[[nodiscard]] EffectRef makeGridEffect(const StringView name_, const AslSource body_);
}

LightGridConfig hg::engine::render::graph::clamped(const LightGridConfig config_) noexcept {
	return LightGridConfig {
		.maxVisibleLights = std::clamp<u32>(config_.maxVisibleLights, 1uL, 4096uL),
		.density = std::clamp<u32>(config_.density, 8uL, 128uL)
	};
}

u64 hg::engine::render::graph::lightGridBytes(const math::uivec2 extent_, const LightGridConfig config_) noexcept {
	return cellCount(extent_) * (sizeof(math::uivec2) + u64 { clamped(config_).density } * sizeof(u16));
}

u32 hg::engine::render::graph::lightSliceOf(const float depth_) noexcept {
	if (not (depth_ > lightSliceNear)) {
		return 0uL;
	}

	const auto slice = std::floor(std::log(depth_ / lightSliceNear) * sliceScale) + 1.F;
	return static_cast<u32>(std::min(slice, static_cast<float>(lightSliceCount - 1uL)));
}

LightGridParams hg::engine::render::graph::makeLightGridParams(
	ref<const math::mat4> view_,
	ref<const math::mat4> projection_,
	const u32 lightCount_,
	const math::uivec2 extent_,
	const LightGridConfig config_
) noexcept {
	const auto config = clamped(config_);
	const auto width = static_cast<float>(std::max<u32>(extent_.x, 1uL));
	const auto height = static_cast<float>(std::max<u32>(extent_.y, 1uL));
	return LightGridParams {
		.view = view_,
		.slope = math::fvec4 {
			2.F / (width * projection_[0][0]),
			2.F / (height * projection_[1][1]),
			(-1.F - projection_[2][0]) / projection_[0][0],
			(-1.F - projection_[2][1]) / projection_[1][1]
		},
		.size = math::fvec2 { width, height },
		.tiles = math::uivec2 {
			(extent_.x + lightTileSize - 1uL) / lightTileSize,
			(extent_.y + lightTileSize - 1uL) / lightTileSize
		},
		.lightCount = std::min(lightCount_, maxSceneLights),
		.maxVisibleLights = config.maxVisibleLights,
		.poolWords = static_cast<u32>(cellCount(extent_) * config.density / 2uLL),
		.sliceNear = lightSliceNear,
		.sliceScale = sliceScale
	};
}

LightGridHandles hg::engine::render::graph::declareLightGrid(ref<BlockBuilder> builder_, const LightGridConfig config_) {
	const auto config = clamped(config_);
	return LightGridHandles {
		.list = builder_.resource(
			"lightList",
			BufferDesc { .size = fixedSize((maxDirectionalLights + u64 { config.maxVisibleLights }) * sizeof(u32)) },
			Lifetime::eTransient
		),
		.cells = builder_.resource("lightCells", bytesPerTile(lightSliceCount * sizeof(math::uivec2)), Lifetime::eTransient),
		.pool = builder_.resource(
			"lightPool",
			bytesPerTile(u64 { lightSliceCount } * config.density * sizeof(u16)),
			Lifetime::eTransient
		),
		.state = builder_.resource("lightState", BufferDesc { .size = fixedSize(sizeof(LightGridState)) }, Lifetime::eTransient)
	};
}

LightGridEffects hg::engine::render::graph::makeLightGridEffects() {
	return LightGridEffects {
		.test = makeGridEffect("lightTest", testSource),
		.compact = makeGridEffect("lightCompact", compactSource),
		.grid = makeGridEffect("lightGrid", gridSource)
	};
}

/**/
namespace {
	BufferDesc bytesPerTile(const u64 bytes_) noexcept {
		return BufferDesc {
			.size = SizeRule {
				.mode = SizeRule::Mode::ePerTargetTile,
				.bytes = 0uLL,
				.stride = bytes_,
				.countName = {},
				.capacity = 0uLL,
				.growth = 1.F,
				.tile = lightTileSize
			}
		};
	}

	u64 cellCount(const math::uivec2 extent_) noexcept {
		const auto across = (u64 { extent_.x } + lightTileSize - 1uLL) / lightTileSize;
		const auto down = (u64 { extent_.y } + lightTileSize - 1uLL) / lightTileSize;
		return across * down * lightSliceCount;
	}

	EffectRef makeGridEffect(const StringView name_, const AslSource body_) {
		return makeComputeEffect(name_, { paramsSource, cullSource, body_ });
	}
}
