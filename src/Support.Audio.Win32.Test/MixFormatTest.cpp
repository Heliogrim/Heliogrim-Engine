#include <gtest/gtest.h>

/**/

import Engine.Audio.Runtime;
import Engine.Common;
import Support.Audio.Win32;
import std;

using namespace hg::engine::audio;
using namespace hg;

namespace hg::test {
	namespace {
		constexpr u16 tagPcm = 1;
		constexpr u16 tagFloat = 3;
		constexpr u16 tagExtensible = 0xFFFE;
		constexpr u16 extensibleSize = 22;

		constexpr std::array<u8, 16> subFormatPcm {
			0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71
		};
		constexpr std::array<u8, 16> subFormatFloat {
			0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71
		};

		[[nodiscard]] MixFormat plainFloat(const u32 sampleRate_, const u16 channels_) {
			return { tagFloat, channels_, sampleRate_, 32, 0 };
		}

		[[nodiscard]] MixFormat extensibleFloat(const u32 sampleRate_, const u16 channels_) {
			return { tagExtensible, channels_, sampleRate_, 32, extensibleSize, subFormatFloat };
		}

		void expectUnsupported(ref<const MixFormat> format_) {
			const auto parsed = parseMixFormat(format_);
			ASSERT_FALSE(parsed.has_value());
			EXPECT_EQ(parsed.error(), DeviceError::eUnsupportedFormat);
		}
	}

	TEST(MixFormat, AcceptsFloat32) {
		for (const u32 sampleRate : { 44100u, 48000u, 96000u }) {
			for (const u16 channels : { u16 { 1 }, u16 { 2 }, u16 { 6 }, u16 { 8 } }) {
				for (const auto& format : {
					plainFloat(sampleRate, channels),
					extensibleFloat(sampleRate, channels)
				}) {
					const auto parsed = parseMixFormat(format);
					ASSERT_TRUE(parsed.has_value());
					EXPECT_EQ(parsed->sampleRate, sampleRate);
					EXPECT_EQ(parsed->channels, channels);
				}
			}
		}
	}

	TEST(MixFormat, RejectsPcm16) {
		expectUnsupported({ tagPcm, 2, 48000, 16, 0 });
		expectUnsupported({ tagExtensible, 2, 48000, 16, extensibleSize, subFormatPcm });
	}

	TEST(MixFormat, RejectsOtherSampleLayouts) {
		expectUnsupported({ tagPcm, 2, 48000, 32, 0 });
		expectUnsupported({ tagFloat, 2, 48000, 64, 0 });
		expectUnsupported({ tagExtensible, 2, 48000, 32, extensibleSize, subFormatPcm });
		expectUnsupported({ tagExtensible, 2, 48000, 32, 0, subFormatFloat });
	}

	TEST(MixFormat, RejectsNoChannelsAndNoRate) {
		expectUnsupported(plainFloat(48000, 0));
		expectUnsupported(plainFloat(0, 2));
		expectUnsupported(extensibleFloat(48000, 0));
		expectUnsupported(extensibleFloat(0, 2));
	}

	TEST(QueuedTime, IsAllThatWasWrittenBeforeThePositionMoves) {
		const auto queued = queuedTime(
			{ .written = 4800, .sampleRate = 48000, .position = 0, .frequency = 384000, .positionAt = 0, .now = 900000 }
		);
		EXPECT_EQ(queued, std::chrono::milliseconds { 100 });
	}

	TEST(QueuedTime, SubtractsThePositionAndTheTimeSinceItWasTaken) {
		// 19200 of 384000 units a second are 50 ms, 20000 steps of 100 ns are 2 ms
		const auto queued = queuedTime(
			{
				.written = 4800,
				.sampleRate = 48000,
				.position = 19200,
				.frequency = 384000,
				.positionAt = 1000000,
				.now = 1020000
			}
		);
		EXPECT_EQ(queued, std::chrono::milliseconds { 48 });
	}

	TEST(QueuedTime, IsNeverBelowZero) {
		const auto played = queuedTime(
			{ .written = 480, .sampleRate = 48000, .position = 7680, .frequency = 384000, .positionAt = 0, .now = 0 }
		);
		EXPECT_EQ(played, std::chrono::nanoseconds::zero());

		const auto elapsed = queuedTime(
			{ .written = 480, .sampleRate = 48000, .position = 384, .frequency = 384000, .positionAt = 0, .now = 200000 }
		);
		EXPECT_EQ(elapsed, std::chrono::nanoseconds::zero());
	}

	TEST(QueuedTime, StaysExactAfterAMonthOfStreaming) {
		constexpr u64 seconds = 30ull * 24ull * 3600ull;
		const auto queued = queuedTime(
			{
				.written = seconds * 48000 + 480,
				.sampleRate = 48000,
				.position = seconds * 384000,
				.frequency = 384000,
				.positionAt = 5,
				.now = 5
			}
		);
		EXPECT_EQ(queued, std::chrono::milliseconds { 10 });
	}
}
