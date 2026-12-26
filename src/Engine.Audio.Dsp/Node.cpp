module;
module Engine.Audio.Dsp;

import Engine.Asserts;
import Engine.Common;
import std;

import :Node.Kernel;

using namespace hg::engine::audio::dsp;
using namespace hg;

namespace {
	constexpr ParameterInfo sineParameters[] {
		{ "frequency", 1.F, 20000.F, 440.F },
		{ "gain", -96.F, 24.F, -12.F }
	};

	constexpr ParameterInfo gainParameters[] {
		{ "gain", -96.F, 24.F, 0.F }
	};

	constexpr ParameterInfo filterParameters[] {
		{ "cutoff", 10.F, 20000.F, 1000.F },
		{ "q", .1F, 20.F, .7071F }
	};

	// Band i sits at 31.25 x 2^i Hz
	constexpr ParameterInfo octaveBandParameters[] {
		{ "31.25 Hz", -24.F, 24.F, 0.F },
		{ "62.5 Hz", -24.F, 24.F, 0.F },
		{ "125 Hz", -24.F, 24.F, 0.F },
		{ "250 Hz", -24.F, 24.F, 0.F },
		{ "500 Hz", -24.F, 24.F, 0.F },
		{ "1 kHz", -24.F, 24.F, 0.F },
		{ "2 kHz", -24.F, 24.F, 0.F },
		{ "4 kHz", -24.F, 24.F, 0.F },
		{ "8 kHz", -24.F, 24.F, 0.F },
		{ "16 kHz", -24.F, 24.F, 0.F }
	};

	// Four per band: type (the values of `BandType`), frequency, gain, q; band i starts at 31.25 x 2^i Hz
	constexpr auto parametricEqParameters = [] {
		auto result = std::array<ParameterInfo, parametricEqBands * 4uz> {};
		for (auto band = 0uz; band < parametricEqBands; ++band) {
			result[band * 4uz] = { "type", 0.F, 4.F, 0.F };
			result[band * 4uz + 1uz] = { "frequency", 10.F, 20000.F, 31.25F * static_cast<f32>(1u << band) };
			result[band * 4uz + 2uz] = { "gain", -24.F, 24.F, 0.F };
			result[band * 4uz + 3uz] = { "q", .1F, 20.F, 1.414F };
		}
		return result;
	}();

	[[nodiscard]] u32 zero(ref<const BlockFormat>) noexcept;

	template <typename Type_>
	[[nodiscard]] u32 sizeOf(ref<const BlockFormat>) noexcept;

	[[nodiscard]] u32 spectralEqConstantBytes(ref<const BlockFormat> format_) noexcept;

	/** The gains of the last block and behind them a flag, set once they are valid. */
	[[nodiscard]] u32 spectralEqStateBytes(ref<const BlockFormat> format_) noexcept;

	/** Per channel the history or overlap, then one scratch frame in time and one in bins. */
	[[nodiscard]] u32 stftStateBytes(ref<const BlockFormat> format_) noexcept;

	void noFinalize(ref<const BlockFormat>, std::span<const f32>, std::span<std::byte>, ref<const Transforms>) noexcept;

	/** Silence without `in`, nothing to do if the executor already placed the samples in `out`. */
	void processCopy(ref<const ProcessArgs> args_) noexcept;

	void processAnalysis(ref<const ProcessArgs> args_) noexcept;

	void processSynthesis(ref<const ProcessArgs> args_) noexcept;

	// Indexed by `NodeKind`
	constexpr auto nodes = std::to_array<NodeInfo>({
		{ "input", Domain::eTime, Domain::eTime, false, false, {}, zero, zero, zero, noFinalize, processCopy },
		{ "output", Domain::eTime, Domain::eTime, false, false, {}, zero, zero, zero, noFinalize, processCopy },
		{
			"sine", Domain::eTime, Domain::eTime, false, false, sineParameters, zero, sizeOf<SineConstants>,
			sizeOf<SineState>, finalizeSine, processSine
		},
		{
			"gain", Domain::eTime, Domain::eTime, true, false, gainParameters, zero, sizeOf<f32>,
			sizeOf<GainState>, finalizeGain, processGain
		},
		{
			"lowPass", Domain::eTime, Domain::eTime, true, false, filterParameters, zero, sizeOf<BiquadCoefficients>,
			sizeOf<FilterState>, finalizeLowPass, processBiquad
		},
		{
			"highPass", Domain::eTime, Domain::eTime, true, false, filterParameters, zero, sizeOf<BiquadCoefficients>,
			sizeOf<FilterState>, finalizeHighPass, processBiquad
		},
		{
			"spectralEq", Domain::eSpectral, Domain::eSpectral, true, true, octaveBandParameters, zero, spectralEqConstantBytes,
			spectralEqStateBytes, finalizeSpectralEq, processSpectralEq
		},
		{
			"parametricEq", Domain::eTime, Domain::eTime, true, true, parametricEqParameters, zero, sizeOf<ParametricEqBiquads>,
			sizeOf<ParametricEqState>, finalizeParametricEq, processParametricEq
		},
		{
			"convolutionEq", Domain::eTime, Domain::eTime, true, true, octaveBandParameters, zero, convolutionEqConstantBytes,
			convolutionEqStateBytes, finalizeConvolutionEq, processConvolutionEq
		},
		{
			"analysis", Domain::eTime, Domain::eSpectral, false, false, {}, zero, zero,
			stftStateBytes, noFinalize, processAnalysis
		},
		{
			"synthesis", Domain::eSpectral, Domain::eTime, false, false, {}, stftLatency, zero,
			stftStateBytes, noFinalize, processSynthesis
		}
	});

