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
	}
}
