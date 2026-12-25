#pragma once

#include <gtest/gtest.h>

/**/

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Audio.Dsp;
import Engine.Common;
import std;
#endif

namespace hg::test {
	using namespace hg::engine::audio::dsp;

	inline constexpr u32 rates[] { 44100u, 48000u, 96000u };

	inline constexpr auto octaves = 10uz;
	inline constexpr auto gridSize = 200uz;

	struct Curve {
		std::string_view name;
		std::array<f32, octaves> gains;
	};

	inline constexpr std::array<Curve, 3> curves {
		Curve { "smile", { 12.F, 8.F, 4.F, 0.F, -4.F, -4.F, 0.F, 4.F, 8.F, 12.F } },
		Curve { "alternating", { 12.F, -12.F, 12.F, -12.F, 12.F, -12.F, 12.F, -12.F, 12.F, -12.F } },
		Curve { "step", { -24.F, -24.F, -24.F, -24.F, 24.F, 24.F, 24.F, 24.F, 24.F, 24.F } }
	};

	struct alignas(64) CacheLine {
		std::array<std::byte, 64> bytes;
	};

	/** Drives one node block by block; spectral nodes are wrapped in an analysis and a synthesis node. */
	class NodeRun {
	public:
		/** A `blockSize_` of 0 takes `defaultBlockSize`. */
		NodeRun(const NodeKind kind_, const u32 sampleRate_, const u32 channels_ = 1u, const u32 blockSize_ = 0u);

	private:
		ref<const NodeInfo> _info;
		BlockFormat _format;

		Transforms _transforms;
		std::vector<f32> _window;

		std::vector<CacheLine> _constants;
		u32 _generation;
		std::vector<CacheLine> _state;

		std::unique_ptr<NodeRun> _analysis;
		std::unique_ptr<NodeRun> _synthesis;

	public:
		void finalize(const std::vector<f32>& values_);

		/** `input_` is planar and a whole number of blocks long. */
		[[nodiscard]] std::vector<f32> run(std::span<const f32> input_);

		[[nodiscard]] std::span<const std::byte> constants() const;

		/** One block; `in_` may be null. */
		void process(ptr<const f32> in_, ptr<f32> out_);
	};

	/** Parameters of a Parametric EQ with one bell per octave from 31.25 Hz. */
	[[nodiscard]] inline std::vector<f32> octaveBellValues(ref<const std::array<f32, octaves>> gains_) {
		auto result = std::vector<f32> {};
		for (auto i = 0uz; i < octaves; ++i) {
			const auto type = static_cast<f32>(std::to_underlying(BandType::eBell));
			result.append_range(std::array { type, 31.25F * static_cast<f32>(1u << i), gains_[i], 1.414F });
		}
		return result;
	}

	/** At least one second, a whole number of blocks. */
	[[nodiscard]] std::size_t oneSecond(const u32 sampleRate_);

	[[nodiscard]] f32 largestStep(std::span<const f32> signal_);

	/** Square wave just below the `f32` range. */
	[[nodiscard]] std::vector<f32> hugeSquare(const std::size_t count_, const std::size_t period_);

	/** Two mono signals as a planar stereo stream of `blockSize_` blocks. */
	[[nodiscard]] std::vector<f32> planarStereo(std::span<const f32> left_, std::span<const f32> right_, const std::size_t blockSize_);

	/** Evenly spaced in log frequency from 20 Hz to 20 kHz. */
	[[nodiscard]] inline f64 gridFrequency(const std::size_t index_) {
		return 20. * std::pow(1000., static_cast<f64>(index_) / (gridSize - 1uz));
	}

	/** Response of the analog prototype of the band. */
	[[nodiscard]] inline f64 analogDb(ref<const Band> band_, const f64 frequency_) {
		const auto a = std::pow(10., band_.gain / 40.);
		const auto q = band_.q;
		const auto s = std::complex<f64> { 0., frequency_ / band_.frequency };
		const auto shelf = s * std::sqrt(a) / q;

		auto response = std::complex<f64> { 1., 0. };
		if (band_.type == BandType::eBell) {
			response = (s * s + s * a / q + 1.) / (s * s + s / (a * q) + 1.);

		} else if (band_.type == BandType::eLowShelf) {
			response = a * (s * s + shelf + a) / (a * s * s + shelf + 1.);

		} else if (band_.type == BandType::eHighShelf) {
			response = a * (a * s * s + shelf + 1.) / (s * s + shelf + a);

		} else if (band_.type == BandType::eNotch) {
			response = (s * s + 1.) / (s * s + s / q + 1.);
		}
		return 20. * std::log10(std::abs(response));
	}

