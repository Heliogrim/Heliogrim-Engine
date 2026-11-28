#pragma once

#include <Engine.Common/Sal.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Assets;
import Engine.Assets.System;
import Engine.Common;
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
}
