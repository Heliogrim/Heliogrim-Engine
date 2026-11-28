#include "PipelineStateKey.hpp"

import Engine.Accel.Compile;
import Engine.Accel.Lang;
import Engine.Accel.Pipeline;
import Engine.Common;
import Engine.Graphics.Types;
import std;

using namespace hg::engine::accel;
using namespace hg;

size_t PipelineStateKeyHash::operator()(ref<const PipelineStateKey> key_) const noexcept {
	size_t seed = lang::ir::PipelineKeyHash {}(key_.shaders);
	hash::hashCombine(seed, static_cast<u64>(key_.kind), hashOf(key_.state), key_.features);
	return seed;
}

void hg::engine::accel::writeKeyBytes(ref<const lang::ir::PipelineKey> key_, ref<Vector<u8>> out_) {
	writeLe(out_, static_cast<u32>(key_.stages.size()));
	for (const auto& stage : key_.stages) {
		writeLe(out_, stage.mod);
		writeLe(out_, stage.toggles);
		writeLe(out_, stage.outputs);
	}

	writeLe(out_, key_.follows);
	writeLe(out_, key_.tier);
}

void hg::engine::accel::writeKeyBytes(ref<const PipelineStateKey> key_, ref<Vector<u8>> out_) {
	writeKeyBytes(key_.shaders, out_);
	writeLe(out_, key_.kind);

	const auto& state = key_.state;
	const auto& raster = state.raster;

	writeLe(out_, static_cast<u32>(state.colorFormats.size()));
	for (const auto format : state.colorFormats) {
		writeLe(out_, format);
	}

	writeLe(out_, state.depthFormat);
	writeLe(out_, state.stencilFormat);
	writeLe(out_, state.samples);
	writeLe(out_, state.viewMask);

	writeLe(out_, raster.depthCompareOp);
	writeLe(out_, raster.stencilCompareOp);
	writeLe(out_, raster.stencilFailOp);
	writeLe(out_, raster.stencilPassOp);
	writeLe(out_, raster.stencilDepthFailOp);
	writeLe(out_, raster.stencilCompareMask);
	writeLe(out_, raster.stencilWriteMask);
	writeLe(out_, raster.topology);
	writeLe(out_, raster.culling);
	writeLe(out_, raster.mode);
	writeLe(out_, raster.winding);

	writeLe(out_, static_cast<u32>(raster.blend.size()));
	for (const auto& blend : raster.blend) {
		writeLe(out_, static_cast<u8>(blend.enabled ? 1u : 0u));
		writeLe(out_, blend.srcColor);
		writeLe(out_, blend.dstColor);
		writeLe(out_, blend.colorOp);
		writeLe(out_, blend.srcAlpha);
		writeLe(out_, blend.dstAlpha);
		writeLe(out_, blend.alphaOp);
		writeLe(out_, blend.writeMask);
	}
}

u64 hg::engine::accel::diskHashOf(const std::span<const u8> keyBytes_) noexcept {
	auto hasher = lang::ir::ContentHasher {};
	hasher.put(keyBytes_);
	return hasher.value;
}
