#include <Engine.Common/Algo/Search.hpp>

/**/

#include "TypeNames.hpp"

import Engine.Common;
import std;

using namespace hg::editor::agent;
using namespace hg;

namespace {
	struct KnownType {
		type_id id;
		StringView name;
	};

	constexpr auto knownTypes = std::array {
		KnownType { "AccelEffect"_typeId, "AccelEffect" },
		KnownType { "AudioMaterial"_typeId, "AudioMaterial" },
		KnownType { "Font"_typeId, "Font" },
		KnownType { "GraphicsMaterial"_typeId, "GraphicsMaterial" },
		KnownType { "GraphicsMaterialPrototype"_typeId, "GraphicsMaterialPrototype" },
		KnownType { "Image"_typeId, "Image" },
		KnownType { "LandscapeGeometry"_typeId, "LandscapeGeometry" },
		KnownType { "LevelAsset"_typeId, "LevelAsset" },
		KnownType { "PhysicsMaterial"_typeId, "PhysicsMaterial" },
		KnownType { "SkeletalGeometry"_typeId, "SkeletalGeometry" },
		KnownType { "Sound"_typeId, "Sound" },
		KnownType { "StaticGeometry"_typeId, "StaticGeometry" },
		KnownType { "Texture"_typeId, "Texture" },
		KnownType { "BoxShapeCollisionComponent"_typeId, "BoxShapeCollisionComponent" },
		KnownType { "BoxShapeGeometryComponent"_typeId, "BoxShapeGeometryComponent" },
		KnownType { "CameraComponent"_typeId, "CameraComponent" },
		KnownType { "DirectionalLightComponent"_typeId, "DirectionalLightComponent" },
		KnownType { "HierarchyComponent"_typeId, "HierarchyComponent" },
		KnownType { "PointLightComponent"_typeId, "PointLightComponent" },
		KnownType { "SkeletalGeometryComponent"_typeId, "SkeletalGeometryComponent" },
		KnownType { "SkinnedGeometryComponent"_typeId, "SkinnedGeometryComponent" },
		KnownType { "SkyboxComponent"_typeId, "SkyboxComponent" },
		KnownType { "SphereShapeCollisionComponent"_typeId, "SphereShapeCollisionComponent" },
		KnownType { "SphereShapeGeometryComponent"_typeId, "SphereShapeGeometryComponent" },
		KnownType { "SpotLightComponent"_typeId, "SpotLightComponent" },
		KnownType { "StaticGeometryComponent"_typeId, "StaticGeometryComponent" },
		KnownType { "UIComponent"_typeId, "UIComponent" }
	};
}

String hg::editor::agent::typeName(const type_id typeId_) {
	const auto known = FindIf(knownTypes, [typeId_](ref<const KnownType> known_) { return known_.id.data == typeId_.data; });
	if (known != knownTypes.end()) {
		return String { known->name };
	}

	return std::format("{}", typeId_.data);
}
