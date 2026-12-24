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
	TEST(Stft, RoundTripDelaysByLatency) {
		static_assert(stftLatency == 768u);
		static_assert(std::is_trivially_destructible_v<AnalysisState> && std::is_trivially_destructible_v<SynthesisState>);

		const auto fft = RealFft { fftSize };
		const auto input = noise(16u * 512u);

		for (const auto blockSize : { 256u, 512u }) {
			auto analysis = AnalysisState {};
			auto synthesis = SynthesisState {};
			auto frames = std::vector<std::complex<f32>>(blockSize / hopSize * binCount);
			auto output = std::vector<f32>(input.size());

			for (std::size_t offset = 0; offset < input.size(); offset += blockSize) {
				analyse(fft, analysis, std::span { input }.subspan(offset, blockSize), frames);
				synthesise(fft, synthesis, frames, std::span { output }.subspan(offset, blockSize));
			}

			for (std::size_t i = 0; i < output.size(); ++i) {
				const auto expected = i < stftLatency ? 0.F : input[i - stftLatency];
				ASSERT_NEAR(output[i], expected, 1e-4F) << "block " << blockSize << ", sample " << i;
			}
		}
	}

	TEST(Signal, MeasuresLevelAndFrequencyOfSine) {
		const auto signal = sine(48000u, 997., 48000., .5F);

		EXPECT_NEAR(levelDb(signal, 1000u), -9.03, 1e-2);
		EXPECT_NEAR(zeroCrossingFrequency(signal, 48000.), 997., 1e-2);
	}
}
