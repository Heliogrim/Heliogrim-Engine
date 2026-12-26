#include <gtest/gtest.h>

/**/

#include "NodeRun.hpp"
#include "Signal.hpp"

/**/

import Engine.Audio.Dsp;
import Engine.Common;
import Engine.Memory;
import std;

using namespace hg::engine::audio::dsp;
using namespace hg::engine;
using namespace hg;

namespace hg::test {
	namespace {
		using enum NodeKind;

		/** -24 dB. */
		constexpr auto impulse = .0630957344F;

		struct Setting {
			BandType type;
			f32 frequency;
			f32 gain;
			f32 q;
		};

		/** The initial values of the Parametric EQ, every band off. */
		std::vector<f32> eqDefaults();

		void setBand(ref<std::vector<f32>> values_, const std::size_t band_, ref<const Setting> setting_);

		/** Two seconds of the node's answer to an impulse. */
		std::vector<f32> impulseResponse(
			ref<const std::vector<f32>> values_,
			const u32 sampleRate_,
			const NodeKind kind_ = eParametricEq
		);

		/** Gain at `frequency_` as the direct Fourier sum of the impulse response. */
		f64 gainDb(std::span<const f32> response_, const u32 sampleRate_, const f64 frequency_);

		/**
		 * `input_`, planar per block, through a graph with one EQ. `valuesAt_` names the parameters of a
		 * block, a change is applied between two blocks.
		 */
		std::vector<f32> renderEq(
			ref<const BlockFormat> format_,
			std::span<const f32> input_,
			ref<const std::function<ptr<const std::vector<f32>>(std::size_t)>> valuesAt_,
			const NodeKind kind_ = eParametricEq
		);

		/** Largest energy above 2 kHz and largest total energy of any Hann window. */
		struct Energy {
			f64 high;
			f64 total;
		};

		Energy windowEnergy(std::span<const f32> signal_, const u32 sampleRate_);

		/**
		 * Switches from `first_` to `second_` and back and compares the result with the louder of both steady tones.
		 * Returns the output. `valuesAt_` replaces the default switching.
		 */
		std::vector<f32> expectNoClick(
			const u32 sampleRate_,
			const f64 frequency_,
			ref<const std::vector<f32>> first_,
			ref<const std::vector<f32>> second_,
			const f64 highBoundDb_,
			const NodeKind kind_ = eParametricEq,
			ref<const std::function<ptr<const std::vector<f32>>(std::size_t)>> valuesAt_ = {},
			const u32 blockSize_ = 0u
		);

		/** Blocks of each phase of `expectNoClick`; a multiple of 3 would switch on a zero crossing at 48 and 96 kHz. */
		constexpr auto phase = 241uz;
	}

	TEST(Eq, ParametricEqMeetsTheSetGainAtTheCentres) {
		for (const auto rate : rates) {
			for (ref<const Curve> curve : curves) {
				const auto response = impulseResponse(octaveBellValues(curve.gains), rate);

				auto worst = 0.;
				for (auto i = 0uz; i < octaves; ++i) {
					SCOPED_TRACE(std::format("{} rate {} band {}", curve.name, rate, i));
					const auto measured = gainDb(response, rate, 31.25 * static_cast<f64>(1u << i));
					EXPECT_NEAR(measured, curve.gains[i], .1);
					worst = std::max(worst, std::abs(measured - curve.gains[i]));
				}
				std::cout << "parametricEq centres, " << curve.name << ", " << rate << " Hz: " << worst << " dB\n";
			}
		}
	}

	TEST(Eq, ParametricEqMeetsTheSetGainAtTheCentresBelowHalfTheRate) {
		constexpr auto rate = 16000u;
		ref<const Curve> curve = curves[1];
		const auto response = impulseResponse(octaveBellValues(curve.gains), rate);

		// The 16 kHz bell lies above half the rate, the 8 kHz bell plays at .49 of the rate
		for (auto i = 0uz; i + 1uz < octaves; ++i) {
			const auto centre = std::min(31.25 * static_cast<f64>(1u << i), .49 * rate);
			EXPECT_NEAR(gainDb(response, rate, centre), curve.gains[i], .1) << "band " << i;
		}
	}

