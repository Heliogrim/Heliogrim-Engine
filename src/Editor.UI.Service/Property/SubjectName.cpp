#include "SubjectName.hpp"

import Engine.ACS;
import Engine.Common;
import Engine.Graphics.Components;
import Engine.Physics.Components;
import Engine.Reflow.Components;
import std;

using namespace hg::editor::ui;
using namespace hg;

StringView service::componentTypeName(ref<const ComponentTypeId> typeId_) {

	constexpr static auto names = std::to_array<std::pair<ComponentTypeId, StringView>>(
		{
			{ HierarchyComponent::typeId, "Hierarchy" },
			{ CameraComponent::typeId, "Camera" },
			{ StaticGeometryComponent::typeId, "Mesh" },
			{ SkyboxComponent::typeId, "Skybox" },
			{ DirectionalLightComponent::typeId, "Directional Light" },
			{ PointLightComponent::typeId, "Point Light" },
			{ SpotLightComponent::typeId, "Spot Light" },
			{ BoxShapeCollisionComponent::typeId, "Box Collision" },
			{ SphereShapeCollisionComponent::typeId, "Sphere Collision" },
			{ BoxShapeGeometryComponent::typeId, "Box Geometry" },
			{ SphereShapeGeometryComponent::typeId, "Sphere Geometry" },
			{ SkeletalGeometryComponent::typeId, "Skeletal Mesh" },
			{ SkinnedGeometryComponent::typeId, "Skinned Mesh" },
			{ UIComponent::typeId, "UI" }
		}
	);

	const auto entry = std::ranges::find_if(
		names,
		[&](ref<const std::pair<ComponentTypeId, StringView>> entry_) { return entry_.first == typeId_; }
	);
	return entry == names.end() ? StringView { "Component" } : entry->second;
}
