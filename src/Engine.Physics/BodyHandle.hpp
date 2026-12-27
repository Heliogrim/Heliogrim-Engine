#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::physics {
	/**
	 * Handle of one body in one world; the bits are the backend's body id (index and sequence), mapped 1:1 without a table.
	 */
	struct BodyHandle {
	public:
		[[nodiscard]] constexpr bool operator==(ref<const BodyHandle>) const noexcept = default;

		[[nodiscard]] constexpr auto operator<=>(ref<const BodyHandle>) const noexcept = default;

	public:
		u32 bits = ~0u;

	public:
		[[nodiscard]] constexpr bool valid() const noexcept {
			return bits != ~0u;
		}
	};

	inline constexpr auto invalidBody = BodyHandle {};
}

namespace std {
	template <>
	struct hash<hg::engine::physics::BodyHandle> {
		// identity: DenseMap mixes it
		[[nodiscard]] std::size_t operator()(::hg::ref<const ::hg::engine::physics::BodyHandle> value_) const noexcept {
			return value_.bits;
		}
	};
}