	TEST(Eq, ParametricEqBandsAboveHalfTheRate) {
		constexpr auto rate = 16000u;
		auto values = eqDefaults();
		for (const auto type : { BandType::eHighShelf, BandType::eNotch }) {
			SCOPED_TRACE(std::to_underlying(type));
			setBand(values, 0uz, { type, 16000.F, 12.F, .7F });
			const auto response = impulseResponse(values, rate);

			EXPECT_NEAR(gainDb(response, rate, 1000.), 0., 1e-3);
			EXPECT_NEAR(gainDb(response, rate, 7000.), 0., 1e-3);
		}

		setBand(values, 0uz, { BandType::eLowShelf, 16000.F, 12.F, .7F });
		EXPECT_NEAR(gainDb(impulseResponse(values, rate), rate, 31.25), 12., .1);
	}

	// Beyond Node.ChannelsAreIndependentAndInputIsUntouched: eight channels, the largest block, an update applied through the executor
	TEST(Eq, ParametricEqPlaysEveryChannelLikeMono) {
		constexpr auto size = 4096uz;
		constexpr auto channels = 8uz;
		constexpr auto blocks = 4uz;

		const auto format = BlockFormat { .sampleRate = 48000u, .blockSize = size, .channels = channels };
		auto mono = format;
		mono.channels = 1u;
		const auto values = octaveBellValues(curves[1].gains);
		const auto unchanged = [&values](std::size_t) { return &values; };

		const auto input = noise(channels * blocks * size);
		const auto output = renderEq(format, input, unchanged);

		for (auto channel = 0uz; channel < channels; ++channel) {
			auto in = std::vector<f32> {};
			auto out = std::vector<f32> {};
			for (auto at = channel * size; at < input.size(); at += channels * size) {
				in.append_range(std::span { input }.subspan(at, size));
				out.append_range(std::span { output }.subspan(at, size));
			}
			EXPECT_EQ(out, renderEq(mono, in, unchanged)) << "channel " << channel;
		}
	}

	TEST(Eq, ParametricEqFollowsItsBandsBetweenCentres) {
		for (const auto rate : rates) {
			const auto bound = rate == 96000u ? .2 : .85;
			for (ref<const Curve> curve : curves) {
				const auto response = impulseResponse(octaveBellValues(curve.gains), rate);
				auto bands = octaveBells(curve.gains);
				solveBells(bands, rate);

				auto worst = 0.;
				for (auto i = 0uz; i < gridSize; ++i) {
					const auto frequency = gridFrequency(i);
					worst = std::max(worst, std::abs(gainDb(response, rate, frequency) - analogSumDb(bands, frequency)));
				}
				std::cout << "parametricEq between centres, " << curve.name << ", " << rate << " Hz: " << worst << " dB\n";
				EXPECT_LT(worst, bound) << curve.name << " rate " << rate;
			}
		}
	}

	TEST(Eq, ShelvesAndNotchesAddToTheBells) {
		constexpr auto shelf = Setting { BandType::eLowShelf, 100.F, 6.F, 1.414F };

		auto values = eqDefaults();
		setBand(values, 0uz, shelf);
		setBand(values, 1uz, { BandType::eBell, 50.F, 3.F, 1.414F });
		setBand(values, 2uz, { BandType::eBell, 4000.F, -6.F, 1.414F });
		setBand(values, 3uz, { BandType::eNotch, 1000.F, 0.F, 4.F });
		auto alone = eqDefaults();
		setBand(alone, 0uz, shelf);

		for (const auto rate : rates) {
			SCOPED_TRACE(rate);
			const auto response = impulseResponse(values, rate);
			const auto shelfOnly = gainDb(impulseResponse(alone, rate), rate, 50.);

			EXPECT_NEAR(gainDb(response, rate, 50.), 3. + shelfOnly, .1);
			EXPECT_LT(gainDb(response, rate, 1000.), -60.);
		}
	}

