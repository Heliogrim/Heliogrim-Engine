module;
module Engine.Audio.Runtime;

import Engine.Audio.Dsp;
import Engine.Common;
import Engine.Config;
import std;

using namespace hg::engine::audio;
using namespace hg;

dsp::BlockFormat AudioConfig::format(const u32 sampleRate_, const u32 channels_) const noexcept {
	return dsp::BlockFormat {
		.sampleRate = sampleRate_,
		.blockSize = dsp::defaultBlockSize(sampleRate_),
		.channels = channels_,
		.stftSize = dsp::scaledStftSize(stftSize, sampleRate_)
	};
}

AudioConfig AudioConfig::fromConfig(ref<const engine::Config> config_) {
	constexpr auto fallback = defaultAudioConfig.stftSize;
	const auto size = config_.getOrDefault<u32>(engine::cfg::AudioConfigProperty::eStftSize, fallback).value_or(fallback);

	const auto valid = std::has_single_bit(size) && size >= dsp::minStftSize && size <= maxStftSize;
	return AudioConfig { .stftSize = valid ? size : fallback };
}
