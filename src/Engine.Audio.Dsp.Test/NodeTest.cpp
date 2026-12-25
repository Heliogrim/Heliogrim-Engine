#include <gtest/gtest.h>

/**/

#include "Signal.hpp"

/**/

import Engine.Audio.Dsp;
import Engine.Common;
import std;

using namespace hg::engine::audio::dsp;
using namespace hg;

namespace hg::test {
	namespace {
		constexpr u32 rates[] { 44100u, 48000u, 96000u };

		struct alignas(64) CacheLine {
			std::array<std::byte, 64> bytes;
		};

		/** Drives one node block by block; spectral nodes are wrapped in an analysis and a synthesis node. */
		class NodeRun {
		public:
			NodeRun(const NodeKind kind_, const u32 sampleRate_, const u32 channels_ = 1u);

		private:
			ref<const NodeInfo> _info;
			BlockFormat _format;
			RealFft _fft;

			std::vector<CacheLine> _constants;
			std::vector<CacheLine> _state;
			std::unique_ptr<NodeRun> _analysis;
			std::unique_ptr<NodeRun> _synthesis;

		public:
			void finalize(const std::vector<f32>& values_);

			/** `input_` is planar and a whole number of blocks long. */
			[[nodiscard]] std::vector<f32> run(std::span<const f32> input_);

			/** One block; `in_` may be null. */
			void process(ptr<const f32> in_, ptr<f32> out_);
		};

		/** At least one second, a whole number of blocks. */
		[[nodiscard]] std::size_t oneSecond(const u32 sampleRate_);

		/** Level of the output relative to a sine input of `frequency_`, after a settle time of 100 ms. */
		[[nodiscard]] f64 responseDb(const NodeKind kind_, const std::vector<f32>& values_, const u32 sampleRate_, const f64 frequency_);

		[[nodiscard]] f32 largestStep(std::span<const f32> signal_);

		/** Square wave just below the `f32` range. */
		[[nodiscard]] std::vector<f32> hugeSquare(const std::size_t count_, const std::size_t period_);

		/** Two mono signals as a planar stereo stream of `blockSize_` blocks. */
		[[nodiscard]] std::vector<f32> planarStereo(std::span<const f32> left_, std::span<const f32> right_, const std::size_t blockSize_);
	}

	TEST(Node, EveryKindIsComplete) {
		for (u16 kind = 0; kind <= std::to_underlying(NodeKind::eSynthesis); ++kind) {
			const auto& info = nodeInfo(static_cast<NodeKind>(kind));
			EXPECT_NE(info.stateBytes, nullptr) << info.name;
			EXPECT_NE(info.finalize, nullptr) << info.name;
			EXPECT_NE(info.process, nullptr) << info.name;
		}
	}

	TEST(Node, InputAndOutputCopy) {
		const auto input = noise(2u * 256u);

		for (const auto kind : { NodeKind::eInput, NodeKind::eOutput }) {
			auto node = NodeRun { kind, 48000u, 2u };
			EXPECT_EQ(node.run(input), input);
		}
	}

	TEST(Node, LowPassResponse) {
		const auto values = std::vector { 1000.F, .7071F };
		for (const auto rate : rates) {
			SCOPED_TRACE(rate);
			EXPECT_NEAR(responseDb(NodeKind::eLowPass, values, rate, 1000.), -3., .3);
			EXPECT_LT(responseDb(NodeKind::eLowPass, values, rate, 2000.), -11.5);
			EXPECT_NEAR(responseDb(NodeKind::eLowPass, values, rate, 100.), 0., .1);
		}
	}

	TEST(Node, HighPassResponse) {
		const auto values = std::vector { 1000.F, .7071F };
		for (const auto rate : rates) {
			SCOPED_TRACE(rate);
			EXPECT_NEAR(responseDb(NodeKind::eHighPass, values, rate, 1000.), -3., .3);
			EXPECT_LT(responseDb(NodeKind::eHighPass, values, rate, 500.), -11.5);
			EXPECT_NEAR(responseDb(NodeKind::eHighPass, values, rate, 10000.), 0., .1);
		}
	}

	TEST(Node, GainScalesFromTheFirstSample) {
		for (const auto rate : rates) {
			SCOPED_TRACE(rate);
			EXPECT_NEAR(responseDb(NodeKind::eGain, { -6.F }, rate, 1000.), -6., .01);

			auto node = NodeRun { NodeKind::eGain, rate };
			node.finalize({ -6.F });
			const auto output = node.run(std::vector<f32>(512u, 1.F));
			EXPECT_NEAR(output.front(), .501187F, 1e-5F);
		}
	}