	static_assert(nodes.size() == std::to_underlying(NodeKind::eSynthesis) + 1uz);
}

ref<const NodeInfo> hg::engine::audio::dsp::nodeInfo(const NodeKind kind_) noexcept {
	::hg::assertd(std::to_underlying(kind_) < nodes.size());
	return nodes[std::to_underlying(kind_)];
}

f32 hg::engine::audio::dsp::octaveBandCurve(std::span<const f32, 10> gains_, const f32 frequency_) noexcept {
	// 0 Hz gives -infinity, which clamps to the first band
	const auto position = std::clamp(std::log2(frequency_ / 31.25F), 0.F, 9.F);
	const auto band = std::min(static_cast<u32>(position), 8u);
	return std::lerp(gains_[band], gains_[band + 1u], position - static_cast<f32>(band));
}

f32 hg::engine::audio::dsp::sanitize(ref<const ParameterInfo> info_, const f32 value_) noexcept {
	return std::isnan(value_) ? info_.initial : std::clamp(value_, info_.min, info_.max);
}

/**/

namespace {
	u32 zero(ref<const BlockFormat>) noexcept {
		return 0u;
	}

	template <typename Type_>
	u32 sizeOf(ref<const BlockFormat>) noexcept {
		return sizeof(Type_);
	}

	u32 spectralEqConstantBytes(ref<const BlockFormat> format_) noexcept {
		return stftBins(format_) * static_cast<u32>(sizeof(f32));
	}

	u32 spectralEqStateBytes(ref<const BlockFormat> format_) noexcept {
		return (stftBins(format_) + 1u) * static_cast<u32>(sizeof(f32));
	}

	u32 stftStateBytes(ref<const BlockFormat> format_) noexcept {
		const auto floats = format_.channels * stftLatency(format_) + format_.stftSize + 2u * stftBins(format_);
		return floats * static_cast<u32>(sizeof(f32));
	}

	void noFinalize(ref<const BlockFormat>, std::span<const f32>, std::span<std::byte>, ref<const Transforms>) noexcept {}

	void processCopy(ref<const ProcessArgs> args_) noexcept {
		const auto count = static_cast<std::size_t>(args_.format.channels) * args_.format.blockSize;
		if (args_.in == nullptr) {
			std::fill_n(args_.out, count, 0.F);
			return;
		}

		std::memmove(args_.out, args_.in, count * sizeof(f32));
	}

	void processAnalysis(ref<const ProcessArgs> args_) noexcept {
		const auto& format = args_.format;
		const auto hopSize = stftHop(format), bins = stftBins(format), latency = stftLatency(format);
		const auto frames = format.blockSize / hopSize;

		const auto floats = arrayOf<f32>(args_.state.first((format.channels * latency + format.stftSize) * sizeof(f32)));
		const auto frame = arrayOf<std::complex<f32>>(args_.state.subspan(floats.size_bytes(), bins * sizeof(std::complex<f32>)));
		const auto scratch = floats.last(format.stftSize);

		for (u32 channel = 0; channel < format.channels; ++channel) {
			const auto history = floats.subspan(std::size_t { channel } * latency, latency);
			for (u32 hop = 0; hop < frames; ++hop) {
				const auto in = args_.in + channel * format.blockSize + hop * hopSize;
				analyse(args_.transforms.stft, history, args_.window, scratch, { in, hopSize }, frame);

				std::memcpy(args_.out + static_cast<std::size_t>(channel * frames + hop) * bins * 2u, frame.data(), frame.size_bytes());
			}
		}
	}

	void processSynthesis(ref<const ProcessArgs> args_) noexcept {
		const auto& format = args_.format;
		const auto hopSize = stftHop(format), bins = stftBins(format), latency = stftLatency(format);
		const auto frames = format.blockSize / hopSize;

		const auto floats = arrayOf<f32>(args_.state.first((format.channels * latency + format.stftSize) * sizeof(f32)));
		const auto frame = arrayOf<std::complex<f32>>(args_.state.subspan(floats.size_bytes(), bins * sizeof(std::complex<f32>)));
		const auto scratch = floats.last(format.stftSize);

		for (u32 channel = 0; channel < format.channels; ++channel) {
			const auto overlap = floats.subspan(std::size_t { channel } * latency, latency);
			for (u32 hop = 0; hop < frames; ++hop) {
				// `synthesise` overwrites its frames, other nodes may still read `in`
				std::memcpy(frame.data(), args_.in + static_cast<std::size_t>(channel * frames + hop) * bins * 2u, frame.size_bytes());

				const auto out = args_.out + channel * format.blockSize + hop * hopSize;
				synthesise(args_.transforms.stft, overlap, args_.window, scratch, frame, { out, hopSize });
			}
		}
	}
}