	/** Every bound sits just above the measured value. */
	TEST(Eq, SpectralEqErrorPerSize) {
		struct Bound {
			f64 centres;
			f64 midpoints;
		};

		// Rows are the sizes 1024 to 8192 at 48 kHz, columns the curves. 96 kHz measures as 48 kHz.
		constexpr Bound bounds44k[4][3] {
			{ { 2.2, 1.7 }, { 19., 6.5 }, { 6.3, 11. } },
			{ { 1.05, .38 }, { 15.5, 6. }, { 3.9, .6 } },
			{ { .69, .24 }, { 4.1, 4.2 }, { 1.08, .115 } },
			{ { .38, .135 }, { 2., 1.8 }, { .62, .019 } }
		};
		constexpr Bound bounds48k[4][3] {
			{ { 2.45, 1.7 }, { 18., 5.9 }, { 10.3, 12.7 } },
			{ { 1.1, .53 }, { 17., 6.8 }, { 3.9, 1.42 } },
			{ { .78, .187 }, { 5.4, 3.85 }, { 1.05, .205 } },
			{ { .42, .147 }, { 2.15, 2.05 }, { .67, .017 } }
		};

		for (const auto rate : rates) {
			for (const auto base : { 1024u, 2048u, 4096u, 8192u }) {
				const auto format = BlockFormat { rate, defaultBlockSize(rate), 1u, scaledStftSize(base, rate) };
				for (ref<const Curve> curve : curves) {
					auto input = std::vector<f32>(std::size_t { 3u } * format.stftSize);
					input[0] = impulse;
					const auto values = std::vector<f32> { curve.gains.begin(), curve.gains.end() };
					const auto response = renderEq(format, input, [&values](std::size_t) { return &values; }, eSpectralEq);

					auto centres = 0.;
					auto midpoints = 0.;
					for (auto i = 0uz; i < octaves; ++i) {
						const auto centre = 31.25 * static_cast<f64>(1u << i);
						centres = std::max(centres, std::abs(gainDb(response, rate, centre) - curve.gains[i]));
						if (i + 1uz < octaves) {
							const auto target = .5 * (curve.gains[i] + curve.gains[i + 1uz]);
							midpoints = std::max(midpoints, std::abs(gainDb(response, rate, centre * std::numbers::sqrt2) - target));
						}
					}
					std::cout << "spectralEq error, " << curve.name << ", " << rate << " Hz, size " << format.stftSize << ": centres "
						<< centres << " dB, midpoints " << midpoints << " dB\n";

					const auto& bounds = rate == 44100u ? bounds44k : bounds48k;
					ref<const Bound> bound = bounds[std::countr_zero(base / 1024u)][&curve - std::data(curves)];
					EXPECT_LT(centres, bound.centres) << curve.name << " rate " << rate << " size " << format.stftSize;
					EXPECT_LT(midpoints, bound.midpoints) << curve.name << " rate " << rate << " size " << format.stftSize;
					if (base >= 4096u && curve.name != "alternating") {
						EXPECT_LT(centres, 1.2) << curve.name << " rate " << rate;
					}
				}
			}
		}
	}

	TEST(Eq, ParametricEqIsTransparentWhenOff) {
		for (const auto rate : rates) {
			SCOPED_TRACE(rate);
			// The recursion of a flat band would round samples this small away
			auto input = noise(oneSecond(rate));
			for (auto i = 3uz; i < input.size(); i += 4uz) {
				input[i] = 1e-20F;
			}
			auto node = NodeRun { eParametricEq, rate };
			node.finalize(eqDefaults());

			EXPECT_EQ(node.run(input), input);
		}
	}

	TEST(Eq, ParametricEqChangesWithoutAClick) {
		auto gains = std::array<f32, octaves> {};
		gains.fill(-24.F);
		const auto cut = octaveBellValues(gains);
		gains.fill(24.F);
		const auto boost = octaveBellValues(gains);

		for (const auto rate : rates) {
			for (const auto frequency : { 62.5, 250. }) {
				SCOPED_TRACE(std::format("rate {} tone {}", rate, frequency));
				// A 48 dB level change within one block spreads much energy by itself
				expectNoClick(rate, frequency, cut, boost, -55.);
			}
		}
	}

