#include "Utils.hpp"

import Engine.Asserts;
import Engine.Assets.System;
import Engine.Assets.Type;

using namespace hg::engine::assets;
using namespace hg;

Result<Arci<Asset>, AssetRegistryError> engine::assets::insertRenamed(ref<IAssetRegistry> registry_, mref<Arci<Asset>> asset_) {
	const auto base = asset_->getAssetName();

	// shortcut: bounded retries, termination relies on the url index being the only non-guid unique index, drop when name collisions are reported per index
	constexpr auto maxAttempts = 1024uLL;
	Opt<AssetRegistryError> last = None;

	for (auto retry = 0uLL; retry < maxAttempts; ++retry) {
		if (retry > 0uLL) {
			// The registry only holds its own reference after a failed insert, so ours is unique again.
			asset_ = rename(::hg::move(asset_), std::format("{} ({})", base, retry));
		}

		auto result = registry_.insertOrFail({ clone(asset_) });
		if (result.has_value()) {
			return Expected<Arci<Asset>> { ::hg::move(asset_) };
		}

		if (not result.error().is<system::IndexSoftFailure>()) {
			return Unexpected<AssetRegistryError> { ::hg::move(result).error() };
		}

		last = Some(::hg::move(result).error());
	}

	return Unexpected<AssetRegistryError> { ::hg::move(last).value() };
}

Arci<Asset> engine::assets::rename(mref<Arci<Asset>> asset_, mref<AssetName> newName_) {
	::hg::assertd(asset_.ref_unique());

	asset_->setAssetName(clone(newName_));

	auto next_vfs_url = asset_->getAssetVfsUrl();
	next_vfs_url.setAssetName(::hg::move(newName_));
	asset_->setAssetVfsUrl(::hg::move(next_vfs_url));

	return ::hg::move(asset_);
}
