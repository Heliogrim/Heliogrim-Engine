#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::graphics::material {
	/* Stored; never reorder */
	enum class MaterialInputType : u8 {
		eBool,
		eFloat,
		eVec2,
		eVec3,
		eVec4,
		eUint,
		eTexture2D,
		eTexture2DArray,
		eTextureCube,
		eTexture3D
	};

	/* Stored; never reorder */
	enum class MaterialInputKind : u8 {
		eStatic,
		eInstance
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
