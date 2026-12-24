module;
module Engine.Audio.Dsp;

import Engine.Common;
import std;

import :Node.Kernel;

using namespace hg::engine::audio::dsp;
using namespace hg;

namespace {
	/** Bilinear transform with prewarped cutoff; `Kind_` selects the numerator. */
	template <NodeKind Kind_>
	[[nodiscard]] BiquadCoefficients makeBiquad(ref<const BlockFormat> format_, std::span<const f32> values_) noexcept;
}

void hg::engine::audio::dsp::finalizeLowPass(
	ref<const BlockFormat> format_,
	std::span<const f32> values_,
	std::span<std::byte> constants_,
	ref<const RealFft>
) noexcept {
	writeConstants(constants_, makeBiquad<NodeKind::eLowPass>(format_, values_));
}

void hg::engine::audio::dsp::finalizeHighPass(
	ref<const BlockFormat> format_,
	std::span<const f32> values_,
	std::span<std::byte> constants_,
	ref<const RealFft>
) noexcept {
	writeConstants(constants_, makeBiquad<NodeKind::eHighPass>(format_, values_));
}

void hg::engine::audio::dsp::processBiquad(ref<const ProcessArgs> args_) noexcept {
	const auto& target = constantsOf<BiquadCoefficients>(args_.constants);
	auto& state = *stateOf<FilterState>(args_.state);
	const auto from = state.primed ? state.last : target;

	const auto blockSize = args_.format.blockSize;
	const auto step = 1. / blockSize;
	for (u32 channel = 0; channel < args_.format.channels; ++channel) {
		auto [first, second] = state.delay[channel];
		for (u32 i = 0; i < blockSize; ++i) {
			const auto t = (i + 1u) * step;
			auto c = BiquadCoefficients {};
			for (u32 k = 0; k < c.size(); ++k) {
				c[k] = from[k] + (target[k] - from[k]) * t;
			}

			// Transposed direct form II
			const auto x = static_cast<f64>(args_.in[channel * blockSize + i]);
			const auto y = c[0] * x + first;
			first = c[1] * x - c[3] * y + second;
			second = c[2] * x - c[4] * y;
			args_.out[channel * blockSize + i] = static_cast<f32>(y);
		}
		// NaN would otherwise stay in the recursion for good, and a state above the `f32` range gives infinite output
		constexpr auto limit = static_cast<f64>(std::numeric_limits<f32>::max());
		const auto valid = std::abs(first) <= limit && std::abs(second) <= limit;
		state.delay[channel] = { valid ? first : 0., valid ? second : 0. };
	}

	state.last = target;
	state.primed = true;
}

/**/

namespace {
	template <NodeKind Kind_>
	BiquadCoefficients makeBiquad(ref<const BlockFormat> format_, std::span<const f32> values_) noexcept {
		const auto rate = static_cast<f64>(format_.sampleRate);
		const auto cutoff = std::min(static_cast<f64>(parameterValue(Kind_, values_, 0u)), .49 * rate);
		const auto q = static_cast<f64>(parameterValue(Kind_, values_, 1u));

		const auto omega = 2. * std::numbers::pi * cutoff / rate;
		const auto cosine = std::cos(omega);
		const auto alpha = std::sin(omega) / (2. * q);

		const auto a0 = 1. + alpha;
		const auto b1 = Kind_ == NodeKind::eHighPass ? -(1. + cosine) : 1. - cosine;
		const auto b0 = std::abs(b1) / 2.;
		return { b0 / a0, b1 / a0, b0 / a0, -2. * cosine / a0, (1. - alpha) / a0 };
	}
}
