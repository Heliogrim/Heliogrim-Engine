module;
module Engine.Audio.Dsp;

import Engine.Common;
import std;

import :Node.Kernel;

using namespace hg::engine::audio::dsp;
using namespace hg;

void hg::engine::audio::dsp::finalizeGain(
	ref<const BlockFormat>,
	std::span<const f32> values_,
	std::span<std::byte> constants_,
	ref<const Transforms>
) noexcept {
	writeConstants<f32>(constants_, toLinear(parameterValue(NodeKind::eGain, values_, 0u)));
}

void hg::engine::audio::dsp::processGain(ref<const ProcessArgs> args_) noexcept {
	const auto target = constantsOf<f32>(args_.constants);
	auto& state = *stateOf<GainState>(args_.state);
	const auto from = state.primed ? state.last : target;

	const auto blockSize = args_.format.blockSize;
	const auto step = 1.F / static_cast<f32>(blockSize);
	for (u32 channel = 0; channel < args_.format.channels; ++channel) {
		for (u32 i = 0; i < blockSize; ++i) {
			const auto sample = channel * blockSize + i;
			args_.out[sample] = args_.in[sample] * std::lerp(from, target, static_cast<f32>(i + 1u) * step);
		}
	}

	state.last = target;
	state.primed = true;
}
