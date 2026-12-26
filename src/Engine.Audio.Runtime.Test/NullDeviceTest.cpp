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

	TEST(FramePacer, KeepsTheRateExactly) {
		using namespace std::chrono_literals;

		constexpr auto rate = 44100u;
		const auto start = AudioClock::time_point {} + 1h;

		auto even = FramePacer { rate, start };
		auto frames = 0uz;
		for (auto step = 1; step <= 1000; ++step) {
			frames += even.due(start + step * 10ms, rate);
		}
		EXPECT_EQ(frames, 441000uz);

		auto uneven = FramePacer { rate, start };
		auto elapsed = std::chrono::nanoseconds { 0 };
		frames = 0uz;
		for (auto step = 0; elapsed < 10s; ++step) {
			elapsed = std::min<std::chrono::nanoseconds>(elapsed + 1ns + (step % 7) * 3'333'333ns, 10s);
			frames += uneven.due(start + elapsed, rate);
		}
		EXPECT_EQ(frames, 441000uz);

		// Waking at `next` is never too early
		auto woken = FramePacer { rate, start };
		for (const auto wanted : { 1u, 441u, 440u, 44101u, 7u }) {
			const auto at = woken.next(wanted);
			EXPECT_GE(woken.due(at, 2u * rate), wanted);
		}
	}

	TEST(FramePacer, DropsWhatExceedsTheLimit) {
		using namespace std::chrono_literals;

		constexpr auto rate = 44100u;
		constexpr auto limit = 4410u;
		const auto start = AudioClock::time_point {};

		auto pacer = FramePacer { rate, start };
		const auto jumped = start + std::chrono::days { 30 };
		EXPECT_EQ(pacer.due(jumped, limit), limit);
		EXPECT_GT(pacer.next(1u), jumped);
		EXPECT_LE(pacer.next(1u), jumped + 1ms);

		auto frames = 0uz;
		for (auto step = 1; step <= 1000; ++step) {
			frames += pacer.due(jumped + step * 10ms, limit);
		}
		EXPECT_EQ(frames, 441000uz);
	}

	TEST(PacedNullDevice, HasNoDeviceAndNoBufferBeforeStart) {
		auto device = PacedNullDevice { { .sampleRate = 48000u, .channels = 2u } };

		const auto devices = device.enumerate();
		ASSERT_TRUE(devices.has_value());
		EXPECT_TRUE(devices->empty());

		ASSERT_TRUE(device.open(nullptr).has_value());
		const auto buffer = device.acquire();
		ASSERT_TRUE(buffer.has_value());
		EXPECT_TRUE(buffer->empty());
		device.close();
	}

	TEST(PacedNullDevice, WakeBeforeWaitIsKept) {
		auto device = PacedNullDevice { { .sampleRate = 44100u, .channels = 2u } };
		ASSERT_TRUE(device.open(nullptr).has_value());

		device.wake();
		EXPECT_EQ(device.wait(), DeviceWake::eWoken);

		device.wake();
		device.wake();
		device.wake();
		ASSERT_TRUE(device.start().has_value());
		EXPECT_EQ(device.wait(), DeviceWake::eWoken);
		// Several wakes are one
		EXPECT_EQ(device.wait(), DeviceWake::ePeriod);
		device.close();
	}

	TEST(PacedNullDevice, WakeEndsTheWait) {
		auto device = PacedNullDevice { { .sampleRate = 44100u, .channels = 2u } };
		ASSERT_TRUE(device.open(nullptr).has_value());

		const auto waker = std::jthread { [&device] { device.wake(); } };
		EXPECT_EQ(device.wait(), DeviceWake::eWoken);
	}

	TEST(PacedNullDevice, RateChangesWhileClosed) {
		auto device = PacedNullDevice { { .sampleRate = 44100u, .channels = 2u } };
		ASSERT_TRUE(device.open(nullptr).has_value());
		device.close();

		device.setRate(96000u);
		const auto format = device.open(nullptr);
		ASSERT_TRUE(format.has_value());
		EXPECT_EQ(format->sampleRate, 96000u);

		ASSERT_TRUE(device.start().has_value());
		ASSERT_EQ(device.wait(), DeviceWake::ePeriod);
		const auto buffer = device.acquire();
		ASSERT_TRUE(buffer.has_value());
		EXPECT_GE(buffer->size() / format->channels, 960uz);
		device.close();
	}

	TEST(PacedNullDevice, NeverRunsFasterThanTheClock) {
		constexpr auto format = DeviceFormat { .sampleRate = 44100u, .channels = 2u };
		constexpr auto periods = 20;

		auto device = PacedNullDevice { format };
		ASSERT_TRUE(device.open(nullptr).has_value());

		const auto begin = AudioClock::now();
		ASSERT_TRUE(device.start().has_value());

		auto frames = 0uz;
		for (auto i = 0; i < periods; ++i) {
			ASSERT_EQ(device.wait(), DeviceWake::ePeriod);
			const auto buffer = device.acquire();
			ASSERT_TRUE(buffer.has_value());
			frames += buffer->size() / format.channels;
			ASSERT_TRUE(device.release(static_cast<u32>(buffer->size() / format.channels)).has_value());
		}
		const auto elapsed = AudioClock::now() - begin;
		device.close();

		EXPECT_GE(elapsed, (periods - 1) * PacedNullDevice::period);
		// No more frames than the elapsed time holds
		EXPECT_LE(frames, std::chrono::duration<double>(elapsed).count() * format.sampleRate);
		EXPECT_GE(frames, periods * 441uz);
	}
}
