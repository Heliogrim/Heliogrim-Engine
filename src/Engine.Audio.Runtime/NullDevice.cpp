module;
module Engine.Audio.Runtime;

import Engine.Asserts;
import Engine.Audio.Dsp;
import Engine.Common;
import std;

using namespace hg::engine::audio;
using namespace hg;

OfflineDevice::OfflineDevice(const dsp::BlockFormat format_) :
	_format(format_) {
	::hg::assertrt(dsp::isValid(_format));
}

Vector<f32> OfflineDevice::render(ref<BlockSource> source_, const u32 blocks_) {
	const auto size = std::size_t { _format.blockSize };
	const auto frames = size * blocks_;

	auto result = Vector<f32>(frames * _format.channels);
	auto block = Vector<f32>(size * _format.channels);

	for (auto at = 0uz; at < frames; at += size) {
		source_.render({ .format = _format }, block);

		// Planar per block into planar over the whole result
		for (auto channel = 0uz; channel < _format.channels; ++channel) {
			const auto samples = std::span { block }.subspan(channel * size, size);
			std::ranges::copy(samples, result.begin() + static_cast<std::ptrdiff_t>(channel * frames + at));
		}
	}
	return result;
}
