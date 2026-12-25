#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::test {
	template <std::ranges::input_range Values>
	[[nodiscard]] bool allFinite(ref<const Values> values_) {
		return std::ranges::all_of(values_, [](const auto value_) { return std::isfinite(value_); });
	}

	[[nodiscard]] inline std::vector<f32> noise(const std::size_t count_) {
		auto engine = std::mt19937 { 0x5EEDu };
		auto distribution = std::uniform_real_distribution<f32> { -1.F, 1.F };

		auto signal = std::vector<f32>(count_);
		for (auto& sample : signal) {
			sample = distribution(engine);
		}
		return signal;
	}

	[[nodiscard]] inline std::vector<f32> sine(const std::size_t count_, const f64 frequency_, const f64 sampleRate_, const f32 amplitude_ = 1.F) {
		auto signal = std::vector<f32>(count_);
		for (std::size_t i = 0; i < count_; ++i) {
			const auto phase = 2. * std::numbers::pi * frequency_ * static_cast<f64>(i) / sampleRate_;
			signal[i] = amplitude_ * static_cast<f32>(std::sin(phase));
		}
		return signal;
	}

	/** RMS level in dB (0 dB = RMS of 1) of everything after the first `settle_` samples. */
	[[nodiscard]] inline f64 levelDb(std::span<const f32> signal_, const std::size_t settle_) {
		const auto window = signal_.subspan(settle_);
		auto sum = 0.;
		for (const auto sample : window) {
			sum += static_cast<f64>(sample) * static_cast<f64>(sample);
		}
		return 10. * std::log10(sum / static_cast<f64>(window.size()));
	}

	/** Frequency of a periodic signal from its linearly interpolated rising zero crossings; 0 if there are fewer than two. */
	[[nodiscard]] inline f64 zeroCrossingFrequency(std::span<const f32> signal_, const f64 sampleRate_) {
		auto first = 0., last = 0.;
		std::size_t count = 0;
		for (std::size_t i = 1; i < signal_.size(); ++i) {
			if (signal_[i - 1] >= 0.F || signal_[i] < 0.F) {
				continue;
			}

			last = static_cast<f64>(i - 1) + static_cast<f64>(signal_[i - 1]) / static_cast<f64>(signal_[i - 1] - signal_[i]);
			if (count++ == 0) {
				first = last;
			}
		}
		return count < 2 ? 0. : static_cast<f64>(count - 1) * sampleRate_ / (last - first);
	}
}