	/** Sum of the analog prototypes of the bands. */
	[[nodiscard]] inline f64 analogSumDb(std::span<const Band> bands_, const f64 frequency_) {
		auto sum = 0.;
		for (ref<const Band> band : bands_) {
			sum += analogDb(band, frequency_);
		}
		return sum;
	}

	/** Ten octave bells from 31.25 Hz. */
	[[nodiscard]] inline std::array<Band, octaves> octaveBells(ref<const std::array<f32, octaves>> gains_) {
		auto bands = std::array<Band, octaves> {};
		for (auto i = 0uz; i < octaves; ++i) {
			bands[i] = { BandType::eBell, 31.25 * static_cast<f64>(1u << i), gains_[i], 1.414 };
		}
		return bands;
	}

	/**/

	inline NodeRun::NodeRun(const NodeKind kind_, const u32 sampleRate_, const u32 channels_, const u32 blockSize_) :
		_info(nodeInfo(kind_)),
		_format {
			.sampleRate = sampleRate_,
			.blockSize = blockSize_ == 0u ? defaultBlockSize(sampleRate_) : blockSize_,
			.channels = channels_
		},
		_transforms { RealFft { _format.stftSize }, RealFft { 2u * partitionSize(_format) } },
		_window(_format.stftSize),
		_generation(0u) {
		stftWindow(_window);
		_constants.resize((_info.constantBytes(_format) + 63u) / 64u);
		_state.resize((_info.stateBytes(_format) + 63u) / 64u);
		if (not _state.empty()) {
			::new (_state.data()) std::byte[_state.size() * sizeof(CacheLine)] {};
		}

		if (_info.in == Domain::eSpectral && _info.out == Domain::eSpectral) {
			_analysis = make_uptr<NodeRun>(NodeKind::eAnalysis, sampleRate_, channels_, _format.blockSize);
			_synthesis = make_uptr<NodeRun>(NodeKind::eSynthesis, sampleRate_, channels_, _format.blockSize);
		}
	}

	inline void NodeRun::finalize(const std::vector<f32>& values_) {
		_info.finalize(_format, values_, std::as_writable_bytes(std::span { _constants }), _transforms);
		++_generation;
	}

	inline std::vector<f32> NodeRun::run(std::span<const f32> input_) {
		const auto stride = static_cast<std::size_t>(_format.channels) * _format.blockSize;
		auto output = std::vector<f32>(input_.size());
		const auto frameCount = std::size_t { _format.channels } * (_format.blockSize / stftHop(_format));
		auto spectrum = std::vector<f32>(frameCount * stftBins(_format) * 2u);
		auto processed = spectrum;

		for (std::size_t offset = 0; offset < input_.size(); offset += stride) {
			if (not _analysis) {
				process(input_.data() + offset, output.data() + offset);
				continue;
			}

			_analysis->process(input_.data() + offset, spectrum.data());
			const auto frames = spectrum;
			process(spectrum.data(), processed.data());
			EXPECT_EQ(spectrum, frames);
			const auto synthesisInput = processed;
			_synthesis->process(processed.data(), output.data() + offset);
			EXPECT_EQ(processed, synthesisInput);
		}
		return output;
	}

	inline std::span<const std::byte> NodeRun::constants() const {
		return std::as_bytes(std::span { _constants });
	}

	inline void NodeRun::process(ptr<const f32> in_, ptr<f32> out_) {
		_info.process(
			{
				.format = _format,
				.transforms = _transforms,
				.window = _window,
				.constants = std::as_bytes(std::span { _constants }),
				.generation = _generation,
				.state = std::as_writable_bytes(std::span { _state }),
				.in = in_,
				.out = out_
			}
		);
	}

	inline std::size_t oneSecond(const u32 sampleRate_) {
		const auto blockSize = defaultBlockSize(sampleRate_);
		return static_cast<std::size_t>((sampleRate_ + blockSize - 1u) / blockSize) * blockSize;
	}

	inline std::vector<f32> planarStereo(std::span<const f32> left_, std::span<const f32> right_, const std::size_t blockSize_) {
		auto result = std::vector<f32> {};
		for (std::size_t offset = 0; offset < left_.size(); offset += blockSize_) {
			result.append_range(left_.subspan(offset, blockSize_));
			result.append_range(right_.subspan(offset, blockSize_));
		}
		return result;
	}

	inline std::vector<f32> hugeSquare(const std::size_t count_, const std::size_t period_) {
		auto result = std::vector<f32>(count_);
		for (auto i = std::size_t { 0u }; i < count_; ++i) {
			result[i] = 2u * (i % period_) < period_ ? 3e38F : -3e38F;
		}
		return result;
	}

	inline f32 largestStep(std::span<const f32> signal_) {
		auto result = 0.F;
		for (std::size_t i = 1; i < signal_.size(); ++i) {
			result = std::max(result, std::abs(signal_[i] - signal_[i - 1]));
		}
		return result;
	}
}
