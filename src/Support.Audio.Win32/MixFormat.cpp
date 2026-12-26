module;

module Support.Audio.Win32;

import Engine.Audio.Runtime;
import Engine.Common;
import std;

using namespace hg::engine::audio;
using namespace hg;

namespace {
	constexpr u16 formatTagFloat = 3;
	constexpr u16 formatTagExtensible = 0xFFFE;
	// size of the fields WAVEFORMATEXTENSIBLE adds behind WAVEFORMATEX
	constexpr u16 extensibleSize = 22;
	constexpr u16 floatBits = 32;
	// KSDATAFORMAT_SUBTYPE_IEEE_FLOAT in memory order
	constexpr std::array<u8, 16> subFormatFloat {
		0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71
	};
}

Result<DeviceFormat, DeviceError> hg::engine::audio::parseMixFormat(ref<const MixFormat> format_) {

	const auto isFloat = format_.formatTag == formatTagFloat || (
		format_.formatTag == formatTagExtensible &&
		format_.extraSize >= extensibleSize &&
		format_.subFormat == subFormatFloat
	);

	if (not isFloat || format_.bitsPerSample != floatBits || format_.channels == 0 || format_.sampleRate == 0) {
		return Unexpected { DeviceError::eUnsupportedFormat };
	}

	return DeviceFormat { .sampleRate = format_.sampleRate, .channels = format_.channels };
}

std::chrono::nanoseconds hg::engine::audio::queuedTime(ref<const StreamClock> clock_) noexcept {

	auto queued = durationOf(clock_.written, clock_.sampleRate) - durationOf(clock_.position, clock_.frequency);

	// a position of zero means the device has not started to move, so no time passed for it
	if (clock_.position != 0 && clock_.now > clock_.positionAt) {
		queued -= std::chrono::nanoseconds { (clock_.now - clock_.positionAt) * 100 };
	}

	return std::max(queued, std::chrono::nanoseconds::zero());
}
