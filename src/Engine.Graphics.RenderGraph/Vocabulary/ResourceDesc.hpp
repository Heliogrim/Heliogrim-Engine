#pragma once

#include "Access.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
import std;
#endif

namespace hg::engine::render::graph {
	enum class ResourceKind : u8 {
		eImage,
		eBuffer,
		eAccelerationStructure,
		eSet
	};

	struct ResourceHandle {
		u32 index;

		[[nodiscard]] bool operator==(const ResourceHandle&) const noexcept = default;
	};

	struct Version {
		ResourceHandle handle;
		u32 n;

		[[nodiscard]] bool operator==(const Version&) const noexcept = default;
	};

	/** Half-open range `[first, first + count)`; `count == remaining` means "up to the end". */
	struct Range {
		constexpr static u32 remaining = ~u32 { 0 };

		u32 first;
		u32 count;

		[[nodiscard]] bool operator==(const Range&) const noexcept = default;
	};

	struct ResourceView {
		ResourceHandle handle;
		Range mips;
		Range layers;
		vk::ImageAspectFlags aspect;
	};

	/** Every mip, layer and aspect of the resource. */
	[[nodiscard]] ResourceView whole(ResourceHandle handle_) noexcept;

	[[nodiscard]] bool overlaps(const ResourceView& left_, const ResourceView& right_) noexcept;

	struct RestingState {
		vk::ImageLayout layout;
		AccessFlags access;
	};

	struct TargetExtent {
		math::uivec3 extent;
	};

	struct ExtentRule {
		enum class Mode : u8 {
			eFixed,
			eTargetRelative
		} mode {};

		math::uivec3 fixed;
		float scale {};

		[[nodiscard]] bool operator==(const ExtentRule&) const noexcept = default;
	};

	struct SizeRule {
		enum class Mode : u8 {
			eFixed,
			ePerTargetPixel,
			eSceneCount
		} mode;

		u64 bytes;
		u64 stride;
		StringView countName;
		u64 capacity;
		float growth;

		[[nodiscard]] bool operator==(const SizeRule&) const noexcept = default;
	};

	struct ImageDesc {
		vk::Format format {};
		ExtentRule extent;
		u32 layers {};
		u32 mips {};
		vk::SampleCountFlagBits samples {};
		Opt<vk::ClearValue> clear;
		/** A 6-layer image usable as a cube: whole() views as eCube, single layers as 2D faces. */
		bool cube {};
	};

	struct BufferDesc {
		SizeRule size;

		[[nodiscard]] bool operator==(const BufferDesc&) const noexcept = default;
	};

	struct AccelDesc {
		bool topLevel {};
		SizeRule maxInstances;

		[[nodiscard]] bool operator==(const AccelDesc&) const noexcept = default;
	};

	struct SetDesc {
		StringView name;
		ResourceKind elements;

		[[nodiscard]] bool operator==(const SetDesc&) const noexcept = default;
	};

	using ResourceDesc = Variant<ImageDesc, BufferDesc, AccelDesc, SetDesc>;

	/** Fixed rules ignore the target; relative rules scale it (each axis at least 1). */
	[[nodiscard]] math::uivec3 resolve(const ExtentRule& rule_, const TargetExtent& target_) noexcept;

	/**
	 * `count_` is the target pixel count for `ePerTargetPixel` and the scene item count for `eSceneCount`.
	 * `eSceneCount` sizes `stride * capacity`, growing the capacity by `growth` until it holds `count_`.
	 */
	[[nodiscard]] u64 resolve(const SizeRule& rule_, u64 count_) noexcept;

	[[nodiscard]] bool compatible(const ImageDesc& left_, const ImageDesc& right_) noexcept;
}
