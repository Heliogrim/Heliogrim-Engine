import Engine.Common;
import std;

using namespace hg::math;
using namespace hg;

namespace {
	[[nodiscard]] u8 colorByte(const f64 value_) noexcept;
}

f64 hg::math::srgbToLinear(const f64 value_) noexcept {
	return value_ <= 0.04045 ? value_ / 12.92 : std::pow((value_ + 0.055) / 1.055, 2.4);
}

f64 hg::math::linearToSrgb(const f64 value_) noexcept {
	if (value_ <= 0.0031308) {
		return value_ * 12.92;
	}

	// Note: 1.055 - 0.055 ends up below 1 in f64
	if (value_ == 1.) {
		return 1.;
	}

	return 1.055 * std::pow(value_, 1. / 2.4) - 0.055;
}

dvec3 hg::math::srgbToLinear(ref<const dvec3> value_) noexcept {
	return dvec3 { srgbToLinear(value_.x), srgbToLinear(value_.y), srgbToLinear(value_.z) };
}

dvec3 hg::math::linearToSrgb(ref<const dvec3> value_) noexcept {
	return dvec3 { linearToSrgb(value_.x), linearToSrgb(value_.y), linearToSrgb(value_.z) };
}

dvec3 hg::math::hsvToRgb(ref<const dvec3> hsv_) noexcept {

	const auto sector = std::fmod(hsv_.x, 360.) / 60. + (hsv_.x < 0. ? 6. : 0.);
	const auto channel = [&](const f64 offset_) {
		const auto k = std::fmod(offset_ + sector, 6.);
		return hsv_.z - hsv_.z * hsv_.y * std::clamp(std::min(k, 4. - k), 0., 1.);
	};

	return dvec3 { channel(5.), channel(3.), channel(1.) };
}

dvec3 hg::math::rgbToHsv(ref<const dvec3> rgb_) noexcept {

	const auto value = std::max({ rgb_.x, rgb_.y, rgb_.z });
	const auto delta = value - std::min({ rgb_.x, rgb_.y, rgb_.z });
	if (delta <= 0.) {
		return dvec3 { 0., 0., value };
	}

	const auto sector = value == rgb_.x ?
		(rgb_.y - rgb_.z) / delta :
		value == rgb_.y ?
		(rgb_.z - rgb_.x) / delta + 2. :
		(rgb_.x - rgb_.y) / delta + 4.;

	return dvec3 { sector * 60. + (sector < 0. ? 360. : 0.), delta / value, value };
}

Opt<dvec3> hg::math::parseHexColor(const StringView text_) noexcept {

	auto digits = trimmed(text_, " ");
	if (digits.starts_with('#')) {
		digits.remove_prefix(1uz);
	}

	if (digits.size() != 3uz && digits.size() != 6uz) {
		return None;
	}

	auto packed = u32 { 0u };
	const auto* const end = std::to_address(digits.end());
	const auto [stop, error] = std::from_chars(digits.data(), end, packed, 16);
	if (error != std::errc {} || stop != end) {
		return None;
	}

	/**/

	const auto isShort = digits.size() == 3uz;
	const auto channel = [&](const u32 index_) {
		const auto byte = isShort ?
			((packed >> (4u * index_)) & 0xFu) * 0x11u :
			(packed >> (8u * index_)) & 0xFFu;
		return byte / 255.;
	};

	return SomeVal<dvec3>(channel(2u), channel(1u), channel(0u));
}

String hg::math::formatHexColor(ref<const dvec3> srgb_) {
	const auto bytes = colorBytes(srgb_);
	return std::format("#{:02X}{:02X}{:02X}", bytes[0], bytes[1], bytes[2]);
}

f64 hg::math::strengthOf(ref<const dvec3> linear_) noexcept {
	if (std::isnan(linear_.x) || std::isnan(linear_.y) || std::isnan(linear_.z)) {
		return std::numeric_limits<f64>::quiet_NaN();
	}

	return std::max({ linear_.x, linear_.y, linear_.z });
}

Opt<dvec3> hg::math::tintOf(ref<const dvec3> linear_) noexcept {
	const auto strength = strengthOf(linear_);
	if (not std::isfinite(linear_.x) || not std::isfinite(linear_.y) || not std::isfinite(linear_.z) || strength <= 0.) {
		return None;
	}

	return SomeVal<dvec3>(linear_.x / strength, linear_.y / strength, linear_.z / strength);
}

Array<u8, 3> hg::math::colorBytes(ref<const dvec3> srgb_) noexcept {
	return { colorByte(srgb_.x), colorByte(srgb_.y), colorByte(srgb_.z) };
}

/**/

namespace {
	u8 colorByte(const f64 value_) noexcept {
		if (std::isnan(value_)) {
			return 0u;
		}

		return static_cast<u8>(std::lround(std::clamp(value_, 0., 1.) * 255.));
	}
}
