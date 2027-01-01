import Engine.Common;
import std;

using namespace hg::math;
using namespace hg;

namespace {
	/* The largest difference of an sRGB channel in steps of 255, then the sum of the three. */
	using Distance = std::pair<f64, f64>;

	struct Nearest {
		f64 kelvin;
		Distance distance;
	};

	[[nodiscard]] dvec3 srgbOfKelvin(const f64 kelvin_) noexcept;

	[[nodiscard]] Distance distanceOf(ref<const dvec3> first_, ref<const dvec3> second_) noexcept;

	[[nodiscard]] Opt<Nearest> nearestOf(ref<const dvec3> linear_);
}

dvec2 hg::math::kelvinToUv(const f64 kelvin_) noexcept {

	const auto rational = [kelvin_](const f64 a0_, const f64 a1_, const f64 a2_, const f64 b1_, const f64 b2_) {
		const auto square = kelvin_ * kelvin_;
		return (a0_ + a1_ * kelvin_ + a2_ * square) / (1. + b1_ * kelvin_ + b2_ * square);
	};

	return dvec2 {
		rational(0.860117757, 1.54118254e-4, 1.28641212e-7, 8.42420235e-4, 7.08145163e-7),
		rational(0.317398726, 4.22806245e-5, 4.20481691e-8, -2.89741816e-5, 1.61456053e-7)
	};
}

dvec3 hg::math::kelvinToLinear(const f64 kelvin_) noexcept {

	const auto uv = kelvinToUv(kelvin_);
	const auto divisor = 2. * uv.x - 8. * uv.y + 4.;
	const auto x = 3. * uv.x / divisor;
	const auto y = 2. * uv.y / divisor;

	const auto cieX = x / y;
	const auto cieZ = (1. - x - y) / y;

	/* IEC 61966-2-1, XYZ with Y = 1 */
	const auto red = std::max(3.2406 * cieX - 1.5372 - 0.4986 * cieZ, 0.);
	const auto green = std::max(-0.9689 * cieX + 1.8758 + 0.0415 * cieZ, 0.);
	const auto blue = std::max(0.0557 * cieX - 0.2040 + 1.0570 * cieZ, 0.);

	const auto largest = std::max({ red, green, blue });
	return dvec3 { red / largest, green / largest, blue / largest };
}

Opt<f64> hg::math::kelvinOf(ref<const dvec3> linear_) {
	const auto nearest = nearestOf(linear_);
	if (not nearest.has_value()) {
		return None;
	}

	return SomeVal<f64>(nearest->kelvin);
}

Opt<f64> hg::math::shownKelvin(ref<const dvec3> linear_) {
	const auto nearest = nearestOf(linear_);
	if (not nearest.has_value() || nearest->distance.first > 3.) {
		return None;
	}

	return SomeVal<f64>(std::round(nearest->kelvin / 10.) * 10.);
}

/**/

namespace {
	dvec3 srgbOfKelvin(const f64 kelvin_) noexcept {
		return linearToSrgb(kelvinToLinear(kelvin_));
	}

	Distance distanceOf(ref<const dvec3> first_, ref<const dvec3> second_) noexcept {
		const auto red = std::abs(first_.x - second_.x) * 255.;
		const auto green = std::abs(first_.y - second_.y) * 255.;
		const auto blue = std::abs(first_.z - second_.z) * 255.;
		return { std::max({ red, green, blue }), red + green + blue };
	}

	Opt<Nearest> nearestOf(ref<const dvec3> linear_) {

		const auto tint = tintOf(linear_);
		if (not tint.has_value()) {
			return None;
		}

		/* The curve in even steps of mired (1e6 / K) */
		constexpr auto count = 257uz;
		constexpr auto lowest = 1e6 / maxKelvin;
		constexpr auto step = (1e6 / minKelvin - lowest) / static_cast<f64>(count - 1uz);

		static const auto curve = [] {
			auto colors = Array<dvec3, count> {};
			for (auto i = 0uz; i < count; ++i) {
				colors[i] = srgbOfKelvin(1e6 / (lowest + step * static_cast<f64>(i)));
			}
			return colors;
		}();

		/**/

		const auto target = linearToSrgb(*tint);
		const auto distanceAt = [&target](const f64 mired_) {
			return distanceOf(target, srgbOfKelvin(1e6 / mired_));
		};

		auto distances = Array<Distance, count> {};
		for (auto i = 0uz; i < count; ++i) {
			distances[i] = distanceOf(target, curve[i]);
		}

		// Note: A search alone is not enough, near 6500 K the curve has a kink with a minimum on each side and the
		//  nearest sample can lie on the wrong side. So every local minimum of the samples is searched.
		// The first sample, so that the result is in the range even if every distance overflows
		auto best = Nearest { maxKelvin, distances[0] };

		for (auto i = 0uz; i < count; ++i) {
			const auto before = i == 0uz ? i : i - 1uz;
			const auto after = i == count - 1uz ? i : i + 1uz;
			if (distances[before] < distances[i] || distances[after] < distances[i]) {
				continue;
			}

			auto low = lowest + step * static_cast<f64>(before);
			auto high = lowest + step * static_cast<f64>(after);
			for (auto pass = 0; pass < 40; ++pass) {
				const auto third = (high - low) / 3.;
				if (distanceAt(low + third) <= distanceAt(high - third)) {
					high -= third;

				} else {
					low += third;
				}
			}

			const auto mired = (low + high) / 2.;
			const auto distance = distanceAt(mired);
			if (distance < best.distance) {
				best = Nearest { 1e6 / mired, distance };
			}
		}

		return SomeVal<Nearest>(best);
	}
}
