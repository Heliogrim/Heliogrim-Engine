#pragma once

#include "SceneScope.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Editor.Agent;
import Engine.Assets.Type;
import Engine.Common;
import Engine.Core;
import Engine.Diagnostics;
import std;
#endif

namespace hg::editor::agent {
	struct LoadedContent {
		SceneScope scene;
		Vector<nmpt<engine::assets::Asset>> assets;
	};

	struct Reference {
		String from;
		String to;
		String via;
	};

	[[nodiscard]] Result<LoadedContent, engine::diag::Diagnostic> readLoadedContent();

	/* Appends what the asset refers to; false when its type has no traversal. */
	[[nodiscard]] bool referencesOfAsset(
		const ptr<engine::assets::Asset> asset_,
		ref<const SceneScope> scene_,
		ref<Vector<Reference>> out_
	);

	/* Appends what the component refers to; false when its type has no traversal. */
	[[nodiscard]] bool referencesOfComponent(const ptr<HierarchyComponent> component_, ref<Vector<Reference>> out_);

	void writeReferences(
		ref<CommandOutput> out_,
		Vector<Reference> references_,
		ref<const Vector<String>> notes_,
		const StringView after_,
		const u32 limit_
	);
}
