module;
module Engine.Audio.Dsp;

import Engine.Common;
import std;

using namespace hg::engine::audio::dsp;
using namespace hg;

void hg::engine::audio::dsp::stftWindow(std::span<f32> window_) noexcept {
	const auto size = static_cast<f64>(window_.size());
	for (auto i = 0uz; i < window_.size(); ++i) {
		window_[i] = static_cast<f32>(std::sin(std::numbers::pi * static_cast<f64>(i) / size));
	}
}

void hg::engine::audio::dsp::analyse(
	ref<const RealFft> fft_,
	std::span<f32> history_,
	std::span<const f32> window_,
	std::span<f32> scratch_,
	std::span<const f32> block_,
	std::span<std::complex<f32>> frames_
) noexcept {
	const auto size = window_.size(), hop = size - history_.size(), bins = size / 2uz + 1uz;
	const auto frame = scratch_.first(size);
	for (std::size_t offset = 0, bin = 0; offset < block_.size(); offset += hop, bin += bins) {
		std::ranges::copy(history_, frame.begin());
		std::ranges::copy(block_.subspan(offset, hop), frame.begin() + history_.size());
		std::ranges::copy(frame.subspan(hop), history_.begin());

		for (auto i = 0uz; i < size; ++i) {
			frame[i] *= window_[i];
		}
		fft_.forward(frame, frames_.subspan(bin, bins));
	}
}

void hg::engine::audio::dsp::synthesise(
	ref<const RealFft> fft_,
	std::span<f32> overlap_,
	std::span<const f32> window_,
	std::span<f32> scratch_,
	std::span<std::complex<f32>> frames_,
	std::span<f32> block_
) noexcept {
	const auto size = window_.size(), hop = size - overlap_.size(), bins = size / 2uz + 1uz;
	const auto frame = scratch_.first(size);

	// Both windows multiply to a Hann window, which sums to size / (2 hop) at this overlap
	const auto scale = 2.F * static_cast<f32>(hop) / static_cast<f32>(size);
	for (std::size_t offset = 0, bin = 0; offset < block_.size(); offset += hop, bin += bins) {
		fft_.inverse(frames_.subspan(bin, bins), frame);

		for (auto i = 0uz; i < size; ++i) {
			frame[i] *= scale * window_[i];
		}
		for (auto i = 0uz; i < overlap_.size(); ++i) {
			frame[i] += overlap_[i];
		}

		std::ranges::copy(frame.first(hop), block_.subspan(offset).begin());
		std::ranges::copy(frame.subspan(hop), overlap_.begin());
	}
}
