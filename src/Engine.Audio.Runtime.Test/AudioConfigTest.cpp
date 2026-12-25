#include <gtest/gtest.h>

/**/

import Engine.Audio.Dsp;
import Engine.Audio.Runtime;
import Engine.Common;
import Engine.Config;
import Engine.Config.Providers;
import std;

using namespace hg::engine::audio::dsp;
using namespace hg::engine::audio;
using namespace hg::engine;
using namespace hg;

namespace hg::test {
	namespace {
		template <typename Value_>
		[[nodiscard]] AudioConfig readWith(Value_ value_);
	}

	TEST(AudioConfig, ReadsTheSetSize) {
		EXPECT_EQ(readWith(4096u).stftSize, 4096u);

		for (const auto size : { dsp::minStftSize, 2048u, AudioConfig::maxStftSize }) {
			EXPECT_EQ(readWith(size).stftSize, size);
		}
	}

	TEST(AudioConfig, UsesTheDefaultWithoutAValue) {
		const auto config = Config {};

		EXPECT_EQ(defaultAudioConfig.stftSize, 1024u);
		EXPECT_EQ(AudioConfig::fromConfig(config).stftSize, defaultAudioConfig.stftSize);
	}

	TEST(AudioConfig, UsesTheDefaultForInvalidSizes) {
		for (const auto size : { 0u, 1000u, 3000u, dsp::minStftSize / 2u, AudioConfig::maxStftSize * 2u }) {
			EXPECT_EQ(readWith(size).stftSize, defaultAudioConfig.stftSize) << size;
		}
		EXPECT_EQ(readWith("4096"sv).stftSize, defaultAudioConfig.stftSize);
	}

	TEST(AudioConfig, ScalesTheSizeWithTheRate) {
		const auto expect = [](const u32 size_, const u32 rate_, const u32 scaled_) {
			const auto format = AudioConfig { .stftSize = size_ }.format(rate_, 2u);

			EXPECT_EQ(format.sampleRate, rate_);
			EXPECT_EQ(format.blockSize, defaultBlockSize(rate_));
			EXPECT_EQ(format.channels, 2u);
			EXPECT_EQ(format.stftSize, scaled_) << size_ << " at " << rate_;
			EXPECT_TRUE(isValid(format));
		};

		expect(4096u, 44100u, 4096u);
		expect(4096u, 48000u, 4096u);
		expect(4096u, 96000u, 8192u);
		expect(8192u, 192000u, 32768u);
	}

	/**/

	namespace {
		template <typename Value_>
		AudioConfig readWith(Value_ value_) {
			auto config = Config {};
			const auto& provider = config.registerProvider(make_uptr<cfg::ProjectProvider>());
			EXPECT_TRUE(
				config.init(cfg::AudioConfigProperty::eStftSize, std::move(value_), query_provider_id(provider)).has_value()
			);
			return AudioConfig::fromConfig(config);
		}
	}
}
