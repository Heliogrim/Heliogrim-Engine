#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::physics {
	enum class ShapeKind : u8 {
		eBox,
		eSphere
	};

	/** Smallest box half extent and sphere radius a shape accepts; the backend panics below it. */
	inline constexpr float minShapeSize = 0.05F;

	/**
	 * Value description of a shape; equal descriptions share one cached shape.
	 */
	struct ShapeDesc {
		ShapeKind kind = ShapeKind::eBox;
		math::fvec3 halfExtent = math::fvec3 { 0.5F, 0.5F, 0.5F };
		float radius = 0.5F;

	public:
		[[nodiscard]] bool operator==(ref<const ShapeDesc> other_) const noexcept;

	public:
		[[nodiscard]] u64 contentHash() const noexcept;
	};
}
