#include <Engine.Common/GuidFormat.hpp>
#include <Engine.Common/String/Utf8String.hpp>

/**/

#include "References.hpp"

#include "Paging.hpp"
#include "TypeNames.hpp"

import Editor.Agent;
import Editor.Agent.Protocol;
import Engine.ACS;
import Engine.Assets;
import Engine.Assets.Database;
import Engine.Assets.System;
import Engine.Assets.Type;
import Engine.Common;
import Engine.Core;
import Engine.Diagnostics;
import Engine.Graphics.Components;
import Engine.Graphics.Types;
import Engine.Reflect;
import std;

using namespace hg::editor::agent;
using namespace hg::engine;
using namespace hg;

namespace {
	void addReference(
		ref<Vector<Reference>> out_,
		const StringView from_,
		ref<const Guid> to_,
		const StringView via_
	);

	void addValue(
		ref<Vector<Reference>> out_,
		const StringView from_,
		ref<const graphics::material::MaterialNamedValue> value_
	);
}

Result<LoadedContent, diag::Diagnostic> hg::editor::agent::readLoadedContent() {

	auto scene = readScene();
	if (not scene.has_value()) {
		return diag::Diagnostic::error(codes::agt("not-run"), "the editor has no scene to read");
	}

	const auto assetModule = Assets::get();
	if (not assetModule.has_value()) {
		return diag::Diagnostic::error(codes::agt("not-run"), "the editor has no asset registry");
	}

	auto content = LoadedContent { std::move(*scene), {} };
	assetModule->getRegistry()->findAssetsByPath(assets::AssetPath {}, { .recursive = true }, content.assets);
	return content;
}

bool hg::editor::agent::referencesOfAsset(
	const ptr<assets::Asset> asset_,
	ref<const SceneScope> scene_,
	ref<Vector<Reference>> out_
) {

	const auto from = encodeGuid4228(asset_->getAssetGuid());

	if (const auto material = Cast<assets::GraphicsMaterial>(asset_); material != nullptr) {
		addReference(out_, from, material->prototype(), "prototype");
		addReference(out_, from, material->parent(), "parent");
		for (const auto& value : material->overrides()) {
			addValue(out_, from, value);
		}
		for (const auto& param : material->_params) {
			if (param.value.is<AssetGuid>()) {
				addReference(out_, from, param.value.as<AssetGuid>(), "parameter");
			}
		}
		return true;
	}

	if (const auto prototype = Cast<assets::GraphicsMaterialPrototype>(asset_); prototype != nullptr) {
		for (const auto& effect : prototype->_effects) {
			addReference(out_, from, effect, "effect");
		}
		for (const auto& param : prototype->_params) {
			if (param.defaultValue.is<AssetGuid>()) {
				addReference(out_, from, param.defaultValue.as<AssetGuid>(), "parameter default");
			}
		}
		for (const auto& input : prototype->inputs()) {
			addValue(out_, from, { input.label, input.fallback });
		}
		for (const auto& set : prototype->staticSets()) {
			for (const auto& value : set.values) {
				addValue(out_, from, value);
			}
		}
		return true;
	}

	if (const auto mesh = Cast<assets::StaticGeometry>(asset_); mesh != nullptr) {
		for (const auto& material : mesh->getMeshMaterials()) {
			addReference(out_, from, material, "material");
		}
		return true;
	}

	if (Cast<assets::LevelAsset>(asset_) != nullptr) {
		// The level data is a storage url, so the references are read from the loaded level.
		for (const auto level : scene_.levels) {
			if (level->assetGuid() != asset_->getAssetGuid()) {
				continue;
			}

			for (const auto actor : level->getActors()) {
				for (const auto component : actor->getComponents()) {
					auto references = Vector<Reference> {};
					static_cast<void>(referencesOfComponent(component, references));
					for (auto& reference : references) {
						out_.push_back({
							from,
							std::move(reference.to),
							std::format("{} of component {}", reference.via, reference.from)
						});
					}
				}
			}
		}
		return true;
	}

	return false;
}

bool hg::editor::agent::referencesOfComponent(
	const ptr<HierarchyComponent> component_,
	ref<Vector<Reference>> out_
) {

	const auto from = encodeGuid4228(component_->guid());

	if (const auto geometry = Cast<StaticGeometryComponent>(component_); geometry != nullptr) {
		if (const auto& mesh = geometry->getStaticGeometry(); mesh.isValid()) {
			addReference(out_, from, mesh.getAssetGuid(), "static geometry");
		}
		for (const auto& material : geometry->getInstanceMaterials()) {
			if (material.has_value()) {
				addReference(out_, from, material->getAssetGuid(), "instance material");
			}
		}
		return true;
	}

	if (const auto skybox = Cast<SkyboxComponent>(component_); skybox != nullptr) {
		if (const auto& mesh = skybox->getSkyboxGeometry(); mesh.isValid()) {
			addReference(out_, from, mesh.getAssetGuid(), "skybox geometry");
		}
		if (const auto& material = skybox->getSkyboxMaterial(); material.isValid()) {
			addReference(out_, from, material.getAssetGuid(), "skybox material");
		}
		return true;
	}

	return false;
}

void hg::editor::agent::writeReferences(
	ref<CommandOutput> out_,
	Vector<Reference> references_,
	ref<const Vector<String>> notes_,
	const StringView after_,
	const u32 limit_
) {

	std::ranges::sort(references_, {}, [](ref<const Reference> entry_) {
		return std::tie(entry_.from, entry_.to, entry_.via);
	});

	// One object can refer to several others, so the cursor is the row and not the id alone.
	auto keys = Vector<String> {};
	for (auto i = 0uLL, nth = 0uLL; i < references_.size(); ++i) {
		const auto& [from, to, via] = references_[i];
		const auto repeated = i > 0uLL && std::tie(from, to, via) ==
			std::tie(references_[i - 1uLL].from, references_[i - 1uLL].to, references_[i - 1uLL].via);
		nth = repeated ? nth + 1uLL : 0uLL;
		// A blank, not '#', keeps the keys ascending when one label starts another.
		keys.push_back(std::format("{} {} {} {:06}", from, to, via, nth));
	}
	const auto page = pageAfter(keys, after_, limit_);

	out_.setColumns({ "from", "to", "via" });
	for (auto i = page.begin; i < page.end; ++i) {
		out_.addRow({ references_[i].from, references_[i].to, references_[i].via });
	}
	for (const auto& note : notes_) {
		out_.addRow({ "-", "note", note });
	}
	if (page.hasMore) {
		out_.setNext(keys[page.end - 1uLL]);
	}
}

/**/

namespace {
	void addReference(
		ref<Vector<Reference>> out_,
		const StringView from_,
		ref<const Guid> to_,
		const StringView via_
	) {

		if (not to_) {
			return;
		}

		out_.push_back({ String { from_ }, encodeGuid4228(to_), String { via_ } });
	}

	void addValue(
		ref<Vector<Reference>> out_,
		const StringView from_,
		ref<const graphics::material::MaterialNamedValue> value_
	) {

		if (value_.value.is<Guid>()) {
			addReference(out_, from_, value_.value.as<Guid>(), StringView { value_.label.data(), value_.label.size() });
		}
	}
}