	TEST(Eq, ParametricEqBandCanBeSwitched) {
		constexpr auto rate = 48000u;
		constexpr Setting settings[] {
			{ BandType::eBell, 62.5F, 24.F, 1.414F },
			{ BandType::eNotch, 62.5F, 0.F, 1.414F },
			{ BandType::eBell, 1000.F, 24.F, 4.F },
			{ BandType::eHighShelf, 4000.F, 24.F, .707F }
		};

		for (ref<const Setting> setting : settings) {
			auto on = eqDefaults();
			setBand(on, 0uz, setting);
			auto off = on;
			off[0] = 0.F;

			for (const auto frequency : { 62.5, 250. }) {
				SCOPED_TRACE(std::format("type {} f0 {} tone {}", std::to_underlying(setting.type), setting.frequency, frequency));
				const auto output = expectNoClick(rate, frequency, on, off, -60.);

				// The end of the second phase, long after the band has died away
				const auto size = std::size_t { defaultBlockSize(rate) };
				const auto input = sine(output.size(), frequency, rate, .25F);
				const auto from = (2uz * phase - 40uz) * size;
				EXPECT_EQ(
					std::vector(output.begin() + from, output.begin() + 2uz * phase * size),
					std::vector(input.begin() + from, input.begin() + 2uz * phase * size)
				);
			}
		}
	}

	TEST(Eq, ParametricEqRecoversFromOverload) {
		auto values = eqDefaults();
		setBand(values, 0uz, { BandType::eBell, 1000.F, 12.F, .7071F });

		for (const auto rate : rates) {
			SCOPED_TRACE(rate);
			auto input = sine(oneSecond(rate), 1000., rate, .25F);
			auto node = NodeRun { eParametricEq, rate };
			node.finalize(values);
			const auto clean = node.run(input);
			const auto other = input;

			// The middle of a later block, so that both channels have a history
			const auto size = std::size_t { defaultBlockSize(rate) };
			input[input.size() / size / 4uz * size + size / 2uz] = std::numeric_limits<f32>::quiet_NaN();
			auto hit = NodeRun { eParametricEq, rate };
			hit.finalize(values);
			const auto recovered = hit.run(input);

			EXPECT_TRUE(allFinite(recovered));
			EXPECT_NEAR(levelDb(recovered, rate / 2u), levelDb(clean, rate / 2u), .01);

			// The second channel does not notice the NaN in the first
			auto pair = NodeRun { eParametricEq, rate, 2u };
			pair.finalize(values);
			EXPECT_EQ(pair.run(planarStereo(input, other, size)), planarStereo(recovered, clean, size));

			auto square = NodeRun { eParametricEq, rate };
			square.finalize(values);
			EXPECT_TRUE(allFinite(square.run(hugeSquare(oneSecond(rate), rate / 1000u))));
		}
	}

	TEST(Eq, ConvolutionEqErrorAtTheCentres) {
		for (const auto rate : rates) {
			for (ref<const Curve> curve : curves) {
				const auto response = impulseResponse({ curve.gains.begin(), curve.gains.end() }, rate, eConvolutionEq);

				auto worst = 0.;
				for (auto i = 0uz; i < octaves; ++i) {
					SCOPED_TRACE(std::format("{} rate {} band {}", curve.name, rate, i));
					const auto measured = gainDb(response, rate, 31.25 * static_cast<f64>(1u << i));
					// The owner's bound, then the one for 16384 taps
					EXPECT_NEAR(measured, curve.gains[i], 1.);
					EXPECT_NEAR(measured, curve.gains[i], .3);
					worst = std::max(worst, std::abs(measured - curve.gains[i]));
				}
				std::cout << "convolutionEq centres, " << curve.name << ", " << rate << " Hz: " << worst << " dB\n";

				auto worstBetween = 0.;
				for (auto i = 0uz; i + 1uz < octaves; ++i) {
					SCOPED_TRACE(std::format("{} rate {} above band {}", curve.name, rate, i));
					const auto frequency = 31.25 * std::pow(2., static_cast<f64>(i) + .5);
					const auto expected = octaveBandCurve(curve.gains, static_cast<f32>(frequency));
					const auto measured = gainDb(response, rate, frequency);
					EXPECT_NEAR(measured, expected, .15);
					worstBetween = std::max(worstBetween, std::abs(measured - expected));
				}
				std::cout << "convolutionEq midpoints, " << curve.name << ", " << rate << " Hz: " << worstBetween << " dB\n";
			}
		}
	}

