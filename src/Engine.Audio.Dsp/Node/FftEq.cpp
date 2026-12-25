module;
module Engine.Audio.Dsp;

import Engine.Common;
import std;

import :Node.Kernel;

using namespace hg::engine::audio::dsp;
using namespace hg;

// `prepared`, so this runs off the audio thread and may allocate; running out of memory ends the program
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
	const auto size = format_.stftSize, bins = stftBins(format_);
	auto spectrum = std::vector<std::complex<f32>>(bins);
	for (u32 k = 0; k < bins; ++k) {
		const auto frequency = static_cast<f32>(k) * static_cast<f32>(format_.sampleRate) / static_cast<f32>(size);
		// Bin 0 gives -infinity, which clamps to the first band
		const auto position = std::clamp(std::log2(frequency / 31.25F), 0.F, static_cast<f32>(bandCount - 1u));
		const auto band = std::min(static_cast<u32>(position), bandCount - 2u);
		spectrum[k] = toLinear(std::lerp(bands[band], bands[band + 1u], position - static_cast<f32>(band)));
	}

	/**/

	// Keeps the zero phase impulse response short: flat for |n| <= N/16, cosine taper to 0 at |n| = N/4
	// The N/2 window smooths the mask: strong contrasts between neighbouring bands can miss gain by several dB
	auto impulse = std::vector<f32>(size);
	fft_.inverse(spectrum, impulse);

	const auto flat = size / 16u, end = size / 4u;
	for (u32 n = 0; n < size; ++n) {
		const auto distance = std::min(n, size - n);
		if (distance >= end) {
			impulse[n] = 0.F;

		} else if (distance > flat) {
			const auto t = static_cast<f32>(distance - flat) / static_cast<f32>(end - flat);
			impulse[n] *= .5F + .5F * std::cos(std::numbers::pi_v<f32> * t);
		}
	}
	fft_.forward(impulse, spectrum);

	/**/

	auto gains = std::vector<f32>(bins);
	for (u32 k = 0; k < bins; ++k) {
		gains[k] = spectrum[k].real();
	}
	writeConstantArray<f32>(constants_, gains);
}

void hg::engine::audio::dsp::processFftEq(ref<const ProcessArgs> args_) noexcept {
	const auto bins = stftBins(args_.format);
	const auto target = constantArrayOf<f32>(args_.constants).first(bins);
	const auto state = arrayOf<f32>(args_.state);
	const auto last = state.first(bins);
	auto& primed = state[bins];
	const auto from = primed != 0.F ? std::span<const f32> { last } : target;

	const auto frames = args_.format.blockSize / stftHop(args_.format);
	for (u32 channel = 0; channel < args_.format.channels; ++channel) {
		for (u32 frame = 0; frame < frames; ++frame) {
			const auto t = static_cast<f32>(frame + 1u) / static_cast<f32>(frames);
			const auto offset = static_cast<std::size_t>(channel * frames + frame) * bins * 2u;
			for (u32 k = 0; k < bins; ++k) {
				const auto gain = std::lerp(from[k], target[k], t);
				args_.out[offset + 2u * k] = args_.in[offset + 2u * k] * gain;
				args_.out[offset + 2u * k + 1u] = args_.in[offset + 2u * k + 1u] * gain;
			}
		}
	}

	std::ranges::copy(target, last.begin());
	primed = 1.F;
}
