module;
module Engine.Audio.Dsp;

import Engine.Asserts;
import Engine.Common;
import std;

using namespace hg::engine::audio::dsp;
using namespace hg;

namespace {
	constexpr auto maxBands = 16uz;

	/* Points the numerator is fitted at: a grid, the surroundings of its own zeros and the range up to half the rate */

	constexpr auto gridPoints = 64uz;
	constexpr std::array zeroOffsets { -2., -1., -.5, -.25, 0., .25, .5, 1., 2. };
	constexpr auto upperPoints = 16uz;
	/** Only the points below the upper range count for the error. */
	constexpr auto errorPoints = gridPoints + zeroOffsets.size();
	constexpr auto fitPoints = errorPoints + upperPoints;
	/** The upper range only keeps the numerator positive. */
	constexpr auto upperWeight = .3;
	constexpr auto fitRounds = 10u;
	/** Up to 8 times the analog decay costs no accuracy, a limit of 4 costs .5 dB near 20 kHz. */
	constexpr auto ringFactor = 8.;

	struct FitPoint {
		f64 phi;// sin^2(w / 2)
		f64 target;// Squared magnitude wanted of the numerator
		f64 value;
		f64 first;
		f64 second;
		f64 weight;
	};

	/** Coefficients of s^2, s and 1, with s in units of the band frequency. */
	using Polynomial = std::array<f64, 3>;

	/** Roots of a `Polynomial`, as decay per sample of a band with `w0` radians per sample. */
	struct AnalogRoots {
		f64 mean;// Negated mean of the two roots
		f64 discriminant;// Below 0 for a complex pair
		f64 slowest;
	};

	using Column = std::array<f64, maxBands>;
	using Matrix = std::array<Column, maxBands>;

	/** Above half the rate designs become unstable. */
	[[nodiscard]] f64 limitedFrequency(const f64 frequency_, const u32 sampleRate_) noexcept;

	[[nodiscard]] f64 magnitudeSquared(ref<const Polynomial> polynomial_, const f64 x_) noexcept;

	/** Squared magnitude of p0 + p1 z^-1 + p2 z^-2 at the frequency with sin^2(w / 2) = `phi_`. */
	[[nodiscard]] f64 digitalPower(const f64 p0_, const f64 p1_, const f64 p2_, const f64 phi_) noexcept;

	/** Numerator matched at DC, at `match_` times the band frequency and at half the rate. */
	[[nodiscard]] BiquadCoefficients matchNumerator(
		ref<const Polynomial> n_,
		ref<const Polynomial> d_,
		const f64 a1_,
		const f64 a2_,
		const f64 w0_,
		const f64 match_
	) noexcept;

	[[nodiscard]] AnalogRoots analogRoots(ref<const Polynomial> polynomial_, const f64 w0_) noexcept;

	/**
	 * Pulls the zeros of `biquad_` in until they decay at least `1 / ringFactor` as fast as `decay_`, then scales them back to the
	 * squared magnitude `held_` at `phi_`.
	 */
	void limitRinging(ref<BiquadCoefficients> biquad_, const f64 decay_, const f64 phi_, const f64 held_) noexcept;

	/**
	 * Replaces the numerator of `biquad_` by a least squares fit, which is exact at `hold_` times the band frequency, 0 or 1.
	 * Without a round that gives a numerator, only the ringing of the given one is limited.
	 */
	void fitNumerator(
		ref<BiquadCoefficients> biquad_,
		ref<const Polynomial> n_,
		ref<const Polynomial> d_,
		const f64 frequency_,
		const u32 sampleRate_,
		const f64 hold_
	) noexcept;

	/** Response of one band at each of the first `count_` frequencies. */
	[[nodiscard]] Column respond(ref<const Band> band_, const u32 sampleRate_, ref<const Column> frequencies_, const std::size_t count_) noexcept;

	/** Solves `matrix_ x = vector_` by Cholesky for a positive definite matrix of size `count_`. */
	[[nodiscard]] Column solveCholesky(Matrix matrix_, Column vector_, const std::size_t count_) noexcept;
}

