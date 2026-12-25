#pragma once

#include <stddef.h>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::graphics {
	struct GeometryId {
		[[nodiscard]] bool operator==(ref<const GeometryId>) const noexcept = default;

		u32 index = 0xFFFFFFFF;
	};

	/**/

	enum class GeometryKind : u32 {
		eLegacy,
		eCluster,
		eProcedural
	};

	struct GeometryHeader {
		// Centre and radius.
		math::fvec4 localSphere {};
	};

	static_assert(sizeof(GeometryHeader) == 16);

	struct alignas(16) GeometryEntry {
		GeometryHeader header {};

		math::fvec3 localMin {};
		GeometryKind kind = GeometryKind::eLegacy;
		math::fvec3 localMax {};
		u32 sectionCount = 0;

		// eLegacy: firstSection, vertexOffset, lodFirst, lodCount.
		std::array<u32, 4> payload {};
	};

	static_assert(sizeof(GeometryEntry) == 64 && alignof(GeometryEntry) == 16);
	static_assert(offsetof(GeometryEntry, localMin) == 16 && offsetof(GeometryEntry, kind) == 28);
	static_assert(offsetof(GeometryEntry, localMax) == 32 && offsetof(GeometryEntry, sectionCount) == 44);
	static_assert(offsetof(GeometryEntry, payload) == 48);

	struct GeometrySection {
		u32 firstIndex = 0;
		u32 indexCount = 0;
		s32 vertexOffset = 0;
		u32 flags = 0;
	};

	static_assert(sizeof(GeometrySection) == 16 && alignof(GeometrySection) == 4);
	static_assert(offsetof(GeometrySection, indexCount) == 4 && offsetof(GeometrySection, vertexOffset) == 8);
	static_assert(offsetof(GeometrySection, flags) == 12);

	// Interim until the material tables exist.
	struct MaterialSlot {
		u32 classId = 0;
		std::array<u32, 3> texture {};
	};

	static_assert(sizeof(MaterialSlot) == 16 && alignof(MaterialSlot) == 4);
	static_assert(offsetof(MaterialSlot, texture) == 4);
}
