#include <gtest/gtest.h>

/**/

#include "Signal.hpp"

/**/

import Engine.Audio.Dsp;
import Engine.Audio.Runtime;
import Engine.Common;
import Engine.Memory;
import std;

using namespace hg::engine::audio::dsp;
using namespace hg::engine::audio;
using namespace hg::engine;
using namespace hg;

namespace hg::test {
	namespace {
		constexpr auto frequencies = std::array { 440., 1000. };

		/** One voice of the same mono sine graph per channel, each at its own frequency. */
		class SineSource final :
			public BlockSource {
		public:
			SineSource(ref<memory::PagePool> pool_, ref<const FinalizedGraph> graph_, const NodeId sine_) :
				_graph(graph_),
				_voices { VoiceState { pool_, graph_ }, VoiceState { pool_, graph_ } } {
				for (auto channel = 0uz; channel < _voices.size(); ++channel) {
					setParameter(_graph, _voices[channel], sine_, 0u, static_cast<f32>(frequencies[channel]));
				}
			}

		private:
			ref<const FinalizedGraph> _graph;
			std::array<VoiceState, frequencies.size()> _voices;

		public:
			void render(ref<const BlockRequest> request_, std::span<f32> planar_) noexcept override {
				const auto size = request_.format.blockSize;
				for (auto channel = 0uz; channel < _voices.size(); ++channel) {
					dsp::render(_graph, _voices[channel], {}, planar_.subspan(channel * size, size));
				}
			}
		};
	}

	TEST(OfflineDevice, RendersASineGraphWithoutSeams) {
		for (const auto rate : { 44100u, 96000u }) {
			SCOPED_TRACE(rate);

			auto pool = memory::PagePool { memory::Tag::eAudio };
			auto graph = Graph {};
			const auto sine = graph.add(NodeKind::eSine);
			graph.connect(sine, graph.add(NodeKind::eOutput));

			const auto format = BlockFormat { .sampleRate = rate, .blockSize = defaultBlockSize(rate), .channels = 1u };
			const auto finalized = finalize(
				pool,
				make_sptr<const CompiledGraph>(std::move(compile(pool, graph).value())),
				format
			);
			auto source = SineSource { pool, finalized, sine };

			constexpr auto blocks = 200u;
			auto device = OfflineDevice { { .sampleRate = rate, .blockSize = format.blockSize, .channels = 2u } };
			const auto result = device.render(source, blocks);

			const auto frames = std::size_t { blocks } * format.blockSize;
			ASSERT_EQ(result.size(), frames * frequencies.size());

			for (auto channel = 0uz; channel < frequencies.size(); ++channel) {
				SCOPED_TRACE(channel);
				const auto signal = std::span { result }.subspan(channel * frames, frames);
				EXPECT_NEAR(zeroCrossingFrequency(signal, rate), frequencies[channel], 0.5);

				// -12 dB peak sine; the slack is for f32 rounding
				const auto amplitude = std::pow(10., -12. / 20.);
				const auto largest = 2. * amplitude * std::sin(std::numbers::pi * frequencies[channel] / rate) + 1e-5;
				for (auto i = 1uz; i < frames; ++i) {
					ASSERT_LE(std::abs(signal[i] - signal[i - 1uz]), largest) << "frame " << i;
				}

				const auto expected = hg::test::sine(frames, frequencies[channel], rate, static_cast<f32>(amplitude));
				for (auto i = 0uz; i < frames; ++i) {
					ASSERT_NEAR(signal[i], expected[i], 1e-3F) << "frame " << i;
				}
			}
		}
	}
}
