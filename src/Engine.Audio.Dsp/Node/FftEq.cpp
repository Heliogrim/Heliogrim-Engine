module;
module Engine.Audio.Dsp;

import Engine.Common;
import std;

import :Node.Kernel;

using namespace hg::engine::audio::dsp;
using namespace hg;

void hg::engine::audio::dsp::finalizeFftEq(
	ref<const BlockFormat> format_,
	std::span<const f32> values_,
	std::span<std::byte> constants_,
	ref<const RealFft> fft_
) noexcept {
	constexpr auto bandCount = 10u;
	auto bands = std::array<f32, bandCount> {};
	for (u32 i = 0; i < bandCount; ++i) {
		bands[i] = parameterValue(NodeKind::eFftEq, values_, i);
	}

	// Gain in dB over log2 frequency, held flat outside the outer bands
	auto spectrum = std::array<std::complex<f32>, binCount> {};
	for (u32 k = 0; k < binCount; ++k) {
		const auto frequency = static_cast<f32>(k) * static_cast<f32>(format_.sampleRate) / static_cast<f32>(fftSize);
		// Bin 0 gives -infinity, which clamps to the first band
		const auto position = std::clamp(std::log2(frequency / 31.25F), 0.F, static_cast<f32>(bandCount - 1u));
		const auto band = std::min(static_cast<u32>(position), bandCount - 2u);
		spectrum[k] = toLinear(std::lerp(bands[band], bands[band + 1u], position - static_cast<f32>(band)));
	}

	/**/

	// Keeps the zero phase impulse response short: flat for |n| <= N/16, cosine taper to 0 at |n| = N/4
	// The N/2 window smooths the mask: strong contrasts between neighbouring bands can miss gain by several dB
	auto impulse = std::array<f32, fftSize> {};
	fft_.inverse(spectrum, impulse);

	constexpr auto flat = fftSize / 16u, end = fftSize / 4u;
	for (u32 n = 0; n < fftSize; ++n) {
		const auto distance = std::min(n, fftSize - n);
		if (distance >= end) {
			impulse[n] = 0.F;

		} else if (distance > flat) {
			const auto t = static_cast<f32>(distance - flat) / static_cast<f32>(end - flat);
			impulse[n] *= .5F + .5F * std::cos(std::numbers::pi_v<f32> * t);
		}
	}
	fft_.forward(impulse, spectrum);

	/**/

	auto gains = EqGains {};
	for (u32 k = 0; k < binCount; ++k) {
		gains[k] = spectrum[k].real();
	}
	writeConstants(constants_, gains);
}

void hg::engine::audio::dsp::processFftEq(ref<const ProcessArgs> args_) noexcept {
	const auto& target = constantsOf<EqGains>(args_.constants);
	auto& state = *stateOf<FftEqState>(args_.state);
	const auto& from = state.primed ? state.last : target;

	const auto frames = args_.format.blockSize / hopSize;
	for (u32 channel = 0; channel < args_.format.channels; ++channel) {
		for (u32 frame = 0; frame < frames; ++frame) {
			const auto t = static_cast<f32>(frame + 1u) / static_cast<f32>(frames);
			const auto offset = static_cast<std::size_t>(channel * frames + frame) * binCount * 2u;
			for (u32 k = 0; k < binCount; ++k) {
				const auto gain = std::lerp(from[k], target[k], t);
				args_.out[offset + 2u * k] = args_.in[offset + 2u * k] * gain;
				args_.out[offset + 2u * k + 1u] = args_.in[offset + 2u * k + 1u] * gain;
			}
		}
	}

	state.last = target;
	state.primed = true;
}
