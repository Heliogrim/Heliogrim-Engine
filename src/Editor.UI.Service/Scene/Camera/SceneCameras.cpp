#include "SceneCameras.hpp"

import Engine.ACS;
import Engine.Common;
import Engine.Graphics.Components;
import Engine.Reflect;
import std;

using namespace hg::editor::ui::service;
using namespace hg;

namespace {
	[[nodiscard]] String labelOf(ref<const Actor> actor_, ref<const CameraComponent> camera_);
}

Vector<SceneCamera> hg::editor::ui::service::collectSceneCameras(const std::span<const ptr<Actor>> actors_) {

	auto cameras = Vector<SceneCamera> {};
	for (const auto* const actor : actors_) {
		for (const auto* const component : actor->getComponents()) {
			const auto* const camera = Cast<CameraComponent>(component);
			if (camera == nullptr) {
				continue;
			}

			if (auto key = ComponentRef<CameraComponent>::of(camera); key.has_value()) {
				cameras.emplace_back(labelOf(*actor, *camera), key.value());
			}
		}
	}

	// Ties by serial and uid, the order of a level's actors changes on a removal
	std::ranges::sort(
		cameras,
		{},
		[](ref<const SceneCamera> entry_) {
			const auto& key = entry_.camera.key();
			return std::tuple { std::string_view { entry_.label }, key.actor, key.serial };
		}
	);
	return cameras;
}

/**/

namespace {
	String labelOf(ref<const Actor> actor_, ref<const CameraComponent> camera_) {
		const auto& own = camera_.label().text;
		const auto& actor = actor_.label().text;

		if (own.empty()) {
			return actor.empty() ? String { "Camera" } : actor;
		}

		return actor.empty() ? own : String { std::format("{} ({})", std::string_view { own }, std::string_view { actor }) };
	}
}
