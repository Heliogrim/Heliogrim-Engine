module;
module Engine.Audio.Dsp;

import Engine.Common;
import std;

using namespace hg::engine::audio::dsp;
using namespace hg;

RealFft::RealFft(const u32 size_) :
	_size(size_),
	_twiddles(size_ / 2u) {
	for (u32 k = 0; k < size_ / 2u; ++k) {
		const auto angle = -2. * std::numbers::pi * k / size_;
		_twiddles[k] = { static_cast<f32>(std::cos(angle)), static_cast<f32>(std::sin(angle)) };
	}
}

void RealFft::forward(std::span<const f32> in_, std::span<std::complex<f32>> bins_) const noexcept {
	const auto half = _size / 2u;

	// Even samples go to the real part, odd samples to the imaginary part
	for (u32 n = 0; n < half; ++n) {
		bins_[n] = { in_[2u * n], in_[2u * n + 1u] };
	}
	transform(bins_.first(half));

	/**/

	// Split into the spectra of the even and odd samples; `half` aliases 0 on the way in
	bins_[half] = bins_[0];
	for (u32 k = 0; k <= half / 2u; ++k) {
		const auto low = bins_[k];
		const auto high = std::conj(bins_[half - k]);

		const auto even = .5F * (low + high);
		const auto odd = _twiddles[k] * std::complex<f32> { 0.F, -.5F } * (low - high);

		bins_[k] = even + odd;
		bins_[half - k] = std::conj(even - odd);
	}
}

void RealFft::inverse(std::span<std::complex<f32>> bins_, std::span<f32> out_) const noexcept {
	const auto half = _size / 2u;

	for (u32 k = 0; k <= half / 2u; ++k) {
		const auto low = bins_[k];
		const auto high = std::conj(bins_[half - k]);

		const auto even = .5F * (low + high);
		const auto odd = std::conj(_twiddles[k]) * std::complex<f32> { 0.F, .5F } * (low - high);

		// Conjugated, so the forward transform below runs backwards
		bins_[k] = std::conj(even + odd);
		bins_[half - k] = even - odd;
	}
	transform(bins_.first(half));

	const auto scale = 1.F / static_cast<f32>(half);
	for (u32 n = 0; n < half; ++n) {
		out_[2u * n] = scale * bins_[n].real();
		out_[2u * n + 1u] = -scale * bins_[n].imag();
	}
}

void RealFft::transform(std::span<std::complex<f32>> data_) const noexcept {
	const auto count = static_cast<u32>(data_.size());

	// Bit reversal permutation
	for (u32 i = 1, j = 0; i < count; ++i) {
		auto bit = count >> 1u;
		for (; j & bit; bit >>= 1u) {
			j ^= bit;
		}
		j ^= bit;

		if (i < j) {
			std::swap(data_[i], data_[j]);
		}
	}

	/**/

	// Radix-2 decimation in time
	for (u32 length = 2; length <= count; length <<= 1u) {
		const auto stride = _size / length;
		for (u32 base = 0; base < count; base += length) {
			for (u32 k = 0; k < length / 2u; ++k) {
				const auto even = data_[base + k];
				const auto odd = data_[base + k + length / 2u] * _twiddles[k * stride];

				data_[base + k] = even + odd;
				data_[base + k + length / 2u] = even - odd;
			}
		}
	}
}
