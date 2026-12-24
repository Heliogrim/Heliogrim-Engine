module;
module Engine.Audio.Dsp;

import Engine.Asserts;
import Engine.Common;
import std;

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

	// Indexed by `NodeKind`
	constexpr auto nodes = std::to_array<NodeInfo>({
		{ "input", Domain::eTime, Domain::eTime, false, {}, 0u, 0u, nullptr, nullptr, nullptr },
		{ "output", Domain::eTime, Domain::eTime, false, {}, 0u, 0u, nullptr, nullptr, nullptr },
		{ "sine", Domain::eTime, Domain::eTime, false, sineParameters, 0u, 0u, nullptr, nullptr, nullptr },
		{ "gain", Domain::eTime, Domain::eTime, true, gainParameters, 0u, 0u, nullptr, nullptr, nullptr },
		{ "lowPass", Domain::eTime, Domain::eTime, true, filterParameters, 0u, 0u, nullptr, nullptr, nullptr },
		{ "highPass", Domain::eTime, Domain::eTime, true, filterParameters, 0u, 0u, nullptr, nullptr, nullptr },
		{ "fftEq", Domain::eSpectral, Domain::eSpectral, true, fftEqParameters, 0u, 0u, nullptr, nullptr, nullptr },
		{ "analysis", Domain::eTime, Domain::eSpectral, false, {}, 0u, 0u, nullptr, nullptr, nullptr },
		{ "synthesis", Domain::eSpectral, Domain::eTime, false, {}, stftLatency, 0u, nullptr, nullptr, nullptr }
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
