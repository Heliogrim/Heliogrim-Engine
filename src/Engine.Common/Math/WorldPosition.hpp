#pragma once

#include "Vector.hpp"
#include "../Wrapper.hpp"

namespace hg::math {
	class WorldPosition final {
	public:
		using this_type = WorldPosition;

	public:
		constexpr WorldPosition() noexcept = default;

		constexpr explicit WorldPosition(const dvec3 position_) noexcept :
			_position(position_) {}

	public:
		friend constexpr WorldPosition operator+(const WorldPosition, const WorldPosition) = delete;

		friend constexpr dvec3 operator-(ref<const WorldPosition> lhs_, ref<const WorldPosition> rhs_) noexcept {
			return lhs_._position - rhs_._position;
		}

		friend constexpr WorldPosition operator+(ref<const WorldPosition> lhs_, ref<const dvec3> offset_) noexcept {
			return WorldPosition { lhs_._position + offset_ };
		}

		friend constexpr WorldPosition operator-(ref<const WorldPosition> lhs_, ref<const dvec3> offset_) noexcept {
			return WorldPosition { lhs_._position - offset_ };
		}

		friend constexpr WorldPosition operator+(ref<const WorldPosition> lhs_, ref<const fvec3> offset_) noexcept {
			return WorldPosition { lhs_._position + dvec3 { offset_ } };
		}

		friend constexpr bool operator==(ref<const WorldPosition> lhs_, ref<const WorldPosition> rhs_) noexcept {
			return lhs_._position == rhs_._position;
		}

		friend constexpr bool operator!=(ref<const WorldPosition> lhs_, ref<const WorldPosition> rhs_) noexcept {
			return lhs_._position != rhs_._position;
		}

	private:
		dvec3 _position = dvec3 { 0.0, 0.0, 0.0 };

	public:
		[[nodiscard]] constexpr ref<const dvec3> asDouble() const noexcept {
			return _position;
		}

		/** Subtracts in double and narrows once, at the end. */
		[[nodiscard]] constexpr fvec3 relativeTo(ref<const WorldPosition> origin_) const noexcept {
			const auto diff = _position - origin_._position;
			return fvec3 { diff };
		}
	};
}
