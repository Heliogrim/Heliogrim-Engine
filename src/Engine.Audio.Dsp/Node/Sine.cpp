module;
module Engine.Audio.Dsp;

import Engine.Common;
import std;

import :Node.Kernel;

using namespace hg::engine::audio::dsp;
using namespace hg;

void hg::engine::audio::dsp::finalizeSine(
	ref<const BlockFormat> format_,
	std::span<const f32> values_,
	std::span<std::byte> constants_,
	ref<const Transforms>
) noexcept {
	writeConstants<SineConstants>(
		constants_,
		{
			.increment = static_cast<f64>(parameterValue(NodeKind::eSine, values_, 0u)) / format_.sampleRate,
			.gain = toLinear(parameterValue(NodeKind::eSine, values_, 1u))
		}
	);
}

void hg::engine::audio::dsp::processSine(ref<const ProcessArgs> args_) noexcept {
	const auto& target = constantsOf<SineConstants>(args_.constants);
	auto& state = *stateOf<SineState>(args_.state);
	const auto from = state.primed ? state.last : target;

	const auto blockSize = args_.format.blockSize;
	const auto step = 1. / blockSize;
	auto phase = state.phase;
	for (u32 i = 0; i < blockSize; ++i) {
		const auto t = (i + 1u) * step;
		const auto gain = std::lerp(from.gain, target.gain, static_cast<f32>(t));
		args_.out[i] = gain * static_cast<f32>(std::sin(2. * std::numbers::pi * phase));

		phase += std::lerp(from.increment, target.increment, t);
		phase -= std::floor(phase);
	}

	for (u32 channel = 1; channel < args_.format.channels; ++channel) {
		std::copy_n(args_.out, blockSize, args_.out + channel * blockSize);
	}

	state.last = target;
	state.phase = phase;
	state.primed = true;
}