	TEST(Eq, ConvolutionEqAddsNoDelay) {
		const auto flat = std::vector<f32>(octaves, 0.F);
		for (const auto size : { 256u, 512u, 768u }) {
			SCOPED_TRACE(size);
			const auto input = noise(std::size_t { size } * 8uz);
			auto node = NodeRun { eConvolutionEq, 48000u, 1u, size };
			node.finalize(flat);

			const auto output = node.run(input);
			for (auto i = 0uz; i < input.size(); ++i) {
				ASSERT_NEAR(output[i], input[i], 1e-4F) << i;
			}
		}
	}

	TEST(Eq, ConvolutionEqMatchesDirectConvolution) {
		constexpr auto rate = 48000u;
		constexpr auto taps = std::size_t { convolutionTaps(rate) };
		// Every `stride`-th sample of the output is compared, coprime to the partitions so that every position in one is met
		constexpr auto stride = 17uz;
		const auto values = std::vector<f32>(curves[1].gains.begin(), curves[1].gains.end());

		auto impulses = std::vector<f32>(taps);
		impulses[0] = 1.F;
		auto single = NodeRun { eConvolutionEq, rate };
		single.finalize(values);
		const auto response = single.run(impulses);

		for (const auto blockSize : { defaultBlockSize(rate), 768u }) {
			SCOPED_TRACE(blockSize);
			const auto size = std::size_t { blockSize };

			// Noise twice as long as the filter, so that the ring wraps, then the tail; a different signal per channel
			const auto length = (2uz * taps / size + 1uz) * size;
			const auto total = length + (taps / size + 1uz) * size;
			auto left = noise(length);
			auto right = std::vector<f32>(left.rbegin(), left.rend());
			left.resize(total);
			right.resize(total);

			auto node = NodeRun { eConvolutionEq, rate, 2u, blockSize };
			node.finalize(values);
			const auto output = node.run(planarStereo(left, right, size));

			auto worst = 0.;
			const std::span<const f32> channels[] { left, right };
			for (auto channel = 0uz; channel < 2uz; ++channel) {
				for (auto n = 0uz; n < total; n += stride) {
					auto sum = 0.;
					for (auto i = n < taps ? 0uz : n - taps + 1uz; i < length && i <= n; ++i) {
						sum += static_cast<f64>(channels[channel][i]) * response[n - i];
					}
					const auto actual = output[n / size * 2uz * size + channel * size + n % size];
					worst = std::max(worst, std::abs(actual - sum));
				}
			}
			std::cout << "convolutionEq difference to the direct sum, block " << blockSize << ": " << worst << "\n";
			EXPECT_LT(worst, 1e-4);
		}
	}

	TEST(Eq, ConvolutionEqRunsInPlace) {
		constexpr auto size = 768uz;
		const auto first = std::vector<f32>(curves[0].gains.begin(), curves[0].gains.end());
		const auto second = std::vector<f32>(curves[1].gains.begin(), curves[1].gains.end());

		auto apart = NodeRun { eConvolutionEq, 48000u, 2u, size };
		auto inPlace = NodeRun { eConvolutionEq, 48000u, 2u, size };
		const auto input = noise(2uz * size * 8uz);
		for (auto offset = 0uz; offset < input.size(); offset += 2uz * size) {
			if (offset == 0uz || offset == input.size() / 2uz) {
				apart.finalize(offset == 0uz ? first : second);
				inPlace.finalize(offset == 0uz ? first : second);
			}

			auto expected = std::vector<f32>(2uz * size);
			auto buffer = std::vector<f32>(input.begin() + offset, input.begin() + offset + 2uz * size);
			apart.process(input.data() + offset, expected.data());
			inPlace.process(buffer.data(), buffer.data());
			ASSERT_EQ(buffer, expected) << offset;
		}
	}

