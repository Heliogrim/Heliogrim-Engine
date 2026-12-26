#include <gtest/gtest.h>

/**/

#include "NodeRun.hpp"
#include "Signal.hpp"

/**/

import Engine.Audio.Dsp;
import Engine.Common;
import std;

using namespace hg::engine::audio::dsp;
using namespace hg;

namespace hg::test {
	namespace {
		/** Level of the output relative to a sine input of `frequency_`, after a settle time of 100 ms. */
		[[nodiscard]] f64 responseDb(const NodeKind kind_, ref<const std::vector<f32>> values_, const u32 sampleRate_, const f64 frequency_);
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

	TEST(Node, SpectralEqResponse) {
		const auto flat = std::vector<f32>(10u, 6.F);
		auto single = std::vector<f32>(10u, 0.F);
		single[5] = 6.F;

		for (const auto rate : rates) {
			SCOPED_TRACE(rate);
			EXPECT_NEAR(responseDb(NodeKind::eSpectralEq, flat, rate, 1000.), 6., .1);
			EXPECT_NEAR(responseDb(NodeKind::eSpectralEq, single, rate, 1000.), 6., 1.);
			EXPECT_NEAR(responseDb(NodeKind::eSpectralEq, single, rate, 125.), 0., 1.);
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

		for (const auto kind : {
				NodeKind::eSine,
				NodeKind::eGain,
				NodeKind::eLowPass,
				NodeKind::eHighPass,
				NodeKind::eSpectralEq,
				NodeKind::eParametricEq,
				NodeKind::eConvolutionEq
			}) {
			const auto count = nodeInfo(kind).parameters.size();
			for (const auto value : { inf, -inf, nan, 20000.F }) {
				SCOPED_TRACE(testing::Message {} << nodeInfo(kind).name << " " << value);
				auto node = NodeRun { kind, 44100u };
				node.finalize(std::vector<f32>(count, value));

				const auto output = node.run(noise(16u * 256u));
				EXPECT_TRUE(allFinite(output));
			}
		}

		// The values above switch every band of the Parametric EQ to the same end, here each type meets each end
		for (const auto type : { 1.F, 2.F, 3.F, 4.F }) {
			for (const auto frequency : { 10.F, 20000.F }) {
				for (const auto gain : { -24.F, 24.F }) {
					for (const auto q : { .1F, 20.F }) {
						SCOPED_TRACE(testing::Message {} << type << " " << frequency << " " << gain << " " << q);
						auto values = std::vector<f32> {};
						for (auto band = 0u; band < 10u; ++band) {
							values.append_range(std::array { type, frequency, gain, q });
						}
						auto node = NodeRun { NodeKind::eParametricEq, 44100u };
						node.finalize(values);

						// The output alone cannot show a bad design, because a sample that is not finite becomes 0
						auto biquads = std::array<BiquadCoefficients, 10> {};
						std::memcpy(biquads.data(), node.constants().data(), sizeof(biquads));
						for (ref<const BiquadCoefficients> biquad : biquads) {
							EXPECT_TRUE(allFinite(biquad));
						}

						EXPECT_TRUE(allFinite(node.run(noise(16u * 256u))));
					}
				}
			}
		}
	}

	TEST(Node, ChannelsAreIndependentAndInputIsUntouched) {
		constexpr auto count = std::size_t { 8u * 512u };
		const auto signals = noise(2u * count);
		const auto channels = std::array { std::span { signals }.first(count), std::span { signals }.subspan(count) };

		for (const auto kind : {
				NodeKind::eGain,
				NodeKind::eLowPass,
				NodeKind::eHighPass,
				NodeKind::eSpectralEq,
				NodeKind::eParametricEq,
				NodeKind::eConvolutionEq
			}) {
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
				Expected { eSpectralEq, "spectralEq", eSpectral, eSpectral, true, 10uz, 0u },
				Expected { eParametricEq, "parametricEq", eTime, eTime, true, 40uz, 0u },
				Expected { eConvolutionEq, "convolutionEq", eTime, eTime, true, 10uz, 0u },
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
			EXPECT_EQ(info.latency(BlockFormat { 48000u, 256u, 1u }), expected.latency);
		}

		const auto parameters = nodeInfo(eParametricEq).parameters;
		for (const auto band : { 0uz, 9uz }) {
			const ParameterInfo expected[] {
				{ "type", 0.F, 4.F, 0.F },
				{ "frequency", 10.F, 20000.F, band == 0uz ? 31.25F : 16000.F },
				{ "gain", -24.F, 24.F, 0.F },
				{ "q", .1F, 20.F, 1.414F }
			};
			for (auto field = 0uz; field < 4uz; ++field) {
				SCOPED_TRACE(testing::Message {} << "band " << band << " field " << field);
				ref<const ParameterInfo> parameter = parameters[band * 4uz + field];
				EXPECT_EQ(parameter.name, expected[field].name);
				EXPECT_EQ(parameter.min, expected[field].min);
				EXPECT_EQ(parameter.max, expected[field].max);
				EXPECT_EQ(parameter.initial, expected[field].initial);
			}
		}

		// The type is rounded to the nearest one
		const auto input = noise(4096uz);
		const auto typed = [&input](const f32 type_) {
			auto values = octaveBellValues({ 12.F });
			values[0] = type_;
			auto node = NodeRun { eParametricEq, 48000u };
			node.finalize(values);
			return node.run(input);
		};
		EXPECT_EQ(typed(1.6F), typed(2.F));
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

	TEST(Node, SpectralEqChangeMovesTheGain) {
		for (const auto rate : rates) {
			SCOPED_TRACE(rate);
			const auto input = sine(oneSecond(rate), 1000., rate, .25F);
			auto node = NodeRun { NodeKind::eSpectralEq, rate };

			node.finalize(std::vector<f32>(10u, 0.F));
			const auto flat = node.run(input);
			node.finalize(std::vector<f32>(10u, 6.F));
			const auto raised = node.run(input);

			const auto reference = levelDb(input, rate / 10u);
			EXPECT_NEAR(levelDb(flat, rate / 10u) - reference, 0., .1);
			EXPECT_NEAR(levelDb(raised, rate / 10u) - reference, 6., .1);
		}
	}

	TEST(Node, SpectralEqStrongContrastStaysFinite) {
		auto values = std::vector<f32>(10u, 24.F);
		std::fill_n(values.begin(), 4u, -24.F);

		for (const auto rate : rates) {
			SCOPED_TRACE(rate);
			const auto measured = responseDb(NodeKind::eSpectralEq, values, rate, 125.);
			std::cout << "spectralEq -24/+24 dB contrast, gain at 125 Hz, " << rate << " Hz: " << measured << " dB\n";
			EXPECT_TRUE(std::isfinite(measured));
			EXPECT_GT(measured, -60.);
		}
	}
}

/**/

namespace hg::test {
	namespace {
		f64 responseDb(const NodeKind kind_, ref<const std::vector<f32>> values_, const u32 sampleRate_, const f64 frequency_) {
			const auto input = sine(oneSecond(sampleRate_), frequency_, sampleRate_, .25F);
			auto node = NodeRun { kind_, sampleRate_ };
			node.finalize(values_);
			const auto output = node.run(input);

			const auto settle = sampleRate_ / 10u;
			const auto result = levelDb(output, settle) - levelDb(input, settle);
			return result;
		}
	}
}
