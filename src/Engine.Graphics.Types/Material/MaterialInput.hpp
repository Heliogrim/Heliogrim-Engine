#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::graphics::material {
	/* Stored; never reorder */
	enum class MaterialInputType : u8 {
		eBool = 0u,
		eFloat = 1u,
		eVec2 = 2u,
		eVec3 = 3u,
		eVec4 = 4u,
		eUint = 5u,
		eTexture2D = 6u,
		eTexture2DArray = 7u,
		eTextureCube = 8u,
		eTexture3D = 9u
	};

	/* Stored; never reorder */
	enum class MaterialInputKind : u8 {
		eStatic = 0u,
		eInstance = 1u
	};

	/** Unused components are 0. A texture is its asset's guid; an invalid guid means none. */
	using MaterialValue = Variant<bool, u32, std::array<f32, 4>, Guid>;

	struct MaterialInput {
		/** Persistent id of the slot; a rename needs a migration. */
		string label;
		MaterialInputType type {};
		MaterialInputKind kind {};
		bool overridable {};
		MaterialValue fallback;
	};

	struct MaterialNamedValue {
		string label;
		MaterialValue value;
	};
}