BiquadCoefficients hg::engine::audio::dsp::designBand(ref<const Band> band_, const u32 sampleRate_) noexcept {
	const auto type = band_.type == BandType::eOff ? BandType::eBell : band_.type;
	const auto gain = band_.type == BandType::eOff ? 0. : band_.gain;
	const auto w0 = 2. * std::numbers::pi * limitedFrequency(band_.frequency, sampleRate_) / sampleRate_;

	const auto a = std::pow(10., gain / 40.);
	const auto q = band_.q;
	const auto shelf = std::sqrt(a) / q;

	auto n = Polynomial {};
	auto d = Polynomial {};
	auto inverse = false;
	if (type == BandType::eBell) {
		n = { 1., a / q, 1. };
		d = { 1., 1. / (a * q), 1. };
		inverse = gain < 0.;

	} else if (type == BandType::eLowShelf) {
		n = { a, a * shelf, a * a };
		d = { a, shelf, 1. };
		inverse = gain < 0.;

	} else if (type == BandType::eHighShelf) {
		n = { a * a, a * shelf, a };
		d = { 1., shelf, a };
		inverse = gain > 0.;

	} else if (type == BandType::eNotch) {
		n = { 1., 0., 1. };
		d = { 1., 1. / q, 1. };
		inverse = true;

	} else {
		std::unreachable();
	}

	// The design places the poles of the direction whose poles are lower and sharper
	if (inverse) {
		std::swap(n, d);
	}

	/* Poles of d, impulse invariant */

	const auto [b, discriminant, slowest] = analogRoots(d, w0);

	auto a1 = 0.;
	auto a2 = 0.;
	if (discriminant < 0.) {
		a1 = -2. * std::exp(-b) * std::cos(std::min(std::sqrt(-discriminant), std::numbers::pi));
		a2 = std::exp(-2. * b);

	} else {
		const auto first = std::exp(-slowest);
		const auto second = std::exp(-(b + std::sqrt(discriminant)));
		a1 = -(first + second);
		a2 = first * second;
	}

	if (gain == 0. && type != BandType::eNotch) {
		return { 1., a1, a2, a1, a2 };
	}

	/* Zeros */

	// A notch is matched on its lower flank, because its response at the centre is zero
	const auto k = 1. / (2. * q);
	const auto match = type == BandType::eNotch ? std::sqrt(1. + k * k) - k : 1.;
	auto biquad = matchNumerator(n, d, a1, a2, w0, match);

	// Bells are exact at the centre, shelves at DC
	if (type != BandType::eNotch) {
		const auto hold = type == BandType::eBell ? 1. : 0.;
		fitNumerator(biquad, n, d, limitedFrequency(band_.frequency, sampleRate_), sampleRate_, hold);
	}

	if (inverse) {
		const auto [b0, b1, b2, p1, p2] = biquad;
		biquad = { 1. / b0, p1 / b0, p2 / b0, b1 / b0, b2 / b0 };
	}

	return biquad;
}

f64 hg::engine::audio::dsp::biquadResponseDb(ref<const BiquadCoefficients> biquad_, const f64 frequency_, const u32 sampleRate_) noexcept {
	const auto [b0, b1, b2, a1, a2] = biquad_;
	const auto z = std::polar(1., -2. * std::numbers::pi * frequency_ / sampleRate_);
	return 20. * std::log10(std::abs(b0 + z * (b1 + z * b2)) / std::abs(1. + z * (a1 + z * a2)));
}