	TEST(Node, SineHasRequestedFrequencyOnEveryChannel) {
		for (const auto rate : rates) {
			SCOPED_TRACE(rate);
			auto node = NodeRun { NodeKind::eSine, rate, 2u };
			node.finalize({ 997.F, 0.F });

			const auto blockSize = static_cast<std::size_t>(defaultBlockSize(rate));
			const auto output = node.run(std::vector<f32>(2u * oneSecond(rate)));

			auto left = std::vector<f32> {};
			auto right = std::vector<f32> {};
			for (std::size_t offset = 0; offset < output.size(); offset += 2u * blockSize) {
				left.append_range(std::span { output }.subspan(offset, blockSize));
				right.append_range(std::span { output }.subspan(offset + blockSize, blockSize));
			}
			EXPECT_NEAR(hg::test::zeroCrossingFrequency(left, rate), 997., .997);
			EXPECT_NEAR(levelDb(left, 0u), -3.01, .01);
			EXPECT_EQ(left, right);
		}
	}

	TEST(Node, FftEqResponse) {
		const auto flat = std::vector<f32>(10u, 6.F);
		auto single = std::vector<f32>(10u, 0.F);
		single[5] = 6.F;

		for (const auto rate : rates) {
			SCOPED_TRACE(rate);
			EXPECT_NEAR(responseDb(NodeKind::eFftEq, flat, rate, 1000.), 6., .1);
			EXPECT_NEAR(responseDb(NodeKind::eFftEq, single, rate, 1000.), 6., 1.);
			EXPECT_NEAR(responseDb(NodeKind::eFftEq, single, rate, 125.), 0., 1.);
		}
	}

	TEST(Node, GainChangeRampsWithoutStep) {
		for (const auto rate : rates) {
			SCOPED_TRACE(rate);
			const auto input = sine(4u * 512u, 1000., rate);
			const auto half = input.size() / 2u;
			auto node = NodeRun { NodeKind::eGain, rate };

			node.finalize({ 0.F });
			auto output = node.run(std::span { input }.first(half));
			node.finalize({ -96.F });
			output.append_range(node.run(std::span { input }.subspan(half)));

			EXPECT_LE(largestStep(output), 1.5F * largestStep(input));
			EXPECT_NEAR(output.back(), 0.F, 1e-4F);
		}
	}

	TEST(Node, ExtremeValuesGiveFiniteOutput) {
		constexpr auto inf = std::numeric_limits<f32>::infinity();
		constexpr auto nan = std::numeric_limits<f32>::quiet_NaN();

		for (const auto kind : { NodeKind::eSine, NodeKind::eGain, NodeKind::eLowPass, NodeKind::eHighPass, NodeKind::eFftEq }) {
			const auto count = nodeInfo(kind).parameters.size();
			for (const auto value : { inf, -inf, nan, 20000.F }) {
				SCOPED_TRACE(testing::Message {} << nodeInfo(kind).name << " " << value);
				auto node = NodeRun { kind, 44100u };
				node.finalize(std::vector<f32>(count, value));

				const auto output = node.run(noise(16u * 256u));
				EXPECT_TRUE(allFinite(output));
			}
		}
	}

	TEST(Node, ChannelsAreIndependentAndInputIsUntouched) {
		constexpr auto count = std::size_t { 8u * 512u };
		const auto signals = noise(2u * count);
		const auto channels = std::array { std::span { signals }.first(count), std::span { signals }.subspan(count) };

		for (const auto kind : { NodeKind::eGain, NodeKind::eLowPass, NodeKind::eHighPass, NodeKind::eFftEq }) {
			SCOPED_TRACE(nodeInfo(kind).name);
			const auto values = std::vector<f32>(nodeInfo(kind).parameters.size(), 3.F);
			auto both = NodeRun { kind, 96000u, 2u };
			both.finalize(values);

			const auto input = planarStereo(channels[0], channels[1], 512u);
			const auto output = both.run(input);
			EXPECT_EQ(input, planarStereo(channels[0], channels[1], 512u));

			for (auto channel = 0uz; channel < channels.size(); ++channel) {
				SCOPED_TRACE(channel);
				auto mono = NodeRun { kind, 96000u };
				mono.finalize(values);
				const auto expected = mono.run(channels[channel]);
				for (std::size_t i = 0; i < count; ++i) {
					ASSERT_EQ(output[i / 512u * 1024u + channel * 512u + i % 512u], expected[i]) << i;
				}
			}
		}
	}

