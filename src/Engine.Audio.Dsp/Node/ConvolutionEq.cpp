module;
module Engine.Audio.Dsp;

import Engine.Common;
import std;

import :Node.Kernel;

using namespace hg::engine::audio::dsp;
using namespace hg;

namespace {
	/** Sizes and offsets of the state in bytes, every part on a 64-byte boundary. */
	struct Layout {
		std::size_t partition;
		std::size_t count;
		std::size_t bins;

		std::size_t spectraBytes;
		std::size_t channelBytes;

		std::size_t filter;
		std::size_t time;
		std::size_t sum;

		std::size_t bytes;
	};

	struct Header {
		u32 head;

		u32 generation;
		u32 primed;
	};

	inline constexpr auto headerBytes = byteAlignment;

	[[nodiscard]] Layout layoutOf(ref<const BlockFormat> format_) noexcept;

	void convolve(
		ptr<const std::complex<f32>> ring_,
		ptr<const std::complex<f32>> filter_,
		ref<const Layout> layout_,
		const std::size_t newest_,
		std::span<std::complex<f32>> sum_
	) noexcept;
}

u32 hg::engine::audio::dsp::convolutionEqConstantBytes(ref<const BlockFormat> format_) noexcept {
	const auto layout = layoutOf(format_);
	return static_cast<u32>(layout.count * layout.bins * sizeof(std::complex<f32>));
}

u32 hg::engine::audio::dsp::convolutionEqStateBytes(ref<const BlockFormat> format_) noexcept {
	return static_cast<u32>(layoutOf(format_).bytes);
}

// `prepared`, so this runs off the audio thread and may allocate; running out of memory ends the program
void hg::engine::audio::dsp::finalizeConvolutionEq(
	ref<const BlockFormat> format_,
	std::span<const f32> values_,
	std::span<std::byte> constants_,
	ref<const Transforms> transforms_
) noexcept {
	auto bands = std::array<f32, 10> {};
	for (u32 i = 0; i < bands.size(); ++i) {
		bands[i] = parameterValue(NodeKind::eConvolutionEq, values_, i);
	}

	// Minimum phase by the real cepstrum, four times the filter length against aliasing in time
	const auto taps = std::size_t { convolutionTaps(format_.sampleRate) };
	const auto size = 4uz * taps;
	const auto design = RealFft { static_cast<u32>(size) };
	auto spectrum = std::vector<std::complex<f32>>(size / 2uz + 1uz);
	auto impulse = std::vector<f32>(size);

	for (auto k = 0uz; k < spectrum.size(); ++k) {
		const auto frequency = static_cast<f32>(k) * static_cast<f32>(format_.sampleRate) / static_cast<f32>(size);
		spectrum[k] = octaveBandCurve(bands, frequency) * (std::numbers::ln10_v<f32> / 20.F);
	}
	design.inverse(spectrum, impulse);

	for (auto n = 1uz; n < size / 2uz; ++n) {
		impulse[n] *= 2.F;
	}
	std::fill(impulse.begin() + size / 2uz + 1uz, impulse.end(), 0.F);
	design.forward(impulse, spectrum);

	for (auto& bin : spectrum) {
		bin = std::polar(std::exp(bin.real()), bin.imag());
	}
	spectrum.front().imag(0.F);
	spectrum.back().imag(0.F);
	design.inverse(spectrum, impulse);

	const auto fade = taps / 4uz;
	for (auto n = taps - fade; n < taps; ++n) {
		const auto t = static_cast<f32>(n - (taps - fade) + 1uz) / static_cast<f32>(fade);
		impulse[n] *= .5F + .5F * std::cos(std::numbers::pi_v<f32> * t);
	}

	/**/

	const auto layout = layoutOf(format_);
	auto spectra = std::vector<std::complex<f32>>(layout.count * layout.bins);
	auto frame = std::vector<f32>(2uz * layout.partition);
	for (auto i = 0uz; i < layout.count; ++i) {
		std::copy_n(impulse.begin() + i * layout.partition, layout.partition, frame.begin());
		transforms_.partition.forward(frame, std::span { spectra }.subspan(i * layout.bins, layout.bins));
	}
	writeConstantArray<std::complex<f32>>(constants_, spectra);
}

