#pragma once

#include <gtest/gtest.h>

/**/

#include "FakeDevice.hpp"
#include "Signal.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Audio.Dsp;
import Engine.Audio.Runtime;
import Engine.Common;
import Engine.Logging;
import Engine.Memory;
import std;
#endif

namespace hg::test {
	inline constexpr auto frequency = 440.;

	struct LoggerScope {
		LoggerScope() {
			Logger::setup();
		}

		~LoggerScope() {
			Logger::destroy();
		}
	};

	struct SineGraph {
		sptr<const engine::audio::dsp::CompiledGraph> compiled;
		engine::audio::dsp::NodeId sine;
	};

	/** Sine into the output, through a spectral EQ on request */
	[[nodiscard]] inline SineGraph sineGraph(ref<engine::memory::PagePool> pool_, const bool equalized_ = false) {
		using namespace engine::audio::dsp;

		auto graph = Graph {};
		const auto sine = graph.add(NodeKind::eSine);
		auto last = sine;
		if (equalized_) {
			last = graph.add(NodeKind::eSpectralEq);
			graph.connect(sine, last);
		}
		graph.connect(last, graph.add(NodeKind::eOutput));
		return { .compiled = make_sptr<const CompiledGraph>(std::move(compile(pool_, graph).value())), .sine = sine };
	}

	inline void expectSine(ref<const FakeDevice> device_) {
		for (auto channel = 0u; channel < 2u; ++channel) {
			auto signal = Vector<f32> {};
			for (auto i = std::size_t { channel }; i < device_.output.size(); i += device_.format.channels) {
				signal.push_back(device_.output[i]);
			}
			EXPECT_NEAR(zeroCrossingFrequency(signal, device_.format.sampleRate), frequency, .5)
				<< device_.format.sampleRate << " Hz, " << device_.format.channels << " channels, channel " << channel;
		}
	}
}
