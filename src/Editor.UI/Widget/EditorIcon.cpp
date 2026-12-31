#include "EditorIcon.hpp"

import Engine.Assets;
import Engine.Assets.System;
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Loader;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import Engine.Resource;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	struct IconEntry {
		StringView id;
		AssetGuid texture;
	};

	/**
	 * Filling a guid swaps the placeholder for the icon; no other change.
	 */
	constexpr auto iconTable = std::array {
		IconEntry { "panel.unknown"sv, invalid_asset_guid },
		IconEntry { "panel.scene-hierarchy"sv, invalid_asset_guid },
		IconEntry { "panel.viewport"sv, invalid_asset_guid },
		IconEntry { "panel.properties"sv, invalid_asset_guid },
		IconEntry { "panel.lock"sv, invalid_asset_guid },
		IconEntry { "panel.more"sv, invalid_asset_guid },
		IconEntry { "panel.add"sv, invalid_asset_guid },
		IconEntry { "panel.actor"sv, invalid_asset_guid },
		IconEntry { "panel.assets"sv, invalid_asset_guid },
		IconEntry { "tab.close"sv, invalid_asset_guid },
		IconEntry { "header.search"sv, invalid_asset_guid },
		IconEntry { "kit.info"sv, invalid_asset_guid },
		IconEntry { "kit.warn"sv, invalid_asset_guid },
		IconEntry { "kit.code"sv, invalid_asset_guid },
		IconEntry { "kit.link"sv, invalid_asset_guid },
		IconEntry { "kit.external"sv, invalid_asset_guid },
		IconEntry { "menu.open"sv, invalid_asset_guid },
		IconEntry { "menu.open-window"sv, invalid_asset_guid },
		IconEntry { "menu.rename"sv, invalid_asset_guid },
		IconEntry { "menu.duplicate"sv, invalid_asset_guid },
		IconEntry { "menu.references"sv, invalid_asset_guid },
		IconEntry { "menu.material"sv, invalid_asset_guid },
		IconEntry { "menu.delete"sv, invalid_asset_guid }
	};
}

sptr<Widget> editor::ui::makeIcon(const StringView id_, const StringView component_, ref<const Widget> host_) {
	const auto placeholder = [&]() -> sptr<Widget> {
		auto surface = make_sptr<uikit::Surface>();
		surface->component = String { component_ };
		surface->stateHost = &host_;

		return surface;
	};

	const auto entry = std::ranges::find(iconTable, id_, &IconEntry::id);
	if (entry == iconTable.end() || not static_cast<bool>(entry->texture)) {
		return placeholder();
	}

	const auto asset = engine::Assets::get()->getRegistry()->findAssetByGuid(entry->texture);
	if (asset == None) {
		return placeholder();
	}

	auto texture = Cast<engine::assets::TextureAsset>(asset->get());
	if (texture == nullptr) {
		return placeholder();
	}

	// shortcut: the real-icon tint path has no test while every guid is null, add one once guids land (#500).
	auto image = make_sptr<uikit::Image>(ReflowClassList { component_ }, nullptr);
	image->stateHost = host_.weak_from_this();

	// shortcut: synchronous load per build, upgrade when icons get real guids
	image->setResource(
		engine::ResourceManager::get()->loader().loadImmediately<
			engine::assets::TextureAsset, engine::graphics::TextureResource
		>(::hg::move(texture))
	);

	return image;
}
