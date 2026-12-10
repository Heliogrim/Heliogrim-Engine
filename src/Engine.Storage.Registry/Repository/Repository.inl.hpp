#pragma once

#include "../IStorage.hpp"
#include "../Url/StorageUrl.hpp"

#include <Engine.Common/__macro.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Filesystem;
import Engine.Logging;
#endif

namespace hg::engine::storage::system {
	/** Storage key: the UTF-8 bytes of the path; `None` for paths that are not valid UTF-8 (defined in Repository.cpp). */
	[[nodiscard]] Opt<String> storageKey(ref<const hg::fs::Path> path_);

	template <typename UrlType_>
	[[nodiscard]] constexpr decltype(auto) inlineHasStorage(const auto& storages_, cref<StorageUrl> url_) {
		return url_.is<UrlType_>() && storages_.contains(url_.as<UrlType_>().guid());
	}

	template <typename UrlType_>
	[[nodiscard]] constexpr decltype(auto) inlineGetStorageByUrl(const auto& storages_, cref<StorageUrl> url_) {
		if (not url_.is<UrlType_>()) {
			return Arci<IStorage> {};
		}

		const auto it = storages_.find(url_.as<UrlType_>().guid());
		return it != storages_.end() ? it->second.template into<IStorage>() : Arci<IStorage> {};
	}

	[[nodiscard]] constexpr decltype(auto) inlineRemoveStorage(auto& storages_, mref<nmpt<IStorage>> storage_) {
		const auto vecIt = std::ranges::find(
			storages_.values(),
			storage_.get(),
			[](const auto& pair_) {
				return pair_.second.get();
			}
		);
		return vecIt != storages_.values().end() && storages_.erase(vecIt->first);
	}
}