	TEST(Eq, ConvolutionEqChangesWithoutAClick) {
		const auto low = std::vector<f32>(octaves, -24.F);
		const auto high = std::vector<f32>(octaves, 24.F);
		const auto check = [&](const u32 rate_, const f64 frequency_, const u32 blockSize_) {
			SCOPED_TRACE(std::format("rate {} tone {} block {}", rate_, frequency_, blockSize_));
			const auto output = expectNoClick(rate_, frequency_, low, high, -70., eConvolutionEq, {}, blockSize_);

			const auto size = output.size() / (3uz * phase);
			const auto input = sine(output.size(), frequency_, rate_, .25F);
			const auto gainOf = [&](const std::size_t from_, const std::size_t to_) {
				return levelDb(std::span { output }.first(to_), from_) - levelDb(std::span { input }.first(to_), from_);
			};
			EXPECT_NEAR(gainOf(phase / 2uz * size, phase * size), -24., .3);
			EXPECT_NEAR(gainOf((phase + 1uz) * size + convolutionTaps(rate_), 2uz * phase * size), 24., .3);
		};

		for (const auto rate : rates) {
			for (const auto frequency : { 62.5, 250. }) {
				check(rate, frequency, defaultBlockSize(rate));
			}
		}
		for (const auto frequency : { 62.5, 250. }) {
			check(44100u, frequency, 768u);
		}
	}

	TEST(Eq, ConvolutionEqEditsInARow) {
		const auto flat = std::vector<f32>(octaves, 0.F);
		auto edits = std::array<std::vector<f32>, 10> {};
		for (auto i = 0uz; i < edits.size(); ++i) {
			edits[i] = std::vector<f32>(octaves, -24.F + 48.F * static_cast<f32>(i) / 9.F);
		}

		for (const auto rate : rates) {
			for (const auto frequency : { 62.5, 250. }) {
				SCOPED_TRACE(std::format("rate {} tone {}", rate, frequency));
				const auto output = expectNoClick(
					rate,
					frequency,
					flat,
					edits.back(),
					-70.,
					eConvolutionEq,
					[&](const std::size_t block_) {
						return block_ < phase ? &flat : &edits[std::min(block_ - phase, edits.size() - 1uz)];
					}
				);

				const auto size = std::size_t { defaultBlockSize(rate) };
				const auto format = BlockFormat { .sampleRate = rate, .blockSize = defaultBlockSize(rate), .channels = 1u };
				const auto input = sine(output.size(), frequency, rate, .25F);
				const auto fresh = renderEq(format, input, [&](std::size_t) { return &edits.back(); }, eConvolutionEq);
				for (auto i = (phase + edits.size()) * size + convolutionTaps(rate); i < output.size(); ++i) {
					ASSERT_NEAR(output[i], fresh[i], 1e-4F) << i;
				}
			}
		}
	}