f64 hg::engine::audio::dsp::solveBells(std::span<Band> bands_, const u32 sampleRate_) noexcept {
	::hg::assertrt(bands_.size() <= maxBands);

	constexpr auto maxSteps = 12u;
	constexpr auto difference = .01;

	auto bells = std::array<ptr<Band>, maxBands> {};
	auto frequencies = Column {};
	auto setGains = Column {};
	auto count = 0uz;
	for (ref<Band> band : bands_) {
		if (band.type != BandType::eBell) {
			continue;
		}

		bells[count] = &band;
		frequencies[count] = limitedFrequency(band.frequency, sampleRate_);
		setGains[count] = band.gain;
		++count;
	}

	auto best = setGains;
	auto bestError = std::numeric_limits<f64>::infinity();
	for (auto step = 0u;; ++step) {
		/* Error at the centres with the current gains; `responses[j][i]` is bell j at centre i */

		auto responses = Matrix {};
		auto errors = Column {};
		for (auto j = 0uz; j < count; ++j) {
			responses[j] = respond(*bells[j], sampleRate_, frequencies, count);
			for (auto i = 0uz; i < count; ++i) {
				errors[i] += responses[j][i];
			}
		}

		auto largest = 0.;
		for (auto i = 0uz; i < count; ++i) {
			errors[i] -= setGains[i];
			// `std::max` would drop a NaN and report invalid input as solved
			largest = std::isnan(errors[i]) ? errors[i] : std::max(largest, std::abs(errors[i]));
		}

		if (largest < bestError) {
			bestError = largest;
			TransformTo(bells.begin(), bells.begin() + count, best.begin(), [](const auto band_) { return band_->gain; });
		}

		if (largest < 1e-3 || step == maxSteps) {
			break;
		}

		/* Damped Gauss-Newton step */

		auto jacobian = Matrix {};// by columns
		for (auto j = 0uz; j < count; ++j) {
			auto moved = *bells[j];
			moved.gain += difference;
			jacobian[j] = respond(moved, sampleRate_, frequencies, count);
			for (auto i = 0uz; i < count; ++i) {
				jacobian[j][i] = (jacobian[j][i] - responses[j][i]) / difference;
			}
		}

		const auto length = static_cast<std::ptrdiff_t>(count);
		auto normal = Matrix {};
		auto gradient = Column {};
		for (auto row = 0uz; row < count; ++row) {
			for (auto column = 0uz; column < count; ++column) {
				normal[row][column] = std::inner_product(jacobian[row].begin(), jacobian[row].begin() + length, jacobian[column].begin(), 0.);
			}
			normal[row][row] += 1e-3;
			gradient[row] = std::inner_product(jacobian[row].begin(), jacobian[row].begin() + length, errors.begin(), 0.);
		}

		const auto change = solveCholesky(normal, gradient, count);
		for (auto i = 0uz; i < count; ++i) {
			bells[i]->gain = std::clamp(bells[i]->gain - std::clamp(change[i], -12., 12.), -40., 40.);
		}
	}

	for (auto i = 0uz; i < count; ++i) {
		bells[i]->gain = best[i];
	}
	return bestError;
}

/**/

namespace {
	f64 limitedFrequency(const f64 frequency_, const u32 sampleRate_) noexcept {
		return std::min(frequency_, .49 * sampleRate_);
	}

	f64 magnitudeSquared(ref<const Polynomial> polynomial_, const f64 x_) noexcept {
		const auto real = polynomial_[2] - polynomial_[0] * x_ * x_;
		const auto imaginary = polynomial_[1] * x_;
		return real * real + imaginary * imaginary;
	}

	f64 digitalPower(const f64 p0_, const f64 p1_, const f64 p2_, const f64 phi_) noexcept {
		const auto atDc = p0_ + p1_ + p2_;
		const auto atHalfRate = p0_ - p1_ + p2_;
		return atDc * atDc * (1. - phi_) + atHalfRate * atHalfRate * phi_ - 16. * p0_ * p2_ * phi_ * (1. - phi_);
	}

	AnalogRoots analogRoots(ref<const Polynomial> polynomial_, const f64 w0_) noexcept {
		const auto mean = polynomial_[1] / polynomial_[0] / 2. * w0_;
		const auto product = polynomial_[2] / polynomial_[0] * w0_ * w0_;
		const auto discriminant = mean * mean - product;
		// `mean - sqrt` would lose the digits of a small real root
		const auto slowest = discriminant < 0. ? mean : product / (mean + std::sqrt(discriminant));
		return { mean, discriminant, slowest };
	}

	void limitRinging(ref<BiquadCoefficients> biquad_, const f64 decay_, const f64 phi_, const f64 held_) noexcept {
		ref<f64> b0 = biquad_[0];
		ref<f64> b1 = biquad_[1];
		ref<f64> b2 = biquad_[2];

		// Largest radius of the zeros, a complex or a real pair
		const auto p1 = b1 / b0;
		const auto p2 = b2 / b0;
		const auto discriminant = p1 * p1 - 4. * p2;
		const auto radius = discriminant < 0. ? std::sqrt(p2) : (std::abs(p1) + std::sqrt(discriminant)) / 2.;

		const auto pull = std::exp(-decay_ / ringFactor) / radius;
		if (pull < 1.) {
			b1 *= pull;
			b2 *= pull * pull;

			const auto scale = std::sqrt(held_ / digitalPower(b0, b1, b2, phi_));
			b0 *= scale;
			b1 *= scale;
			b2 *= scale;
		}
	}

