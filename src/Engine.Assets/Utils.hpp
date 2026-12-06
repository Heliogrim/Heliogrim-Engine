#pragma once

#include <Engine.Common/Sal.hpp>

#include "AssetName.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::assets {
	class Asset;
	class IAssetRegistry;
	class AssetRegistryError;
}

namespace hg::engine::assets {
	/**
	 * Inserts the asset, renaming to `<base> (N)` with the lowest free N >= 1 on a recoverable name collision.
	 *
	 * Precondition: `asset_` is uniquely held by the caller, as `rename` mutates it in place.
	 *
	 * @returns the inserted (possibly renamed) asset; hard failures are returned unchanged.
	 */
	[[nodiscard]] Result<Arci<Asset>, AssetRegistryError> insertRenamed(
		_In_ ref<IAssetRegistry> registry_,
		_In_ mref<Arci<Asset>> asset_
	);

	[[nodiscard]] Arci<Asset> rename(_In_ mref<Arci<Asset>> asset_, _In_ mref<AssetName> newName_);
}
