#pragma once

#include <Engine.Common/Sal.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Assets;
import Engine.Assets.System;
import Engine.Assets.Type;
import Engine.Common;
import Engine.Level;
#endif

namespace hg::editor::boot {
	extern void initEditorUniverse();

	extern void initPrimaryUniverse();

	/**
	 * Registers the asset first, then runs the save; a failed save unregisters it again.
	 *
	 * @returns true if the asset is registered and saved.
	 */
	extern bool registerThenSave(
		_In_ ref<engine::assets::IAssetRegistry> registry_,
		_In_ mref<Arci<engine::assets::Asset>> asset_,
		_In_ FnRef<bool()> save_
	);

	/**
	 * Saves the level into its level data archive; refuses (false) before touching any module if the asset may not be stored.
	 */
	extern bool wantedSave(_In_ ref<const engine::core::Level> level_, _In_ ref<const engine::assets::LevelAsset> levelAsset_);
}