	TEST(Eq, ConvolutionEqRecoversFromOverload) {
		const auto values = std::vector<f32>(curves[1].gains.begin(), curves[1].gains.end());
		for (const auto rate : rates) {
			SCOPED_TRACE(rate);
			auto input = sine(2uz * oneSecond(rate), 1000., rate, .25F);
			auto node = NodeRun { eConvolutionEq, rate };
			node.finalize(values);
			const auto clean = node.run(input);
			const auto other = input;

			const auto size = std::size_t { defaultBlockSize(rate) };
			const auto huge = hugeSquare(size, rate / 1000u);
			std::fill_n(input.begin() + 8uz * size, size, std::numeric_limits<f32>::quiet_NaN());
			std::ranges::copy(huge, input.begin() + 12uz * size);

			auto hit = NodeRun { eConvolutionEq, rate };
			hit.finalize(values);
			const auto recovered = hit.run(input);

			EXPECT_TRUE(allFinite(recovered));
			const auto from = 13uz * size + convolutionTaps(rate);
			EXPECT_NEAR(levelDb(recovered, from), levelDb(clean, from), .01);

			auto pair = NodeRun { eConvolutionEq, rate, 2u };
			pair.finalize(values);
			EXPECT_EQ(pair.run(planarStereo(input, other, size)), planarStereo(recovered, clean, size));

			// Just below the limit for overload, at the largest gain
			const auto loudest = std::vector<f32>(octaves, 24.F);
			auto reference = NodeRun { eConvolutionEq, rate };
			reference.finalize(loudest);
			const auto boosted = reference.run(other);

			auto near = other;
			for (auto i = 0uz; i < size; ++i) {
				near[8uz * size + i] = huge[i] > 0.F ? 9e29F : -9e29F;
			}

			auto edge = NodeRun { eConvolutionEq, rate };
			edge.finalize(loudest);
			const auto passed = edge.run(near);

			EXPECT_TRUE(allFinite(passed));
			EXPECT_GT(std::abs(passed[8uz * size + size / 2uz]), 1e28F);
			const auto after = 9uz * size + convolutionTaps(rate);
			EXPECT_NEAR(levelDb(passed, after), levelDb(boosted, after), .01);
		}
	}

	/**/

	namespace {
		std::vector<f32> eqDefaults() {
			auto result = std::vector<f32> {};
			TransformTo(
				nodeInfo(eParametricEq).parameters,
				std::back_inserter(result),
				[](ref<const ParameterInfo> parameter_) { return parameter_.initial; }
			);
			return result;
		}

		void setBand(ref<std::vector<f32>> values_, const std::size_t band_, ref<const Setting> setting_) {
			values_[band_ * 4uz] = static_cast<f32>(std::to_underlying(setting_.type));
			values_[band_ * 4uz + 1uz] = setting_.frequency;
			values_[band_ * 4uz + 2uz] = setting_.gain;
			values_[band_ * 4uz + 3uz] = setting_.q;
		}

		std::vector<f32> impulseResponse(ref<const std::vector<f32>> values_, const u32 sampleRate_, const NodeKind kind_) {
			auto input = std::vector<f32>(2uz * oneSecond(sampleRate_));
			input[0] = impulse;

			auto node = NodeRun { kind_, sampleRate_ };
			node.finalize(values_);
			return node.run(input);
		}

		f64 gainDb(std::span<const f32> response_, const u32 sampleRate_, const f64 frequency_) {
			// Goertzel's recurrence gives the magnitude of one bin of the Fourier sum
			const auto factor = 2. * std::cos(2. * std::numbers::pi * frequency_ / sampleRate_);
			auto first = 0.;
			auto second = 0.;
			for (const auto sample : response_) {
				const auto next = sample + factor * first - second;
				second = first;
				first = next;
			}
			const auto power = first * first + second * second - factor * first * second;
			return 10. * std::log10(power / (static_cast<f64>(impulse) * impulse));
		}

		std::vector<f32> renderEq(
			ref<const BlockFormat> format_,
			std::span<const f32> input_,
			ref<const std::function<ptr<const std::vector<f32>>(std::size_t)>> valuesAt_,
			const NodeKind kind_
		) {
			auto pool = memory::PagePool { memory::Tag::eAudio };
			auto graph = Graph {};
			const auto source = graph.add(eInput);
			const auto eq = graph.add(kind_);
			graph.connect(source, eq);
			graph.connect(eq, graph.add(eOutput));

			auto compiled = compile(pool, graph);
			const auto finalized = finalize(pool, make_sptr<const CompiledGraph>(std::move(compiled.value())), format_);
			auto voice = VoiceState { pool, finalized };

			const auto stride = static_cast<std::size_t>(format_.channels) * format_.blockSize;
			auto output = std::vector<f32>(input_.size());
			auto current = ptr<const std::vector<f32>> { nullptr };
			for (auto block = 0uz; block * stride < input_.size(); ++block) {
				if (const auto next = valuesAt_(block); next != current) {
					current = next;
					apply(finalized, voice, prepare(finalized, eq, *current));
				}
				render(finalized, voice, input_.subspan(block * stride, stride), std::span { output }.subspan(block * stride, stride));
			}
			return output;
		}