	TEST(Node, InfoOfEveryKind) {
		using enum NodeKind;
		using enum Domain;

		struct Expected {
			NodeKind kind;
			std::string_view name;
			Domain in;
			Domain out;
			bool linearTimeInvariant;
			std::size_t parameters;
			u32 latency;
		};

		for (const auto& expected : {
				Expected { eInput, "input", eTime, eTime, false, 0uz, 0u },
				Expected { eOutput, "output", eTime, eTime, false, 0uz, 0u },
				Expected { eSine, "sine", eTime, eTime, false, 2uz, 0u },
				Expected { eGain, "gain", eTime, eTime, true, 1uz, 0u },
				Expected { eLowPass, "lowPass", eTime, eTime, true, 2uz, 0u },
				Expected { eHighPass, "highPass", eTime, eTime, true, 2uz, 0u },
				Expected { eFftEq, "fftEq", eSpectral, eSpectral, true, 10uz, 0u },
				Expected { eAnalysis, "analysis", eTime, eSpectral, false, 0uz, 0u },
				Expected { eSynthesis, "synthesis", eSpectral, eTime, false, 0uz, 768u }
			}) {
			SCOPED_TRACE(expected.name);
			const auto& info = nodeInfo(expected.kind);
			EXPECT_EQ(info.name, expected.name);
			EXPECT_EQ(info.in, expected.in);
			EXPECT_EQ(info.out, expected.out);
			EXPECT_EQ(info.linearTimeInvariant, expected.linearTimeInvariant);
			EXPECT_EQ(info.parameters.size(), expected.parameters);
			EXPECT_EQ(info.latency, expected.latency);
		}
	}

	TEST(Node, CopyWithoutInputWritesSilence) {
		for (const auto kind : { NodeKind::eInput, NodeKind::eOutput }) {
			auto node = NodeRun { kind, 48000u, 2u };
			auto output = std::vector<f32>(2u * 256u, 1.F);
			node.process(nullptr, output.data());
			EXPECT_EQ(output, std::vector<f32>(output.size(), 0.F));
		}
	}

	TEST(Node, SineChangeKeepsItsPhase) {
		for (const auto rate : rates) {
			SCOPED_TRACE(rate);
			const auto silence = std::vector<f32>(oneSecond(rate));
			auto node = NodeRun { NodeKind::eSine, rate };

			node.finalize({ 997.F, 0.F });
			auto output = node.run(silence);
			node.finalize({ 500.F, 0.F });
			const auto after = node.run(silence);
			output.append_range(after);

			// Skips the block that ramps from the old frequency.
			EXPECT_NEAR(hg::test::zeroCrossingFrequency(std::span { after }.subspan(rate / 10u), rate), 500., .5);
			EXPECT_LE(largestStep(output), static_cast<f32>(2. * std::sin(std::numbers::pi * 997. / rate) + 1e-4));
		}
	}

	TEST(Node, BiquadChangeMovesTheCutoff) {
		for (const auto rate : rates) {
			SCOPED_TRACE(rate);
			const auto input = sine(oneSecond(rate), 2000., rate, .25F);
			auto node = NodeRun { NodeKind::eLowPass, rate };

			node.finalize({ 100.F, .7071F });
			const auto closed = node.run(input);
			node.finalize({ 10000.F, .7071F });
			const auto open = node.run(input);

			const auto reference = levelDb(input, rate / 10u);
			EXPECT_LT(levelDb(closed, rate / 10u) - reference, -40.);
			EXPECT_NEAR(levelDb(open, rate / 10u) - reference, 0., .5);
		}
	}