	BiquadCoefficients matchNumerator(
		ref<const Polynomial> n_,
		ref<const Polynomial> d_,
		const f64 a1_,
		const f64 a2_,
		const f64 w0_,
		const f64 match_
	) noexcept {
		const std::array denominator { (1. + a1_ + a2_) * (1. + a1_ + a2_), (1. - a1_ + a2_) * (1. - a1_ + a2_), -4. * a2_ };
		const auto phi = [](const f64 w_) {
			const auto cosine = std::cos(w_ / 2.);
			const auto sine = std::sin(w_ / 2.);
			return std::array { cosine * cosine, sine * sine, std::sin(w_) * std::sin(w_) };
		};
		const auto target = [&n_, &d_](const f64 x_) { return magnitudeSquared(n_, x_) / magnitudeSquared(d_, x_); };

		const auto wm = std::min(match_ * w0_, .97 * std::numbers::pi);
		const auto p = phi(wm);

		const auto b0Squared = denominator[0] * target(0.);
		const auto b1Squared = denominator[1] * target(std::numbers::pi / w0_);
		const auto matched = (denominator[0] * p[0] + denominator[1] * p[1] + denominator[2] * p[2]) * target(wm / w0_);
		const auto b2Squared = (matched - b0Squared * p[0] - b1Squared * p[1]) / p[2];

		const auto sum = (std::sqrt(b0Squared) + std::sqrt(b1Squared)) / 2.;
		// A larger lower limit than this moves the zeros of bands below 100 Hz audibly
		const auto radicand = std::max(sum * sum + b2Squared, 1e-14 * sum * sum);
		const auto b0 = (sum + std::sqrt(radicand)) / 2.;
		const auto b1 = (std::sqrt(b0Squared) - std::sqrt(b1Squared)) / 2.;

		return { b0, b1, sum - b0, a1_, a2_ };
	}

