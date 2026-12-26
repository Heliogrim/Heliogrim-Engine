#include <gtest/gtest.h>

/**/

import Engine.Audio.Dsp;
import Engine.Audio.Runtime;
import Engine.Common;
import std;

using namespace hg::engine::audio::dsp;
using namespace hg::engine::audio;
using namespace hg;

namespace hg::test {
	namespace {
		constexpr auto rampFormat = BlockFormat { .sampleRate = 48000u, .blockSize = 256u, .channels = 2u };
		constexpr auto untouched = -7.F;

		/** Left counts the frames, right is three times left, so that swapped channels are seen. */
		class RampSource final :
			public BlockSource {
		public:
			std::vector<BlockRequest> requests;

		private:
			std::size_t _next = 0uz;

		public:
			void render(ref<const BlockRequest> request_, std::span<f32> planar_) noexcept override {
				requests.push_back(request_);

				const auto size = std::size_t { request_.format.blockSize };
				for (auto i = 0uz; i < size; ++i, ++_next) {
					planar_[i] = static_cast<f32>(_next);
					planar_[size + i] = static_cast<f32>(3uz * _next);
				}
			}
		};

		[[nodiscard]] std::vector<f32> pull(ref<BlockAdapter> adapter_, const std::size_t samples_) {
			auto buffer = std::vector<f32>(samples_, untouched);
			adapter_.fill(buffer, {});
			return buffer;
		}
	}

	TEST(BlockAdapter, RequestsOfAnySizeJoinWithoutGap) {
		auto source = RampSource {};
		auto adapter = BlockAdapter { source };
		adapter.reset(rampFormat, 2u);

		auto frame = 0uz;
		for (const auto frames : { 441uz, 480uz, 128uz, 1000uz }) {
			const auto buffer = pull(adapter, frames * 2uz);
			for (auto i = 0uz; i < frames; ++i, ++frame) {
				ASSERT_EQ(buffer[2uz * i], static_cast<f32>(frame)) << "frame " << frame;
				ASSERT_EQ(buffer[2uz * i + 1uz], static_cast<f32>(3uz * frame)) << "frame " << frame;
			}
		}
	}

	TEST(BlockAdapter, SurroundGetsFrontLeftAndRight) {
		auto source = RampSource {};
		auto adapter = BlockAdapter { source };
		adapter.reset(rampFormat, 6u);

		constexpr auto frames = 300uz;
		const auto buffer = pull(adapter, frames * 6uz);
		for (auto i = 0uz; i < frames; ++i) {
			const auto expected = std::array { static_cast<f32>(i), static_cast<f32>(3uz * i), 0.F, 0.F, 0.F, 0.F };
			for (auto channel = 0uz; channel < expected.size(); ++channel) {
				ASSERT_EQ(buffer[6uz * i + channel], expected[channel]) << "frame " << i << " channel " << channel;
			}
		}
	}

	TEST(BlockAdapter, MonoGetsTheAverage) {
		auto source = RampSource {};
		auto adapter = BlockAdapter { source };
		adapter.reset(rampFormat, 1u);

		const auto buffer = pull(adapter, 300uz);
		for (auto i = 0uz; i < buffer.size(); ++i) {
			ASSERT_EQ(buffer[i], static_cast<f32>(2uz * i)) << "frame " << i;
		}
	}

	TEST(BlockAdapter, EmptyRequestRendersNothing) {
		auto source = RampSource {};
		auto adapter = BlockAdapter { source };
		adapter.reset(rampFormat, 2u);

		adapter.fill({}, {});
		EXPECT_TRUE(source.requests.empty());
	}

	TEST(BlockAdapter, BlockEndIsNotRenderedEarly) {
		auto source = RampSource {};
		auto adapter = BlockAdapter { source };
		adapter.reset(rampFormat, rampFormat.channels);

		const auto size = std::size_t { rampFormat.blockSize };
		std::ignore = pull(adapter, size * rampFormat.channels);
		EXPECT_EQ(source.requests.size(), 1uz);

		const auto buffer = pull(adapter, rampFormat.channels);
		ASSERT_EQ(source.requests.size(), 2uz);
		EXPECT_EQ(buffer[0], static_cast<f32>(size));
	}

	TEST(BlockAdapter, OutputTimeCountsEarlierFrames) {
		auto source = RampSource {};
		auto adapter = BlockAdapter { source };
		adapter.reset(rampFormat, 2u);

		auto buffer = std::vector<f32>(384uz * 2uz);
		const auto first = AudioClock::time_point { std::chrono::seconds { 1 } };
		adapter.fill(buffer, first);

		// 128 frames of the second block are left over, so the third starts after them
		const auto second = first + std::chrono::seconds { 1 };
		adapter.fill(buffer, second);

		const auto after = [](const std::int64_t frames_) {
			return std::chrono::nanoseconds { std::chrono::seconds { frames_ } } / rampFormat.sampleRate;
		};
		ASSERT_EQ(source.requests.size(), 3uz);
		EXPECT_EQ(source.requests[0].format, rampFormat);
		EXPECT_EQ(source.requests[0].outputAt, first);
		EXPECT_EQ(source.requests[1].outputAt, first + after(256));
		EXPECT_EQ(source.requests[2].outputAt, second + after(128));
	}

	TEST(BlockAdapter, ResetDropsTheRest) {
		auto source = RampSource {};
		auto adapter = BlockAdapter { source };
		adapter.reset(rampFormat, 2u);
		std::ignore = pull(adapter, 100uz * 2uz);

		auto larger = rampFormat;
		larger.blockSize = 512u;
		adapter.reset(larger, 2u);
		const auto buffer = pull(adapter, 10uz * 2uz);

		ASSERT_EQ(source.requests.size(), 2uz);
		EXPECT_EQ(source.requests[1].format, larger);
		EXPECT_EQ(buffer[0], 256.F);
		EXPECT_EQ(buffer[1], 3.F * 256.F);
	}

	TEST(BlockAdapter, ARateOfZeroTakesNoTime) {
		EXPECT_EQ(durationOf(48000u, 0u), std::chrono::nanoseconds::zero());
	}
}
