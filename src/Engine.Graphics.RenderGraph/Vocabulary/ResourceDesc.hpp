#pragma once

#include "Access.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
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

		[[nodiscard]] bool operator==(ref<const ResourceHandle>) const noexcept = default;
	};

	struct Version {
		ResourceHandle handle;
		u32 n;

		[[nodiscard]] bool operator==(ref<const Version>) const noexcept = default;
	};

	/** Half-open range `[first, first + count)`; `count == remaining` means "up to the end". */
	struct Range {
		constexpr static u32 remaining = ~u32 { 0 };

		u32 first;
		u32 count;

		[[nodiscard]] bool operator==(ref<const Range>) const noexcept = default;
	};

	struct ResourceView {
		ResourceHandle handle;
		Range mips;
		Range layers;
		vk::ImageAspectFlags aspect;
	};

	/** Every mip, layer and aspect of the resource. */
	[[nodiscard]] ResourceView whole(const ResourceHandle handle_) noexcept;

	/** Direct on `vk::Format`: the engine TextureFormat has no D16S8/D24S8/S8/X8D24. */
	[[nodiscard]] bool isDepthStencil(const vk::Format format_) noexcept;

	/**
	 * The aspects of `view_` that exist in `format_`; `whole()` requests every aspect. A depth+stencil `whole()` yields depth only,
	 * so the view can be sampled. Empty when the format has none of the requested aspects.
	 */
	[[nodiscard]] vk::ImageAspectFlags aspectsOf(const vk::Format format_, ref<const ResourceView> view_) noexcept;

	[[nodiscard]] bool overlaps(ref<const ResourceView> left_, ref<const ResourceView> right_) noexcept;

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
		};

		Mode mode {};

		math::uivec3 fixed;
		float scale {};

		[[nodiscard]] bool operator==(ref<const ExtentRule>) const noexcept = default;
	};

	struct SizeRule {
		enum class Mode : u8 {
			eFixed,
			ePerTargetPixel,
			ePerTargetTile,
			eSceneCount
		};

		Mode mode;

		u64 bytes;
		u64 stride;
		StringView countName;
		u64 capacity;
		float growth;
		/** Side of a square tile in pixels, `ePerTargetTile` only. */
		u32 tile {};

		[[nodiscard]] bool operator==(ref<const SizeRule>) const noexcept = default;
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

		[[nodiscard]] bool operator==(ref<const BufferDesc>) const noexcept = default;
	};

	struct AccelDesc {
		bool topLevel {};
		SizeRule maxInstances;

		[[nodiscard]] bool operator==(ref<const AccelDesc>) const noexcept = default;
	};

	struct SetDesc {
		StringView name;
		ResourceKind elements;

		[[nodiscard]] bool operator==(ref<const SetDesc>) const noexcept = default;
	};

	using ResourceDesc = Variant<ImageDesc, BufferDesc, AccelDesc, SetDesc>;

	/** The rule of a buffer that always has `bytes_` bytes. */
	[[nodiscard]] SizeRule fixedSize(const u64 bytes_) noexcept;

	/** Fixed rules ignore the target; relative rules scale it (each axis at least 1). */
	[[nodiscard]] math::uivec3 resolve(ref<const ExtentRule> rule_, ref<const TargetExtent> target_) noexcept;

	/**
	 * `count_` is the target pixel count for `ePerTargetPixel`, the count of started tiles for `ePerTargetTile`
	 * and the scene item count for `eSceneCount`.
	 * `eSceneCount` sizes `stride * capacity`, growing the capacity by `growth` until it holds `count_`.
	 */
	[[nodiscard]] u64 resolve(ref<const SizeRule> rule_, const u64 count_) noexcept;

	[[nodiscard]] bool compatible(ref<const ImageDesc> left_, ref<const ImageDesc> right_) noexcept;
}
