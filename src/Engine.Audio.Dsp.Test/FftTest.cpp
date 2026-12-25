#include <gtest/gtest.h>

/**/

#include "Signal.hpp"

/**/

import Engine.Audio.Dsp;
import Engine.Common;
import std;

using namespace hg::engine::audio::dsp;
using namespace hg;

namespace hg::test {
	namespace {
		constexpr auto fftSize = minStftSize;
		constexpr auto binCount = fftSize / 2u + 1u;
	}

	TEST(Fft, ImpulseHasUnitMagnitudeInAllBins) {
		const auto fft = RealFft { fftSize };
		auto input = std::vector<f32>(fftSize);
		auto bins = std::vector<std::complex<f32>>(binCount);
		input[3] = 1.F;

		fft.forward(input, bins);

		for (const auto& bin : bins) {
			EXPECT_NEAR(std::abs(bin), 1.F, 1e-5F);
		}
	}

	TEST(Fft, SineOnBinPeaksThere) {
		constexpr auto peakBin = 32u;
		const auto fft = RealFft { fftSize };
		const auto input = sine(fftSize, peakBin, fftSize);
		auto bins = std::vector<std::complex<f32>>(binCount);

		fft.forward(input, bins);

		const auto peak = std::abs(bins[peakBin]);
		EXPECT_NEAR(peak, fftSize / 2.F, 1e-2F);
		for (u32 k = 0; k < binCount; ++k) {
			if (k + 2u <= peakBin || k >= peakBin + 2u) {
				EXPECT_LT(std::abs(bins[k]), 1e-3F * peak) << "bin " << k;
			}
		}
	}

	TEST(Fft, ForwardPhaseAndSign) {
		constexpr auto bin = 32u;
		const auto fft = RealFft { fftSize };
		auto cosine = std::vector<f32>(fftSize);
		for (u32 i = 0; i < fftSize; ++i) {
			cosine[i] = static_cast<f32>(std::cos(2. * std::numbers::pi * bin * i / fftSize));
		}
		auto bins = std::vector<std::complex<f32>>(binCount);

		fft.forward(cosine, bins);
		EXPECT_NEAR(bins[bin].real(), fftSize / 2.F, 1e-2F);
		EXPECT_NEAR(bins[bin].imag(), 0.F, 1e-2F);

		// Negative exponent: a sine sits on the negative imaginary axis
		fft.forward(sine(fftSize, bin, fftSize), bins);
		EXPECT_NEAR(bins[bin].real(), 0.F, 1e-2F);
		EXPECT_NEAR(bins[bin].imag(), -(fftSize / 2.F), 1e-2F);
	}

	TEST(Fft, InverseRestoresForward) {
		for (const auto size : { 4u, 8u, fftSize }) {
			const auto fft = RealFft { size };
			const auto input = noise(size);
			auto bins = std::vector<std::complex<f32>>(size / 2u + 1u);
			auto output = std::vector<f32>(size);

			fft.forward(input, bins);
			fft.inverse(bins, output);

			for (u32 i = 0; i < size; ++i) {
				EXPECT_NEAR(output[i], input[i], 1e-5F) << "size " << size << ", sample " << i;
			}
		}
	}
}