// Partitioned overlap-save, adds no delay
void hg::engine::audio::dsp::processConvolutionEq(ref<const ProcessArgs> args_) noexcept {
	const auto layout = layoutOf(args_.format);
	const auto partition = layout.partition, bins = layout.bins;
	auto& header = *stateOf<Header>(args_.state);

	const auto target = constantArrayOf<std::complex<f32>>(args_.constants);
	const auto inUse = arrayOf<std::complex<f32>>(args_.state.subspan(layout.filter, args_.constants.size()));
	const auto time = arrayOf<f32>(args_.state.subspan(layout.time, 2uz * partition * sizeof(f32)));
	const auto sum = arrayOf<std::complex<f32>>(args_.state.subspan(layout.sum, bins * sizeof(std::complex<f32>)));

	const auto primed = header.primed != 0u;
	const auto fading = primed && header.generation != args_.generation;

	const auto blockSize = std::size_t { args_.format.blockSize };
	const auto steps = blockSize / partition;
	for (auto step = 0uz; step < steps; ++step) {
		const auto newest = (header.head + step) % layout.count;
		for (u32 channel = 0; channel < args_.format.channels; ++channel) {
			const auto own = args_.state.subspan(headerBytes + channel * layout.channelBytes, layout.channelBytes);
			const auto ring = arrayOf<std::complex<f32>>(own.first(layout.count * bins * sizeof(std::complex<f32>)));
			const auto previous = arrayOf<f32>(own.subspan(layout.spectraBytes, partition * sizeof(f32)));

			const auto offset = channel * blockSize + step * partition;
			const auto input = std::span { args_.in + offset, partition };

			// NaN and overload would stay in the ring for the whole filter length
			if (std::ranges::all_of(input, [](const f32 sample_) { return std::abs(sample_) <= 1e30F; })) {
				std::ranges::copy(input, time.begin() + partition);

			} else {
				std::fill(time.begin() + partition, time.end(), 0.F);
			}

			std::ranges::copy(previous, time.begin());
			std::copy_n(time.begin() + partition, partition, previous.begin());
			args_.transforms.partition.forward(time, ring.subspan(newest * bins, bins));

			const auto out = args_.out + offset;
			convolve(ring.data(), target.data(), layout, newest, sum);
			args_.transforms.partition.inverse(sum, time);
			std::copy_n(time.begin() + partition, partition, out);

			if (not fading) {
				continue;
			}

			convolve(ring.data(), inUse.data(), layout, newest, sum);
			args_.transforms.partition.inverse(sum, time);
			for (auto i = 0uz; i < partition; ++i) {
				const auto t = static_cast<f32>(step * partition + i + 1uz) / static_cast<f32>(blockSize);
				const auto weight = .5F - .5F * std::cos(std::numbers::pi_v<f32> * t);
				out[i] = std::lerp(time[partition + i], out[i], weight);
			}
		}
	}

	header.head = static_cast<u32>((header.head + steps) % layout.count);

	if (fading || not primed) {
		std::ranges::copy(target, inUse.begin());
		header.generation = args_.generation;
		header.primed = 1u;
	}
}

/**/

namespace {
	Layout layoutOf(ref<const BlockFormat> format_) noexcept {
		auto layout = Layout {};
		layout.partition = partitionSize(format_);
		layout.count = convolutionTaps(format_.sampleRate) / layout.partition;
		layout.bins = layout.partition + 1uz;

		layout.spectraBytes = alignedUp(layout.count * layout.bins * sizeof(std::complex<f32>));
		layout.channelBytes = layout.spectraBytes + alignedUp(layout.partition * sizeof(f32));

		layout.filter = headerBytes + format_.channels * layout.channelBytes;
		layout.time = layout.filter + layout.spectraBytes;
		layout.sum = layout.time + alignedUp(2uz * layout.partition * sizeof(f32));

		layout.bytes = layout.sum + alignedUp(layout.bins * sizeof(std::complex<f32>));
		return layout;
	}

	void convolve(
		ptr<const std::complex<f32>> ring_,
		ptr<const std::complex<f32>> filter_,
		ref<const Layout> layout_,
		const std::size_t newest_,
		std::span<std::complex<f32>> sum_
	) noexcept {
		std::ranges::fill(sum_, std::complex<f32> {});

		// Interleaved floats, `std::complex` multiplication checks for infinities
		const __restricted_ptr<f32> out = reinterpret_cast<ptr<f32>>(sum_.data());
		for (auto i = 0uz; i < layout_.count; ++i) {
			const auto slot = (newest_ + layout_.count - i) % layout_.count;
			const __restricted_ptr<const f32> x = reinterpret_cast<ptr<const f32>>(ring_ + slot * layout_.bins);
			const __restricted_ptr<const f32> h = reinterpret_cast<ptr<const f32>>(filter_ + i * layout_.bins);
			for (auto k = 0uz; k < 2uz * layout_.bins; k += 2uz) {
				out[k] += x[k] * h[k] - x[k + 1uz] * h[k + 1uz];
				out[k + 1uz] += x[k] * h[k + 1uz] + x[k + 1uz] * h[k];
			}
		}
	}
}