	TEST(Node, BiquadStaysPreciseAtLowCutoffs) {
		constexpr auto cutoff = 10.;
		constexpr auto q = 20.;

		for (const auto kind : { NodeKind::eLowPass, NodeKind::eHighPass }) {
			for (const auto rate : rates) {
				SCOPED_TRACE(testing::Message {} << nodeInfo(kind).name << " " << rate);
				const auto input = sine(2u * oneSecond(rate), cutoff / 2., rate, .25F);
				auto node = NodeRun { kind, rate };
				node.finalize({ static_cast<f32>(cutoff), static_cast<f32>(q) });
				const auto output = node.run(input);

				// Reference: direct form I in double precision
				const auto omega = 2. * std::numbers::pi * cutoff / rate;
				const auto alpha = std::sin(omega) / (2. * q);
				const auto sign = kind == NodeKind::eLowPass ? 1. : -1.;
				const auto gain = (1. - sign * std::cos(omega)) / 2.;

				auto x1 = 0.;
				auto x2 = 0.;
				auto y1 = 0.;
				auto y2 = 0.;
				auto reference = std::vector<f32> {};
				auto difference = std::vector<f32> {};
				for (auto i = 0uz; i < input.size(); ++i) {
					const auto x = static_cast<f64>(input[i]);
					const auto feedback = 2. * std::cos(omega) * y1 - (1. - alpha) * y2;
					const auto y = (gain * (x + sign * 2. * x1 + x2) + feedback) / (1. + alpha);
					x2 = std::exchange(x1, x);
					y2 = std::exchange(y1, y);

					reference.push_back(static_cast<f32>(y));
					difference.push_back(static_cast<f32>(static_cast<f64>(output[i]) - y));
				}
				EXPECT_LT(levelDb(difference, 0u) - levelDb(reference, 0u), -120.);
			}
		}
	}

	TEST(Node, BiquadRecoversFromHugeInput) {
		for (const auto rate : rates) {
			SCOPED_TRACE(rate);
			auto node = NodeRun { NodeKind::eLowPass, rate };
			node.finalize({ 10.F, 20.F });
			static_cast<void>(node.run(sine(2u * oneSecond(rate), 10., rate, 1e38F)));

			// Without the reset the state rings above the `f32` range for about a second
			const auto tail = node.run(std::vector<f32>(oneSecond(rate)));
			EXPECT_TRUE(allFinite(std::span { tail }.subspan(rate / 10u)));
		}
	}

	TEST(Node, BiquadOutputStaysFiniteInsideABlock) {
		for (const auto kind : { NodeKind::eLowPass, NodeKind::eHighPass }) {
			for (const auto rate : rates) {
				const auto blockSize = std::size_t { defaultBlockSize(rate) };
				// The low pass only leaves the `f32` range near its resonance, at the 1 kHz cutoff
				const auto shortPeriod = std::size_t { kind == NodeKind::eLowPass ? rate / 1000u : 7u };
				for (const auto period : { blockSize, shortPeriod }) {
					SCOPED_TRACE(testing::Message {} << nodeInfo(kind).name << " " << rate << " " << period);
					auto node = NodeRun { kind, rate };
					node.finalize({ 1000.F, nodeInfo(kind).parameters[1].max });

					const auto output = node.run(hugeSquare(16u * blockSize, period));
					for (auto block = std::size_t { 0u }; block < 16u; ++block) {
						EXPECT_TRUE(allFinite(std::span { output }.subspan(block * blockSize, blockSize))) << block;
					}
				}
			}
		}
	}

	TEST(Node, BiquadIsNormalAfterOverload) {
		for (const auto kind : { NodeKind::eLowPass, NodeKind::eHighPass }) {
			for (const auto rate : rates) {
				const auto blockSize = std::size_t { defaultBlockSize(rate) };
				auto withNan = noise(blockSize);
				withNan[blockSize / 2u] = std::numeric_limits<f32>::quiet_NaN();

				SCOPED_TRACE(testing::Message {} << nodeInfo(kind).name << " " << rate);
				auto node = NodeRun { kind, rate };
				node.finalize({ 1000.F, .7071F });
				auto fresh = NodeRun { kind, rate };
				fresh.finalize({ 1000.F, .7071F });
				EXPECT_TRUE(allFinite(node.run(withNan)));

				const auto input = noise(oneSecond(rate));
				EXPECT_NEAR(levelDb(node.run(input), rate / 2u), levelDb(fresh.run(input), rate / 2u), .01);
			}
		}
	}

	TEST(Node, FftEqChangeMovesTheGain) {
		for (const auto rate : rates) {
			SCOPED_TRACE(rate);
			const auto input = sine(oneSecond(rate), 1000., rate, .25F);
			auto node = NodeRun { NodeKind::eFftEq, rate };

			node.finalize(std::vector<f32>(10u, 0.F));
			const auto flat = node.run(input);
			node.finalize(std::vector<f32>(10u, 6.F));
			const auto raised = node.run(input);

			const auto reference = levelDb(input, rate / 10u);
			EXPECT_NEAR(levelDb(flat, rate / 10u) - reference, 0., .1);
			EXPECT_NEAR(levelDb(raised, rate / 10u) - reference, 6., .1);
		}
	}

