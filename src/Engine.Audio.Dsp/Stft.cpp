module;
module Engine.Audio.Dsp;

import Engine.Common;
import std;

using namespace hg::engine::audio::dsp;
using namespace hg;

namespace {
	[[nodiscard]] std::array<f32, fftSize> makeWindow() noexcept;

	// Square root of the periodic Hann window; built during static initialisation, so no guard on the audio thread
	const auto window = makeWindow();
}

void hg::engine::audio::dsp::analyse(
	ref<const RealFft> fft_,
	ref<AnalysisState> state_,
	std::span<const f32> block_,
	std::span<std::complex<f32>> frames_
) noexcept {
	auto frame = std::array<f32, fftSize> {};
	for (std::size_t offset = 0, bin = 0; offset < block_.size(); offset += hopSize, bin += binCount) {
		std::ranges::copy(state_.history, frame.begin());
		std::ranges::copy(block_.subspan(offset, hopSize), frame.begin() + stftLatency);
		std::ranges::copy(std::span { frame }.subspan(hopSize), state_.history.begin());

		for (u32 i = 0; i < fftSize; ++i) {
			frame[i] *= window[i];
		}
		fft_.forward(frame, frames_.subspan(bin, binCount));
	}
}

void hg::engine::audio::dsp::synthesise(
	ref<const RealFft> fft_,
	ref<SynthesisState> state_,
	std::span<std::complex<f32>> frames_,
	std::span<f32> block_
) noexcept {
	auto frame = std::array<f32, fftSize> {};
	for (std::size_t offset = 0, bin = 0; offset < block_.size(); offset += hopSize, bin += binCount) {
		fft_.inverse(frames_.subspan(bin, binCount), frame);

		// Both windows multiply to a Hann window, which sums to 2 at this overlap
		for (u32 i = 0; i < fftSize; ++i) {
			frame[i] *= .5F * window[i];
		}
		for (u32 i = 0; i < stftLatency; ++i) {
			frame[i] += state_.overlap[i];
		}

		std::ranges::copy(std::span { frame }.first(hopSize), block_.subspan(offset).begin());
		std::ranges::copy(std::span { frame }.subspan(hopSize), state_.overlap.begin());
	}
}

/**/

namespace {
	std::array<f32, fftSize> makeWindow() noexcept {
		auto result = std::array<f32, fftSize> {};
		for (u32 i = 0; i < fftSize; ++i) {
			result[i] = static_cast<f32>(std::sin(std::numbers::pi * i / fftSize));
		}
		return result;
	}
}
