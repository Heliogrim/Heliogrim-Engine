module;
module Engine.Audio.Runtime;

import Engine.Asserts;
import Engine.Audio.Dsp;
import Engine.Common;
import std;

using namespace hg::engine::audio;
using namespace hg;

namespace {
	constexpr auto mixChannels = 2u;
	constexpr u64 nanosecondsPerSecond = 1'000'000'000;
}

std::chrono::nanoseconds hg::engine::audio::durationOf(const u64 count_, const u64 perSecond_) noexcept {

	if (perSecond_ == 0) {
		return std::chrono::nanoseconds::zero();
	}

	return std::chrono::seconds { count_ / perSecond_ } +
		std::chrono::nanoseconds { (count_ % perSecond_) * nanosecondsPerSecond / perSecond_ };
}

BlockAdapter::BlockAdapter(ref<BlockSource> source_) :
	_source(source_),
	_block(std::size_t { mixChannels } * dsp::maxBlockSize) {}

void BlockAdapter::reset(ref<const dsp::BlockFormat> format_, const u32 deviceChannels_) noexcept {
	::hg::assertrt(dsp::isValid(format_) && format_.channels == mixChannels && deviceChannels_ > 0u);

	_format = format_;
	_deviceChannels = deviceChannels_;
	_read = _format.blockSize;
}

void BlockAdapter::fill(std::span<f32> interleaved_, const AudioClock::time_point firstFrameAt_) noexcept {
	::hg::assertrt(_deviceChannels > 0u && interleaved_.size() % _deviceChannels == 0u);

	const auto size = std::size_t { _format.blockSize };
	const auto frames = interleaved_.size() / _deviceChannels;
	const auto block = std::span { _block }.first(size * mixChannels);

	for (auto written = 0uz; written < frames;) {
		if (_read == size) {
			const auto before = durationOf(written, _format.sampleRate);
			_source.render({ .format = _format, .outputAt = firstFrameAt_ + before }, block);
			_read = 0uz;
		}

		const auto count = std::min(frames - written, size - _read);
		const auto left = block.subspan(_read, count);
		const auto right = block.subspan(size + _read, count);
		const auto target = interleaved_.subspan(written * _deviceChannels, count * _deviceChannels);

		if (_deviceChannels == 1u) {
			for (auto i = 0uz; i < count; ++i) {
				target[i] = 0.5F * (left[i] + right[i]);
			}

		} else {
			std::ranges::fill(target, 0.F);
			for (auto i = 0uz; i < count; ++i) {
				target[i * _deviceChannels] = left[i];
				target[i * _deviceChannels + 1uz] = right[i];
			}
		}

		_read += count;
		written += count;
	}
}
