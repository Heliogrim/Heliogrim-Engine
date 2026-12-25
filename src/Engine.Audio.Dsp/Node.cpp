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
	constexpr ParameterInfo fftEqParameters[] {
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

	[[nodiscard]] u32 noState(ref<const BlockFormat>) noexcept;

	template <typename Type_>
	[[nodiscard]] u32 voiceState(ref<const BlockFormat>) noexcept;

	template <typename Type_>
	[[nodiscard]] u32 channelState(ref<const BlockFormat> format_) noexcept;

	void noFinalize(ref<const BlockFormat>, std::span<const f32>, std::span<std::byte>, ref<const RealFft>) noexcept;

	/** Silence without `in`, nothing to do if the executor already placed the samples in `out`. */
	void processCopy(ref<const ProcessArgs> args_) noexcept;

	void processAnalysis(ref<const ProcessArgs> args_) noexcept;

	void processSynthesis(ref<const ProcessArgs> args_) noexcept;

	// Indexed by `NodeKind`
	constexpr auto nodes = std::to_array<NodeInfo>({
		{ "input", Domain::eTime, Domain::eTime, false, false, {}, 0u, 0u, noState, noFinalize, processCopy },
		{ "output", Domain::eTime, Domain::eTime, false, false, {}, 0u, 0u, noState, noFinalize, processCopy },
		{
			"sine", Domain::eTime, Domain::eTime, false, false, sineParameters, 0u, sizeof(SineConstants),
			voiceState<SineState>, finalizeSine, processSine
		},
		{
			"gain", Domain::eTime, Domain::eTime, true, false, gainParameters, 0u, sizeof(f32),
			voiceState<GainState>, finalizeGain, processGain
		},
		{
			"lowPass", Domain::eTime, Domain::eTime, true, false, filterParameters, 0u, sizeof(BiquadCoefficients),
			voiceState<FilterState>, finalizeLowPass, processBiquad
		},
		{
			"highPass", Domain::eTime, Domain::eTime, true, false, filterParameters, 0u, sizeof(BiquadCoefficients),
			voiceState<FilterState>, finalizeHighPass, processBiquad
		},
		{
			"fftEq", Domain::eSpectral, Domain::eSpectral, true, false, fftEqParameters, 0u, sizeof(EqGains),
			voiceState<FftEqState>, finalizeFftEq, processFftEq
		},
		{
			"parametricEq", Domain::eTime, Domain::eTime, true, true, parametricEqParameters, 0u, sizeof(ParametricEqBiquads),
			voiceState<ParametricEqState>, finalizeParametricEq, processParametricEq
		},
		{
			"analysis", Domain::eTime, Domain::eSpectral, false, false, {}, 0u, 0u,
			channelState<AnalysisState>, noFinalize, processAnalysis
		},
		{
			"synthesis", Domain::eSpectral, Domain::eTime, false, false, {}, stftLatency, 0u,
			channelState<SynthesisState>, noFinalize, processSynthesis
		}
	});

	static_assert(nodes.size() == std::to_underlying(NodeKind::eSynthesis) + 1uz);
}

ref<const NodeInfo> hg::engine::audio::dsp::nodeInfo(const NodeKind kind_) noexcept {
	::hg::assertd(std::to_underlying(kind_) < nodes.size());
	return nodes[std::to_underlying(kind_)];
}

f32 hg::engine::audio::dsp::sanitize(ref<const ParameterInfo> info_, const f32 value_) noexcept {
	return std::isnan(value_) ? info_.initial : std::clamp(value_, info_.min, info_.max);
}

/**/

namespace {
	u32 noState(ref<const BlockFormat>) noexcept {
		return 0u;
	}

	template <typename Type_>
	u32 voiceState(ref<const BlockFormat>) noexcept {
		return sizeof(Type_);
	}

	template <typename Type_>
	u32 channelState(ref<const BlockFormat> format_) noexcept {
		return format_.channels * static_cast<u32>(sizeof(Type_));
	}

	void noFinalize(ref<const BlockFormat>, std::span<const f32>, std::span<std::byte>, ref<const RealFft>) noexcept {}

	void processCopy(ref<const ProcessArgs> args_) noexcept {
		const auto count = static_cast<std::size_t>(args_.format.channels) * args_.format.blockSize;
		if (args_.in == nullptr) {
			std::fill_n(args_.out, count, 0.F);
			return;
		}

		std::memmove(args_.out, args_.in, count * sizeof(f32));
	}

	void processAnalysis(ref<const ProcessArgs> args_) noexcept {
		const auto states = stateOf<AnalysisState>(args_.state);
		const auto frames = args_.format.blockSize / hopSize;

		auto frame = std::array<std::complex<f32>, binCount> {};
		for (u32 channel = 0; channel < args_.format.channels; ++channel) {
			for (u32 hop = 0; hop < frames; ++hop) {
				const auto in = args_.in + channel * args_.format.blockSize + hop * hopSize;
				analyse(args_.fft, states[channel], { in, hopSize }, frame);

				std::memcpy(args_.out + static_cast<std::size_t>(channel * frames + hop) * binCount * 2u, frame.data(), sizeof(frame));
			}
		}
	}

	void processSynthesis(ref<const ProcessArgs> args_) noexcept {
		const auto states = stateOf<SynthesisState>(args_.state);
		const auto frames = args_.format.blockSize / hopSize;

		// `synthesise` overwrites its frames and other nodes may still read `in`, so it works on a copy
		auto frame = std::array<std::complex<f32>, binCount> {};
		for (u32 channel = 0; channel < args_.format.channels; ++channel) {
			for (u32 hop = 0; hop < frames; ++hop) {
				std::memcpy(frame.data(), args_.in + static_cast<std::size_t>(channel * frames + hop) * binCount * 2u, sizeof(frame));

				const auto out = args_.out + channel * args_.format.blockSize + hop * hopSize;
				synthesise(args_.fft, states[channel], frame, { out, hopSize });
			}
		}
	}
}
