#pragma once

#include "../Types.hpp"

namespace hg::math {
	/**
	 * An extent 2d.
	 *
	 * @tparam T Generic type parameter.
	 */
	template <typename T>
	class Extent2D {
	public:
		Extent2D() :
			width(static_cast<T>(0)),
			height(static_cast<T>(0)),
			offsetX(static_cast<T>(0)),
			offsetY(static_cast<T>(0)) {}

		Extent2D(const T& width_, const T& height_) :
			width(width_),
			height(height_),
			offsetX(static_cast<T>(0)),
			offsetY(static_cast<T>(0)) {}

		Extent2D(const T& width_, const T& height_, const T& offsetX_, const T& offsetY_) :
			width(width_),
			height(height_),
			offsetX(offsetX_),
			offsetY(offsetY_) {}

		T width;
		T height;
		T offsetX;
		T offsetY;

		void setExtent(const T& height_, const T& width_) {
			height = height_;
			width = width_;
		}

		void setHeight(const T& height_) {
			height = height_;
		}

		void setWidth(const T& width_) {
			width = width_;
		}

		void setOffset(const T& offsetX_, const T& offsetY_) {
			offsetX = offsetX_;
			offsetY = offsetY_;
		}

		void setOffsetX(const T& offset_) {
			offsetX = offset_;
		}

		void setOffsetY(const T& offset_) {
			offsetY = offset_;
		}

		/**
		 * Equality operator
		 *
		 * @param other_ The extent to compare with
		 *
		 * @returns True is all values are evaluated equal.
		 */
		[[nodiscard]] bool operator==(const Extent2D<T>& other_) const noexcept {
			return width == other_.width && height == other_.height &&
				offsetX == other_.offsetX && offsetY == other_.offsetY;
		}
	};

	/**
	 * An extent 3d.
	 *
	 * @tparam T Generic type parameter.
	 */
	template <typename T>
	class Extent3D {
	public:
		using value_type = T;
		using off_type = T;

	public:
		Extent3D() :
			width(static_cast<T>(0)),
			height(static_cast<T>(0)),
			depth(static_cast<T>(0)),
			offsetX(static_cast<T>(0)),
			offsetY(static_cast<T>(0)),
			offsetZ(static_cast<T>(0)) {}

		Extent3D(const T& width_, const T& height_, const T& depth_ = static_cast<T>(1)) :
			width(width_),
			height(height_),
			depth(depth_),
			offsetX(static_cast<T>(0)),
			offsetY(static_cast<T>(0)),
			offsetZ(static_cast<T>(0)) {}

		Extent3D(
			const T& width_,
			const T& height_,
			const T& depth_,
			const T& offsetX_,
			const T& offsetY_,
			const T& offsetZ_
		) :
			width(width_),
			height(height_),
			depth(depth_),
			offsetX(offsetX_),
			offsetY(offsetY_),
			offsetZ(offsetZ_) {}

		value_type width;
		value_type height;
		value_type depth;
		off_type offsetX;
		off_type offsetY;
		off_type offsetZ;

		void setExtent(const T& height_, const T& width_, const T& depth_ = static_cast<T>(1)) {
			height = height_;
			width = width_;
			depth = depth_;
		}

		void setDepth(const T& depth_) {
			depth = depth_;
		}

		void setHeight(const T& height_) {
			height = height_;
		}

		void setWidth(const T& width_) {
			width = width_;
		}

		void setOffset(const T& offsetX_, const T& offsetY_, const T& offsetZ_ = static_cast<T>(0)) {
			offsetX = offsetX_;
			offsetY = offsetY_;
			offsetZ = offsetZ_;
		}

		void setOffsetX(const T& offset_) {
			offsetX = offset_;
		}

		void setOffsetY(const T& offset_) {
			offsetY = offset_;
		}

		void setOffsetZ(const T& offset_) {
			offsetZ = offset_;
		}
	};

	using Extent2f32 = Extent2D<f32>;
	using Extent2i32 = Extent2D<s32>;
	using Extent2u32 = Extent2D<u32>;

	using Extent3f32 = Extent3D<f32>;
	using Extent3i32 = Extent3D<s32>;
	using Extent3u32 = Extent3D<u32>;
}