	TEST(Node, FftEqStrongContrastStaysFinite) {
		auto values = std::vector<f32>(10u, 24.F);
		std::fill_n(values.begin(), 4u, -24.F);

		for (const auto rate : rates) {
			SCOPED_TRACE(rate);
			const auto measured = responseDb(NodeKind::eFftEq, values, rate, 125.);
			std::cout << "fftEq -24/+24 dB contrast, gain at 125 Hz, " << rate << " Hz: " << measured << " dB\n";
			EXPECT_TRUE(std::isfinite(measured));
			EXPECT_GT(measured, -60.);
		}
	}
}

/**/

namespace hg::test {
	namespace {
		NodeRun::NodeRun(const NodeKind kind_, const u32 sampleRate_, const u32 channels_) :
			_info(nodeInfo(kind_)),
			_format { .sampleRate = sampleRate_, .blockSize = defaultBlockSize(sampleRate_), .channels = channels_ },
			_fft(fftSize) {
			_constants.resize((_info.constantBytes + 63u) / 64u);
			_state.resize((_info.stateBytes(_format) + 63u) / 64u);

			if (_info.in == Domain::eSpectral && _info.out == Domain::eSpectral) {
				_analysis = make_uptr<NodeRun>(NodeKind::eAnalysis, sampleRate_, channels_);
				_synthesis = make_uptr<NodeRun>(NodeKind::eSynthesis, sampleRate_, channels_);
			}
		}

		void NodeRun::finalize(const std::vector<f32>& values_) {
			_info.finalize(_format, values_, std::as_writable_bytes(std::span { _constants }), _fft);
		}

		std::vector<f32> NodeRun::run(std::span<const f32> input_) {
			const auto stride = static_cast<std::size_t>(_format.channels) * _format.blockSize;
			auto output = std::vector<f32>(input_.size());
			auto spectrum = std::vector<f32>(static_cast<std::size_t>(_format.channels) * (_format.blockSize / hopSize) * binCount * 2u);
			auto processed = spectrum;

			for (std::size_t offset = 0; offset < input_.size(); offset += stride) {
				if (not _analysis) {
					process(input_.data() + offset, output.data() + offset);
					continue;
				}

				_analysis->process(input_.data() + offset, spectrum.data());
				const auto frames = spectrum;
				process(spectrum.data(), processed.data());
				EXPECT_EQ(spectrum, frames);
				const auto synthesisInput = processed;
				_synthesis->process(processed.data(), output.data() + offset);
				EXPECT_EQ(processed, synthesisInput);
			}
			return output;
		}

		void NodeRun::process(ptr<const f32> in_, ptr<f32> out_) {
			_info.process(
				{
					.format = _format,
					.constants = std::as_bytes(std::span { _constants }),
					.state = std::as_writable_bytes(std::span { _state }),
					.in = in_,
					.out = out_,
					.fft = _fft
				}
			);
		}

		std::size_t oneSecond(const u32 sampleRate_) {
			const auto blockSize = defaultBlockSize(sampleRate_);
			return static_cast<std::size_t>((sampleRate_ + blockSize - 1u) / blockSize) * blockSize;
		}

		f64 responseDb(const NodeKind kind_, const std::vector<f32>& values_, const u32 sampleRate_, const f64 frequency_) {
			const auto input = hg::test::sine(oneSecond(sampleRate_), frequency_, sampleRate_, .25F);
			auto node = NodeRun { kind_, sampleRate_ };
			node.finalize(values_);
			const auto output = node.run(input);

			const auto settle = sampleRate_ / 10u;
			const auto result = hg::test::levelDb(output, settle) - hg::test::levelDb(input, settle);
			return result;
		}

		std::vector<f32> planarStereo(std::span<const f32> left_, std::span<const f32> right_, const std::size_t blockSize_) {
			auto result = std::vector<f32> {};
			for (std::size_t offset = 0; offset < left_.size(); offset += blockSize_) {
				result.append_range(left_.subspan(offset, blockSize_));
				result.append_range(right_.subspan(offset, blockSize_));
			}
			return result;
		}

		std::vector<f32> hugeSquare(const std::size_t count_, const std::size_t period_) {
			auto result = std::vector<f32>(count_);
			for (auto i = std::size_t { 0u }; i < count_; ++i) {
				result[i] = 2u * (i % period_) < period_ ? 3e38F : -3e38F;
			}
			return result;
		}

		f32 largestStep(std::span<const f32> signal_) {
			auto result = 0.F;
			for (std::size_t i = 1; i < signal_.size(); ++i) {
				result = std::max(result, std::abs(signal_[i] - signal_[i - 1]));
			}
			return result;
		}
	}
}
