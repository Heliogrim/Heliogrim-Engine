#include <gtest/gtest.h>

/**/

import Engine.Audio.Dsp;

using namespace hg::engine::audio::dsp;

namespace hg::test {
	TEST(Block, DefaultBlockSizeDoublesAbove48kHz) {
		EXPECT_EQ(defaultBlockSize(44100u), 256u);
		EXPECT_EQ(defaultBlockSize(48000u), 256u);
		EXPECT_EQ(defaultBlockSize(96000u), 512u);
	}

	TEST(Block, ValidFormatNeedsRateHopMultipleAndChannels) {
		EXPECT_TRUE(isValid(BlockFormat { 48000u, 256u, 1u }));
		EXPECT_TRUE(isValid(BlockFormat { 96000u, 512u, 8u }));

		EXPECT_FALSE(isValid(BlockFormat { 48000u, 300u, 2u }));
		EXPECT_FALSE(isValid(BlockFormat { 48000u, 0u, 2u }));
		EXPECT_FALSE(isValid(BlockFormat { 48000u, 256u, 0u }));
		EXPECT_FALSE(isValid(BlockFormat { 48000u, 256u, 9u }));
		EXPECT_FALSE(isValid(BlockFormat { 0u, 256u, 2u }));

		EXPECT_TRUE(isValid(BlockFormat { 48000u, 4096u, 2u }));
		EXPECT_FALSE(isValid(BlockFormat { 48000u, 4352u, 2u }));

		for (const auto size : { 0u, 512u, 1000u, 65536u }) {
			EXPECT_FALSE(isValid(BlockFormat { 48000u, 256u, 2u, size })) << size;
		}
		EXPECT_TRUE(isValid(BlockFormat { 48000u, 256u, 2u, 32768u }));
	}

	TEST(Block, StftSizeScalesWithTheDeviceRate) {
		for (const auto rate : { 32000u, 44100u, 48000u }) {
			EXPECT_EQ(scaledStftSize(4096u, rate), 4096u) << rate;
		}
		EXPECT_EQ(scaledStftSize(4096u, 88200u), 8192u);
		EXPECT_EQ(scaledStftSize(4096u, 96000u), 8192u);
		EXPECT_EQ(scaledStftSize(4096u, 192000u), 16384u);
		EXPECT_EQ(scaledStftSize(8192u, 384000u), 32768u);
		EXPECT_EQ(scaledStftSize(32768u, 96000u), 32768u);
	}

	TEST(Block, StftHopBinsAndLatencyFollowTheFormat) {
		static_assert(stftHop(BlockFormat { 48000u, 256u, 1u, 1024u }) == 256u);
		static_assert(stftHop(BlockFormat { 48000u, 256u, 1u, 4096u }) == 256u);
		static_assert(stftHop(BlockFormat { 96000u, 512u, 1u, 2048u }) == 512u);
		static_assert(stftHop(BlockFormat { 48000u, 768u, 1u, 4096u }) == 256u);
		static_assert(stftHop(BlockFormat { 48000u, 4096u, 1u, 1024u }) == 256u);
		static_assert(stftBins(BlockFormat { 48000u, 256u, 1u, 4096u }) == 2049u);
		static_assert(stftLatency(BlockFormat { 48000u, 256u, 1u }) == 768u);
		static_assert(stftLatency(BlockFormat { 96000u, 512u, 1u, 8192u }) == 7680u);
	}
}
