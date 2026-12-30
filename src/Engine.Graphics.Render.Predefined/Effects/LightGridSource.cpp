module;

module Engine.Graphics.Render.Predefined;

import Engine.Accel.Lang;
import Engine.Common;

using namespace hg::engine::accel::lang;
using namespace hg::engine;
using namespace hg;

namespace {
	// `LightGridParams` and `GlslLight` mirror the block and the struct
	constexpr auto gridSource = R"ASL(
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

	constexpr auto readSource = R"ASL(
@input (mode = bind, id = "light-list", class = storage, access = read) block list { u32[] slots; };
@input (mode = bind, id = "light-cells", class = storage, access = read) block cells { u32vec2[] headers; };
@input (mode = bind, id = "light-pool", class = storage, access = read) block ids { u32[] words; };
@input (mode = bind, id = "light-state", class = storage, access = read) block state { u32[] values; };

// First pool word and light count of the pixel's cell; empty while the grid was not built.
fn lightCell(pixel: u32vec2, depth: f32) -> u32vec2 {
	if (state.values[7] == 0u) { return u32vec2(0u, 0u); }
	let slice = 0u;
	if (depth > grid.sliceNear) {
		slice = u32(min(floor(log(depth / grid.sliceNear) * grid.sliceScale) + 1.0, f32(LIGHT_SLICES - 1u)));
	}
	let x = min(pixel.x / LIGHT_TILE, grid.tiles.x - 1u);
	let y = min(pixel.y / LIGHT_TILE, grid.tiles.y - 1u);
	let header = cells.headers[(slice * grid.tiles.y + y) * grid.tiles.x + x];
	return u32vec2(header.x, min(header.y & 0xffffu, state.values[0]));
}

fn lightSlot(cell: u32vec2, index: u32) -> u32 {
	let word = ids.words[min(cell.x + index / 2u, grid.poolWords - 1u)];
	let id = (word >> ((index & 1u) * 16u)) & 0xffffu;
	// a cell lists only visible lights
	return list.slots[LIGHT_DIRECTIONALS + min(id, state.values[0] - 1u)];
}
)ASL"_asl;
}

AslSource engine::render::lightGridSource() noexcept {
	return gridSource;
}

AslSource engine::render::lightGridReadSource() noexcept {
	return readSource;
}
