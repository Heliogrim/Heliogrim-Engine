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
		constexpr f64 gains[] { -24., -12., -6., 6., 12., 24. };
		constexpr BandType shelves[] { BandType::eLowShelf, BandType::eHighShelf };
		constexpr auto octaves = 10uz;
		constexpr auto gridSize = 200uz;
		constexpr std::array<f64, octaves> curves[] {
			{ 12., 8., 4., 0., -4., -4., 0., 4., 8., 12. },// smile
			{ 12., -12., 12., -12., 12., -12., 12., -12., 12., -12. },// alternating
			{ -24., -24., -24., -24., 24., 24., 24., 24., 24., 24. }// step
		};

		/** Evenly spaced in log frequency from 20 Hz to 20 kHz. */
		[[nodiscard]] f64 gridFrequency(const std::size_t index_);

		/** Response of the analog prototype of the band. */
		[[nodiscard]] f64 analogDb(ref<const Band> band_, const f64 frequency_);

		/** Largest distance of the design to the analog curve on the grid, without the points below -40 dB of a notch. */
		[[nodiscard]] f64 largestError(ref<const Band> band_, const u32 sampleRate_);

		void expectBelow(ref<const Band> band_, const u32 sampleRate_, const f64 bound_);

		/** Ten octave bells from 31.25 Hz. */
		[[nodiscard]] std::array<Band, octaves> octaveBells(ref<const std::array<f64, octaves>> gains_);
		/** Decay per sample of the slowest pole of z^2 + a1 z + a2. */
		[[nodiscard]] f64 digitalDecay(const f64 a1_, const f64 a2_);

		/** Decay of the slowest pole of the analog band, per radian of its frequency. */
		[[nodiscard]] f64 analogDecay(ref<const Band> band_);

		[[nodiscard]] f64 summedDb(std::span<const Band> bands_, const u32 sampleRate_, const f64 frequency_);
	}

	TEST(Biquad, BandsFollowTheAnalogCurve) {
		for (const auto rate : rates) {
			const auto is96k = rate == 96000u;
			for (const auto type : { BandType::eBell, BandType::eLowShelf, BandType::eHighShelf, BandType::eNotch }) {
				const auto isNotch = type == BandType::eNotch;
				const auto isShelf = type == BandType::eLowShelf || type == BandType::eHighShelf;
				const auto low = isNotch ? 1. : (is96k ? .25 : .4);
				const auto high = isNotch ? (is96k ? .6 : 2.1) : (is96k ? .25 : .8);
				for (const auto q : { .3, .707, isShelf ? 1. : 1.414, isShelf ? 1. : 4. }) {
					for (const auto gain : gains) {
						for (const auto f0 : { 31.25, 250., 1000., 5000. }) {
							expectBelow({ type, f0, gain, q }, rate, low);
						}
						for (const auto f0 : { 8000., 12000., 16000. }) {
							expectBelow({ type, f0, gain, q }, rate, high);
						}
						// A notch this high is only held by the bound in the doc comment
						expectBelow({ type, 20000., gain, q }, rate, isNotch ? 3. : (is96k ? .3 : 1.));
					}
				}
			}
		}
	}

	TEST(Biquad, WideAndNarrowBellsFollowTheAnalogCurve) {
		for (const auto rate : rates) {
			for (const auto q : { .1, 10., 20. }) {
				for (const auto gain : gains) {
					for (const auto f0 : { 31.25, 250., 1000., 5000., 8000., 12000., 16000., 20000. }) {
						expectBelow({ BandType::eBell, f0, gain, q }, rate, 1.);
					}
				}
			}
		}
	}

	TEST(Biquad, ResonantShelvesFollowTheAnalogCurve) {
		for (const auto rate : rates) {
			const auto is96k = rate == 96000u;
			for (const auto type : shelves) {
				for (const auto gain : gains) {
					for (const auto f0 : { 31.25, 250., 1000., 2000., 3000., 5000., 8000., 12000., 16000. }) {
						const auto high = f0 > 3000.;
						const auto resonant = is96k ? .45 : (high ? 2.6 : .35);
						expectBelow({ type, f0, gain, 1.414 }, rate, .45);
						expectBelow({ type, f0, gain, 2. }, rate, .45);
						expectBelow({ type, f0, gain, 4. }, rate, is96k ? .45 : (high ? 1. : .25));
						expectBelow({ type, f0, gain, 10. }, rate, resonant);
						expectBelow({ type, f0, gain, 20. }, rate, resonant);
					}
				}
			}
		}
	}

	TEST(Biquad, NarrowShelvesDoNotRing) {
		struct Case {
			u32 rate;
			Band band;
		};

		const Case narrow[] {
			{ 44100u, { BandType::eLowShelf, 12085., 18.1, 14.1 } },
			{ 44100u, { BandType::eHighShelf, 14288., -12.2, 15.1 } },
			{ 44100u, { BandType::eHighShelf, 10936., -21.8, 17.7 } },
			{ 48000u, { BandType::eLowShelf, 12247., 21.3, 18.9 } },
			{ 48000u, { BandType::eLowShelf, 12142., -21.5, 19.9 } },
			{ 48000u, { BandType::eHighShelf, 13689., 18.2, 19.4 } }
		};
		for (ref<const Case> entry : narrow) {
			auto opposite = entry.band;
			opposite.gain = -opposite.gain;

			for (ref<const Band> band : { entry.band, opposite }) {
				SCOPED_TRACE(std::format("rate {} f0 {} gain {}", entry.rate, band.frequency, band.gain));
				auto inverse = band;
				inverse.gain = -inverse.gain;

				// The zeros of a shelf are the poles of the shelf with the opposite gain
				const auto [b0, b1, b2, a1, a2] = designBand(band, entry.rate);
				const auto w0 = 2. * std::numbers::pi * band.frequency / entry.rate;
				EXPECT_GE(digitalDecay(a1, a2), .999 * w0 * analogDecay(band) / 8.);
				EXPECT_GE(digitalDecay(b1 / b0, b2 / b0), .999 * w0 * analogDecay(inverse) / 8.);
				expectBelow(band, entry.rate, 2.1);
			}
		}

		expectBelow({ BandType::eLowShelf, 9386., -24., 19.96 }, 44100u, 3.2);
		expectBelow({ BandType::eHighShelf, 9128., 24., 19.2 }, 44100u, 3.2);
	}

	TEST(Biquad, ShelfHasItsGainAtDc) {
		for (const auto rate : rates) {
			for (const auto type : shelves) {
				for (const auto q : { .3, .707, 1.414, 4., 20. }) {
					for (const auto gain : gains) {
						for (const auto f0 : { 31.25, 250., 1000., 5000., 8000., 12000., 16000., 20000. }) {
							SCOPED_TRACE(std::format("rate {} f0 {} gain {} q {}", rate, f0, gain, q));
							const auto [b0, b1, b2, a1, a2] = designBand({ type, f0, gain, q }, rate);
							const auto dc = 20. * std::log10(std::abs((b0 + b1 + b2) / (1. + a1 + a2)));
							EXPECT_NEAR(dc, type == BandType::eLowShelf ? gain : 0., 1e-6);
						}
					}
				}
			}
		}
	}

	TEST(Biquad, BandHasItsGainAtTheCentre) {
		for (const auto rate : rates) {
			for (const auto q : { .3, .707, 1.414, 4. }) {
				for (const auto gain : gains) {
					for (const auto f0 : { 31.25, 250., 1000., 5000., 8000., 12000., 16000. }) {
						SCOPED_TRACE(std::format("rate {} f0 {} gain {} q {}", rate, f0, gain, q));
						const auto biquad = designBand({ BandType::eBell, f0, gain, q }, rate);
						EXPECT_NEAR(biquadResponseDb(biquad, f0, rate), gain, 1e-6);
					}
				}
			}
		}
	}

	TEST(Biquad, FlatBandsAreExactlyFlat) {
		for (const auto rate : rates) {
			for (const auto type : { BandType::eOff, BandType::eLowShelf, BandType::eBell, BandType::eHighShelf }) {
				for (const auto f0 : { 10., 31.25, 1000., 16000., 30000. }) {
					SCOPED_TRACE(std::format("rate {} type {} f0 {}", rate, std::to_underlying(type), f0));
					const auto [b0, b1, b2, a1, a2] = designBand({ type, f0, type == BandType::eOff ? 12. : 0., .707 }, rate);
					EXPECT_EQ(b0, 1.);
					EXPECT_EQ(b1, a1);
					EXPECT_EQ(b2, a2);
				}
			}

			// An off band keeps the poles of the 0 dB bell, so switching it on moves no pole far
			EXPECT_EQ(designBand({ BandType::eOff, 1000., 12., 2. }, rate), designBand({ BandType::eBell, 1000., 0., 2. }, rate));
		}
	}

	TEST(Biquad, FrequencyIsLimitedBelowHalfTheRate) {
		for (const auto rate : rates) {
			for (const auto type : { BandType::eLowShelf, BandType::eBell, BandType::eHighShelf, BandType::eNotch }) {
				SCOPED_TRACE(std::format("rate {} type {}", rate, std::to_underlying(type)));
				EXPECT_EQ(designBand({ type, .6 * rate, 12., 2. }, rate), designBand({ type, .49 * rate, 12., 2. }, rate));
			}
		}
	}

	TEST(Biquad, DesignIsFiniteAtTheLowestFrequency) {
		for (const auto type : { BandType::eOff, BandType::eLowShelf, BandType::eBell, BandType::eHighShelf, BandType::eNotch }) {
			for (const auto q : { .1, 20. }) {
				for (const auto gain : { -40., 40. }) {
					SCOPED_TRACE(std::format("type {} gain {} q {}", std::to_underlying(type), gain, q));
					const auto biquad = designBand({ type, .01, gain, q }, 48000u);
					EXPECT_TRUE(allFinite(biquad));
				}
			}
		}
	}

	TEST(BiquadDeathTest, SolverRejectsMoreThan16Bands) {
		auto bands = std::vector<Band>(17uz, Band { BandType::eBell, 1000., 6., 1.414 });
		EXPECT_DEATH(static_cast<void>(solveBells(bands, 48000u)), "");
	}

	TEST(Biquad, SolvedBellsMeetTheSetGain) {
		for (const auto rate : rates) {
			for (ref<const std::array<f64, octaves>> curve : curves) {
				auto bands = octaveBells(curve);
				const auto error = solveBells(bands, rate);

				EXPECT_LT(error, .01) << rate;
				for (auto i = 0uz; i < octaves; ++i) {
					SCOPED_TRACE(std::format("rate {} band {}", rate, i));
					EXPECT_NEAR(summedDb(bands, rate, bands[i].frequency), curve[i], .01);
				}
			}
		}
	}

	TEST(Biquad, SolvedBellsFollowTheAnalogCurveBetweenCentres) {
		for (const auto rate : rates) {
			const auto bound = rate == 96000u ? .2 : .85;
			for (ref<const std::array<f64, octaves>> curve : curves) {
				auto bands = octaveBells(curve);
				solveBells(bands, rate);

				auto worst = 0.;
				for (auto i = 0uz; i < gridSize; ++i) {
					const auto frequency = gridFrequency(i);
					auto analog = 0.;
					for (ref<const Band> band : bands) {
						analog += analogDb(band, frequency);
					}
					worst = std::max(worst, std::abs(summedDb(bands, rate, frequency) - analog));
				}
				EXPECT_LT(worst, bound) << "rate " << rate;
			}
		}
	}

	TEST(Biquad, SolverSkipsOtherTypes) {
		for (const auto rate : rates) {
			auto bells = std::array { Band { BandType::eBell, 500., 12., 1.414 }, Band { BandType::eBell, 1000., 12., 1.414 } };
			auto mixed = std::array {
				bells[0],
				Band { BandType::eLowShelf, 700., 9., .707 },
				Band { BandType::eNotch, 800., 5., 4. },
				Band { BandType::eOff, 900., -7., 1. },
				bells[1]
			};

			solveBells(bells, rate);
			solveBells(mixed, rate);

			EXPECT_NE(bells[0].gain, 12.);
			EXPECT_EQ(mixed[0].gain, bells[0].gain);
			EXPECT_EQ(mixed[1].gain, 9.);
			EXPECT_EQ(mixed[2].gain, 5.);
			EXPECT_EQ(mixed[3].gain, -7.);
			EXPECT_EQ(mixed[4].gain, bells[1].gain);
		}
	}

	TEST(Biquad, SolverStaysFiniteForOpposingBells) {
		auto same = std::vector<Band> { { BandType::eBell, 1000., 24., 1.414 }, { BandType::eBell, 1000., -24., 1.414 } };
		auto close = std::vector<Band> { { BandType::eBell, 1000., 24., 1.414 }, { BandType::eBell, 1010., -24., 1.414 } };
		auto stacked = std::vector<Band> {};
		for (auto i = 0u; i < 10u; ++i) {
			stacked.push_back({ BandType::eBell, 1000., i % 2u == 0u ? 24. : -24., 1.414 });
		}

		for (const auto rate : rates) {
			for (auto bands : { same, close, stacked }) {
				EXPECT_TRUE(std::isfinite(solveBells(bands, rate)));
				for (ref<const Band> band : bands) {
					EXPECT_TRUE(std::isfinite(band.gain));
					EXPECT_LE(std::abs(band.gain), 40.);
				}
			}
		}
	}

	TEST(Biquad, SolverKeepsTheGainsWithTheSmallestError) {
		// No step improves on the set gains of these three, each one only makes the error larger
		for (const auto rate : rates) {
			auto bands = std::array {
				Band { BandType::eBell, 1000., 24., 1.414 },
				Band { BandType::eBell, 1200., -24., 1.414 },
				Band { BandType::eBell, 1440., 24., 1.414 }
			};

			solveBells(bands, rate);

			EXPECT_EQ(bands[0].gain, 24.) << rate;
			EXPECT_EQ(bands[1].gain, -24.) << rate;
			EXPECT_EQ(bands[2].gain, 24.) << rate;
		}
	}

	TEST(Biquad, SolverDoesNotReportInvalidInputAsSolved) {
		auto bands = std::array {
			Band { BandType::eBell, 500., std::numeric_limits<f64>::quiet_NaN(), 1.414 },
			Band { BandType::eBell, 1000., 6., 1.414 }
		};

		EXPECT_FALSE(std::isfinite(solveBells(bands, 48000u)));
	}

	TEST(Biquad, DesignIsStable) {
		auto engine = std::mt19937 { 0x5EEDu };
		auto frequency = std::uniform_real_distribution<f64> { 10., 20000. };
		auto gain = std::uniform_real_distribution<f64> { -40., 40. };
		auto q = std::uniform_real_distribution<f64> { .1, 20. };
		auto type = std::uniform_int_distribution<u32> { 0u, std::to_underlying(BandType::eNotch) };
		auto rate = std::uniform_int_distribution<u32> { 32000u, 192000u };

		for (auto i = 0u; i < 10000u; ++i) {
			const auto band = Band { static_cast<BandType>(type(engine)), frequency(engine), gain(engine), q(engine) };
			const auto sampleRate = rate(engine);
			const auto biquad = designBand(band, sampleRate);
			const auto [b0, b1, b2, a1, a2] = biquad;

			SCOPED_TRACE(std::format(
				"type {} f0 {} gain {} q {} rate {}",
				std::to_underlying(band.type),
				band.frequency,
				band.gain,
				band.q,
				sampleRate
			));
			ASSERT_TRUE(allFinite(biquad));
			ASSERT_LT(std::abs(a2), 1.);
			ASSERT_LT(std::abs(a1), 1. + a2);

			// A filter rings at most 8 times as long as the analog band, a notch near half the rate longer but for a few ms only
			const auto limited = std::min(band.frequency, .49 * sampleRate);
			const auto factor = band.type == BandType::eNotch && limited >= .45 * sampleRate ? 50. : 8.;
			const auto w0 = 2. * std::numbers::pi * limited / sampleRate;
			ASSERT_GE(digitalDecay(a1, a2), .999 * w0 * analogDecay(band) / factor);
		}
	}

	TEST(Biquad, SmallMovesChangeTheResponseLittle) {
		auto engine = std::mt19937 { 0x5EEDu };
		auto octave = std::uniform_real_distribution<f64> { 0., std::log2(1000.) };
		auto gain = std::uniform_real_distribution<f64> { -24., 24. };
		auto q = std::uniform_real_distribution<f64> { .1, 20. };
		auto type = std::uniform_int_distribution<u32> {
			std::to_underlying(BandType::eLowShelf),
			std::to_underlying(BandType::eHighShelf)
		};

		for (auto i = 0u; i < 300u; ++i) {
			const auto sampleRate = rates[i % std::size(rates)];
			const auto band = Band { static_cast<BandType>(type(engine)), 20. * std::exp2(octave(engine)), gain(engine), q(engine) };
			auto moved = band;
			moved.frequency *= 1.005;

			const auto before = designBand(band, sampleRate);
			const auto after = designBand(moved, sampleRate);
			const auto last = std::min(20000., .49 * sampleRate);

			auto digital = 0.;
			auto analog = 0.;
			for (auto k = 0u; k < 300u; ++k) {
				const auto frequency = 20. * std::pow(last / 20., k / 299.);
				digital = std::max(
					digital,
					std::abs(biquadResponseDb(after, frequency, sampleRate) - biquadResponseDb(before, frequency, sampleRate))
				);
				analog = std::max(analog, std::abs(analogDb(moved, frequency) - analogDb(band, frequency)));
			}

			EXPECT_LE(digital, analog + .3) << "rate " << sampleRate << " type " << static_cast<u32>(band.type) << " f0 " << band.frequency
				<< " gain " << band.gain << " q " << band.q;
		}
	}

	/**/

	namespace {
		f64 gridFrequency(const std::size_t index_) {
			return 20. * std::pow(1000., static_cast<f64>(index_) / (gridSize - 1uz));
		}

		f64 analogDb(ref<const Band> band_, const f64 frequency_) {
			const auto a = std::pow(10., band_.gain / 40.);
			const auto q = band_.q;
			const auto s = std::complex<f64> { 0., frequency_ / band_.frequency };
			const auto shelf = s * std::sqrt(a) / q;

			auto response = std::complex<f64> { 1., 0. };
			if (band_.type == BandType::eBell) {
				response = (s * s + s * a / q + 1.) / (s * s + s / (a * q) + 1.);
			} else if (band_.type == BandType::eLowShelf) {
				response = a * (s * s + shelf + a) / (a * s * s + shelf + 1.);
			} else if (band_.type == BandType::eHighShelf) {
				response = a * (a * s * s + shelf + 1.) / (s * s + shelf + a);
			} else if (band_.type == BandType::eNotch) {
				response = (s * s + 1.) / (s * s + s / q + 1.);
			}
			return 20. * std::log10(std::abs(response));
		}

		f64 largestError(ref<const Band> band_, const u32 sampleRate_) {
			const auto biquad = designBand(band_, sampleRate_);

			// The grid alone can step over the zeros and poles of a sharp shelf
			const auto isShelf = band_.type == BandType::eLowShelf || band_.type == BandType::eHighShelf;
			const auto spread = isShelf ? std::pow(10., band_.gain / 80.) : 1.;

			auto worst = 0.;
			for (auto i = 0uz; i < gridSize + 2uz; ++i) {
				const auto corner = i == gridSize ? band_.frequency * spread : band_.frequency / spread;
				const auto frequency = i < gridSize ? gridFrequency(i) : std::clamp(corner, 20., 20000.);
				const auto analog = analogDb(band_, frequency);
				if (band_.type == BandType::eNotch && analog < -40.) {
					continue;
				}

				worst = std::max(worst, std::abs(biquadResponseDb(biquad, frequency, sampleRate_) - analog));
			}
			return worst;
		}

		void expectBelow(ref<const Band> band_, const u32 sampleRate_, const f64 bound_) {
			EXPECT_LT(largestError(band_, sampleRate_), bound_)
				<< "rate " << sampleRate_ << " type " << static_cast<u32>(band_.type) << " f0 " << band_.frequency << " gain " << band_.gain
				<< " q " << band_.q;
		}

		f64 digitalDecay(const f64 a1_, const f64 a2_) {
			const auto discriminant = a1_ * a1_ - 4. * a2_;
			if (discriminant < 0.) {
				return -std::log(a2_) / 2.;
			}

			return -std::log((std::abs(a1_) + std::sqrt(discriminant)) / 2.);
		}

		f64 analogDecay(ref<const Band> band_) {
			const auto a = std::pow(10., (band_.type == BandType::eOff ? 0. : band_.gain) / 40.);
			const auto shelf = std::sqrt(a) / band_.q;

			// s^2, s and 1 of the denominator, as in `analogDb`
			auto d = std::array { 1., 1. / band_.q, 1. };
			if (band_.type == BandType::eBell || band_.type == BandType::eOff) {
				d = { 1., 1. / (a * band_.q), 1. };

			} else if (band_.type == BandType::eLowShelf) {
				d = { a, shelf, 1. };

			} else if (band_.type == BandType::eHighShelf) {
				d = { 1., shelf, a };
			}

			const auto b = d[1] / d[0] / 2.;
			const auto c = d[2] / d[0];
			return b * b < c ? b : c / (b + std::sqrt(b * b - c));
		}

		std::array<Band, octaves> octaveBells(ref<const std::array<f64, octaves>> gains_) {
			auto bands = std::array<Band, octaves> {};
			for (auto i = 0uz; i < octaves; ++i) {
				bands[i] = { BandType::eBell, 31.25 * static_cast<f64>(1u << i), gains_[i], 1.414 };
			}
			return bands;
		}

		f64 summedDb(std::span<const Band> bands_, const u32 sampleRate_, const f64 frequency_) {
			auto sum = 0.;
			for (ref<const Band> band : bands_) {
				sum += biquadResponseDb(designBand(band, sampleRate_), frequency_, sampleRate_);
			}
			return sum;
		}
	}
}