		Energy windowEnergy(std::span<const f32> signal_, const u32 sampleRate_) {
			constexpr auto size = 1024uz;
			const auto fft = RealFft { static_cast<u32>(size) };
			const auto firstHigh = (2000uz * size + sampleRate_ - 1uz) / sampleRate_;

			auto frame = std::vector<f32>(size);
			auto bins = std::vector<std::complex<f32>>(size / 2uz + 1uz);
			auto result = Energy { 0., 0. };
			for (auto at = 0uz; at + size <= signal_.size(); at += size / 4uz) {
				for (auto i = 0uz; i < size; ++i) {
					const auto window = .5 - .5 * std::cos(2. * std::numbers::pi * static_cast<f64>(i) / static_cast<f64>(size));
					frame[i] = static_cast<f32>(signal_[at + i] * window);
				}
				fft.forward(frame, bins);

				auto high = 0.;
				auto total = 0.;
				for (auto bin = 0uz; bin < bins.size(); ++bin) {
					const auto power = static_cast<f64>(std::norm(bins[bin]));
					total += power;
					if (bin >= firstHigh) {
						high += power;
					}
				}
				result.high = std::max(result.high, high);
				result.total = std::max(result.total, total);
			}
			return result;
		}

		std::vector<f32> expectNoClick(
			const u32 sampleRate_,
			const f64 frequency_,
			ref<const std::vector<f32>> first_,
			ref<const std::vector<f32>> second_,
			const f64 highBoundDb_,
			const NodeKind kind_,
			ref<const std::function<ptr<const std::vector<f32>>(std::size_t)>> valuesAt_,
			const u32 blockSize_
		) {
			const auto blockSize = blockSize_ == 0u ? defaultBlockSize(sampleRate_) : blockSize_;
			const auto size = std::size_t { blockSize };
			const auto format = BlockFormat { .sampleRate = sampleRate_, .blockSize = blockSize, .channels = 1u };
			const auto input = sine(3uz * phase * size, frequency_, sampleRate_, .25F);
			// Start up is left out of every measurement
			const auto settle = (phase / 2uz) * size;

			auto step = 0.F;
			auto total = 0.;
			for (const auto values : { &first_, &second_ }) {
				const auto tone = std::span { input }.first(phase * size);
				const auto steady = renderEq(format, tone, [values](std::size_t) { return values; }, kind_);
				const auto settled = std::span { steady }.subspan(settle);
				step = std::max(step, largestStep(settled));
				total = std::max(total, windowEnergy(settled, sampleRate_).total);
			}

			const auto switching = std::function<ptr<const std::vector<f32>>(std::size_t)> {
				[&first_, &second_](const std::size_t block_) { return block_ >= phase && block_ < 2uz * phase ? &second_ : &first_; }
			};
			auto output = renderEq(format, input, valuesAt_ ? valuesAt_ : switching, kind_);
			const auto switched = std::span { output }.subspan(settle);
			const auto measured = largestStep(switched) / step;
			const auto highDb = 10. * std::log10(windowEnergy(switched, sampleRate_).high / total);
			std::cout << nodeInfo(kind_).name << " switch, " << sampleRate_ << " Hz, tone " << frequency_ << " Hz: step " << measured
				<< ", above 2 kHz " << highDb << " dB\n";

			EXPECT_LT(measured, 1.1F);
			EXPECT_LT(highDb, highBoundDb_);
			return output;
		}
	}
}
