module;
module Engine.Audio.Dsp;

import Engine.Common;
import std;

import :Node.Kernel;

using namespace hg::engine::audio::dsp;
using namespace hg;

namespace {
	/** Passes its input through, so a band without history needs no computation. */
	[[nodiscard]] bool isFlat(ref<const BiquadCoefficients> biquad_) noexcept;
}

void hg::engine::audio::dsp::finalizeParametricEq(
	ref<const BlockFormat> format_,
	std::span<const f32> values_,
	std::span<std::byte> constants_,
	ref<const Transforms>
) noexcept {
	auto bands = std::array<Band, parametricEqBands> {};
	for (u32 band = 0; band < parametricEqBands; ++band) {
		const auto value = [values_, band](const u32 field_) {
			return parameterValue(NodeKind::eParametricEq, values_, band * 4u + field_);
		};
		bands[band] = { static_cast<BandType>(std::lround(value(0u))), value(1u), value(2u), value(3u) };
		// Above half the rate there is nothing to shape; solving a band there would cost the one below it its gain
		if (bands[band].type != BandType::eLowShelf && bands[band].frequency > .5 * format_.sampleRate) {
			bands[band].type = BandType::eOff;
		}
	}

	solveBells(bands, format_.sampleRate);

	auto biquads = ParametricEqBiquads {};
	for (u32 band = 0; band < parametricEqBands; ++band) {
		biquads[band] = designBand(bands[band], format_.sampleRate);
	}
	writeConstants(constants_, biquads);
}

void hg::engine::audio::dsp::processParametricEq(ref<const ProcessArgs> args_) noexcept {
	const auto& target = constantsOf<ParametricEqBiquads>(args_.constants);
	auto& state = *stateOf<ParametricEqState>(args_.state);
	const auto& from = state.primed ? state.last : target;

	const auto blockSize = args_.format.blockSize;
	const auto step = 1. / blockSize;
	constexpr auto limit = static_cast<f64>(std::numeric_limits<f32>::max());
	for (u32 channel = 0; channel < args_.format.channels; ++channel) {
		auto& history = state.history[channel];

		// A band that is switched off still rings; once that has died away, its output is its input
		auto skipped = std::array<bool, parametricEqBands> {};
		for (u32 band = 0; band < parametricEqBands; ++band) {
			const auto& [x1, x2, y1, y2] = history[band];
			skipped[band] = isFlat(from[band]) && isFlat(target[band]) && std::abs(x1 - y1) < 1e-7 && std::abs(x2 - y2) < 1e-7;
		}

		for (u32 i = 0; i < blockSize; ++i) {
			const auto t = (i + 1u) * step;
			auto v = static_cast<f64>(args_.in[channel * blockSize + i]);
			for (u32 band = 0; band < parametricEqBands; ++band) {
				auto& [x1, x2, y1, y2] = history[band];
				if (skipped[band]) {
					// Both delays follow the signal, so a later switch-on continues from it
					y2 = x2 = x1;
					y1 = x1 = v;
					continue;
				}

				auto c = BiquadCoefficients {};
				for (u32 k = 0; k < c.size(); ++k) {
					c[k] = from[band][k] + (target[band][k] - from[band][k]) * t;
				}

				// Direct form I: the delays hold signal values, which stay valid while the coefficients move
				const auto y = c[0] * v + c[1] * x1 + c[2] * x2 - c[3] * y1 - c[4] * y2;
				x2 = x1;
				x1 = v;
				y2 = y1;
				y1 = y;
				v = y;
			}

			// NaN would otherwise stay in the recursion for good, and an output above the `f32` range is infinite
			if (not (std::abs(v) <= limit)) {
				v = 0.;
				history = {};
			}

			args_.out[channel * blockSize + i] = static_cast<f32>(v);
		}
	}

	state.last = target;
	state.primed = true;
}

/**/

namespace {
	bool isFlat(ref<const BiquadCoefficients> biquad_) noexcept {
		const auto& [b0, b1, b2, a1, a2] = biquad_;
		return b0 == 1. && b1 == a1 && b2 == a2;
	}
}
