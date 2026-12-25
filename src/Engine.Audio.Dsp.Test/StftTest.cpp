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
		// A multiple of every block size here
		const auto input = noise(64u * 768u);

		for (const auto size : { 1024u, 2048u, 4096u, 8192u, 16384u, 32768u }) {
			const auto fft = RealFft { size };
			auto window = std::vector<f32>(size);
			stftWindow(window);
			auto scratch = std::vector<f32>(size);

			for (const auto blockSize : { 256u, 512u, 768u, 4096u }) {
				const auto format = BlockFormat { 48000u, blockSize, 1u, size };
				const auto latency = std::size_t { stftLatency(format) };
				auto history = std::vector<f32>(latency);
				auto overlap = std::vector<f32>(latency);
				auto frames = std::vector<std::complex<f32>>(blockSize / stftHop(format) * stftBins(format));
				auto output = std::vector<f32>(input.size());

				for (std::size_t offset = 0; offset < input.size(); offset += blockSize) {
					analyse(fft, history, window, scratch, std::span { input }.subspan(offset, blockSize), frames);
					synthesise(fft, overlap, window, scratch, frames, std::span { output }.subspan(offset, blockSize));
				}

				for (std::size_t i = 0; i < output.size(); ++i) {
					const auto expected = i < latency ? 0.F : input[i - latency];
					ASSERT_NEAR(output[i], expected, 1e-5F) << "size " << size << ", block " << blockSize << ", sample " << i;
				}
			}
		}
	}

	TEST(Signal, MeasuresLevelAndFrequencyOfSine) {
		const auto signal = sine(48000u, 997., 48000., .5F);

		EXPECT_NEAR(levelDb(signal, 1000u), -9.03, 1e-2);
		EXPECT_NEAR(zeroCrossingFrequency(signal, 48000.), 997., 1e-2);
	}
}
