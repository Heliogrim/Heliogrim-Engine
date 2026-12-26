#include "AssetRegistryBrowserProvider.hpp"

#include <cassert>

#include "AssetBrowserFilter.hpp"
#include "AssetBrowserFilterEntry.hpp"

import Engine.Assets.System;
import Engine.Assets.Type;
import std;

using namespace hg::editor::ui::service;
using namespace hg;

AssetRegistryBrowserProvider::AssetRegistryBrowserProvider(
	nmpt<engine::assets::IAssetRegistry> registry_
) noexcept :
	_registry(registry_) {}

AssetRegistryBrowserProvider::~AssetRegistryBrowserProvider() = default;

std::ranges::subrange<AssetRegistryBrowserProvider::data_list_type::iterator> AssetRegistryBrowserProvider::filterByTypeAndTag(
	std::ranges::subrange<data_list_type::iterator> range_,
	std::span<const AssetBrowserFilterEntry> filters_
) const {
	const auto removed = std::ranges::remove_if(
		range_,
		[filters_](nmpt<engine::assets::Asset> entry_) {
			return not
				std::ranges::any_of(
					filters_,
					[&entry_](ref<const AssetBrowserFilterEntry> filter_) {
						if (not std::ranges::contains(filter_.types, entry_->getTypeId())) {
							return false;
						}
						// TODO: Check asset tags
						return true;
					}
				);
		}
	);
	return std::ranges::subrange { range_.begin(), removed.begin() };
}

void AssetRegistryBrowserProvider::mapAssetsToEntries(
	ref<const data_list_type::iterator> begin_,
	ref<const data_list_type::iterator> end_,
	ref<Vector<AssetBrowserEntry>> entries_
) const {

	assert(begin_ <= end_);

	for (auto it = begin_; it != end_; ++it) {

		entries_.emplace_back(
			AssetBrowserEntryType::eAsset,
			engine::assets::AssetUrl { (*it)->getAssetVfsUrl() },
			(*it)->getAssetGuid()
		);
	}
}

bool AssetRegistryBrowserProvider::effects(ref<const AssetBrowserFilter> filter_) const {
	return true;
}

bool AssetRegistryBrowserProvider::fetchItems(ref<const AssetBrowserFilter> filter_, ref<Vector<AssetBrowserEntry>> entries_) const {

	// Finds only assets whose url matches the path exactly.
	auto assetList = data_list_type {};
	_registry->findAssetsByPath(
		engine::assets::AssetPath { filter_.url.path() },
		assetList
	);

	auto range = std::ranges::subrange { assetList };
	if (not
		filter_.typeAndTag.empty()
	) {
		range = filterByTypeAndTag(range, filter_.typeAndTag);
	}

	/* Map assets to browser entries */

	mapAssetsToEntries(range.begin(), range.end(), entries_);
	return true;
}

bool AssetRegistryBrowserProvider::fetchDirectories(
	ref<const AssetBrowserFilter> filter_,
	ref<Vector<AssetBrowserEntry>> directories_
) const {

	auto indexedPaths = Vector<engine::assets::AssetPath> {};
	static_cast<ptr<engine::assets::AssetRegistry>>(_registry.get())->getIndexedPaths(indexedPaths);

	const auto exists = [&directories_](ref<const engine::assets::AssetPath> path_) -> bool {
		return std::ranges::any_of(
			directories_,
			[&path_](const AssetBrowserEntry& entry_) {
				return entry_.url.getAssetPath() == path_;
			}
		);
	};

	const auto base = engine::assets::AssetPath { filter_.url.path() };
	for (const auto& entry : indexedPaths) {

		if (not
			entry.contains(base)
		) {
			continue;
		}

		auto asFsPath = fs::Path { String { entry.asByteSpan().data(), entry.asByteSpan().size() } }.normalized();
		while (asFsPath.parentPath() != filter_.url.path() && asFsPath.native().size() > filter_.url.path().native().size()) {
			// A root path is its own parent; stop there or the loop never ends.
			auto next = asFsPath.parentPath();
			if (next == asFsPath) {
				break;
			}

			asFsPath = ::hg::move(next);
		}

		auto candidate = engine::assets::AssetPath { asFsPath };
		if (asFsPath.parentPath() == filter_.url.path() && not
			exists(candidate)
		) {
			directories_.emplace_back(
				AssetBrowserEntryType::eDirectory,
				engine::assets::AssetUrl { ::hg::move(candidate), engine::assets::AssetName {} }
			);
		}
	}

	return true;
}