	void fitNumerator(
		ref<BiquadCoefficients> biquad_,
		ref<const Polynomial> n_,
		ref<const Polynomial> d_,
		const f64 frequency_,
		const u32 sampleRate_,
		const f64 hold_
	) noexcept {
		// The squared magnitude of a numerator is c0 + c1 x + c2 x^2 with x = sin^2(w / 2) / sin^2(w0 / 2)
		const auto w0 = 2. * std::numbers::pi * frequency_ / sampleRate_;
		const auto sine = std::sin(w0 / 2.);
		const auto x0 = sine * sine;
		const auto a1 = biquad_[3];
		const auto a2 = biquad_[4];

		// `relative_` is the frequency in units of the band frequency
		const auto target = [&](const f64 phi_, const f64 relative_) {
			return digitalPower(1., a1, a2, phi_) * magnitudeSquared(n_, relative_) / magnitudeSquared(d_, relative_);
		};
		const auto held = target(hold_ * x0, hold_);
		const auto decay = analogRoots(n_, w0).slowest;

		/* Points */

		const auto last = std::min(20000., .49 * sampleRate_);
		const auto zero = frequency_ * std::sqrt(n_[2] / n_[0]);
		const auto zeroQ = std::sqrt(n_[0] * n_[2]) / n_[1];

		auto points = std::array<FitPoint, fitPoints> {};
		auto firstScale = 0.;
		auto secondScale = 0.;
		for (auto i = 0uz; i < fitPoints; ++i) {
			auto frequency = 0.;
			if (i < gridPoints) {
				frequency = 20. * std::pow(last / 20., static_cast<f64>(i) / (gridPoints - 1uz));

			} else if (i < errorPoints) {
				frequency = std::clamp(zero * (1. + zeroOffsets[i - gridPoints] / (2. * zeroQ)), 20., last);

			} else {
				frequency = last + (sampleRate_ / 2. - last) * static_cast<f64>(i - errorPoints + 1uz) / upperPoints;
			}

			ref<FitPoint> point = points[i];
			const auto w = 2. * std::numbers::pi * frequency / sampleRate_;
			const auto half = std::sin(w / 2.);
			point.phi = half * half;
			point.target = target(point.phi, w / w0);

			const auto x = point.phi / x0;
			point.value = 1. - held / point.target;
			point.first = (x - hold_) / point.target;
			point.second = (x * x - hold_) / point.target;
			point.weight = (i < errorPoints ? 1. : upperWeight) / fitPoints;

			firstScale = std::max(firstScale, std::abs(point.first));
			secondScale = std::max(secondScale, std::abs(point.second));
		}

		for (ref<FitPoint> point : points) {
			point.first /= firstScale;
			point.second /= secondScale;
		}

		/* Least squares, reweighted towards the largest error */

		auto smallest = std::numeric_limits<f64>::infinity();
		for (auto round = 0u; round < fitRounds; ++round) {
			auto g11 = 0.;
			auto g12 = 0.;
			auto g22 = 0.;
			auto r1 = 0.;
			auto r2 = 0.;
			for (ref<const FitPoint> point : points) {
				g11 += point.weight * point.first * point.first;
				g12 += point.weight * point.first * point.second;
				g22 += point.weight * point.second * point.second;
				r1 += point.weight * point.first * point.value;
				r2 += point.weight * point.second * point.value;
			}

			const auto determinant = g11 * g22 - g12 * g12;
			const auto k1 = (g22 * r1 - g12 * r2) / determinant;
			const auto k2 = (g11 * r2 - g12 * r1) / determinant;
			const auto c1 = k1 / firstScale;
			const auto c2 = k2 / secondScale;
			const auto c0 = held - hold_ * (c1 + c2);

			/* Minimum phase numerator with this squared magnitude */

			const auto atDc = c0;
			// Rounding and the free fit can leave these two just below 0, which is a zero on the unit circle and pulled in below
			const auto atHalfRate = std::max(c0 + c1 / x0 + c2 / (x0 * x0), 0.);
			const auto sum = (std::sqrt(atDc) + std::sqrt(atHalfRate)) / 2.;
			const auto radicand = std::max(sum * sum - c2 / (x0 * x0) / 4., 0.);

			if (atDc > 0.) {
				const auto b0 = (sum + std::sqrt(radicand)) / 2.;
				const auto b1 = (std::sqrt(atDc) - std::sqrt(atHalfRate)) / 2.;
				auto fitted = BiquadCoefficients { b0, b1, sum - b0, a1, a2 };
				limitRinging(fitted, decay, hold_ * x0, held);

				auto largest = 0.;
				for (auto i = 0uz; i < errorPoints; ++i) {
					const auto error = std::abs(10. * std::log10(digitalPower(fitted[0], fitted[1], fitted[2], points[i].phi) / points[i].target));
					// A NaN stays and never wins
					largest = std::isnan(error) ? error : std::max(largest, error);
				}

				if (largest < smallest) {
					smallest = largest;
					biquad_ = fitted;
				}
			}

			auto total = 0.;
			for (auto i = 0uz; i < fitPoints; ++i) {
				ref<FitPoint> point = points[i];
				const auto error = point.first * k1 + point.second * k2 - point.value;
				point.weight *= std::abs(error) * (i < errorPoints ? 1. : upperWeight);
				total += point.weight;
			}
			for (ref<FitPoint> point : points) {
				point.weight = point.weight / total + 1e-12;
			}
		}

		if (std::isinf(smallest)) {
			limitRinging(biquad_, decay, hold_ * x0, held);
		}
	}

	Column respond(ref<const Band> band_, const u32 sampleRate_, ref<const Column> frequencies_, const std::size_t count_) noexcept {
		const auto biquad = designBand(band_, sampleRate_);

		auto responses = Column {};
		TransformTo(
			frequencies_.begin(),
			frequencies_.begin() + count_,
			responses.begin(),
			[&](const f64 frequency_) { return biquadResponseDb(biquad, frequency_, sampleRate_); }
		);
		return responses;
	}

	Column solveCholesky(Matrix matrix_, Column vector_, const std::size_t count_) noexcept {
		// The lower triangle of `matrix_` becomes its factor L
		for (auto column = 0uz; column < count_; ++column) {
			for (auto row = column; row < count_; ++row) {
				auto value = matrix_[row][column];
				for (auto k = 0uz; k < column; ++k) {
					value -= matrix_[row][k] * matrix_[column][k];
				}
				matrix_[row][column] = row == column ? std::sqrt(value) : value / matrix_[column][column];
			}
		}

		for (auto row = 0uz; row < count_; ++row) {
			for (auto k = 0uz; k < row; ++k) {
				vector_[row] -= matrix_[row][k] * vector_[k];
			}
			vector_[row] /= matrix_[row][row];
		}

		for (auto row = count_; row-- > 0uz;) {
			for (auto k = row + 1uz; k < count_; ++k) {
				vector_[row] -= matrix_[k][row] * vector_[k];
			}
			vector_[row] /= matrix_[row][row];
		}
		return vector_;
	}
}
