#pragma once

#include <Engine.Serialization/Access/__fwd.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Assets;
import Engine.Common;
import Engine.Reflect;
import Engine.Serialization;
#endif

namespace hg::engine::assets {
	class Asset :
		public InheritBase<Asset>,
		public ArcFromThis<Asset> {
	public:
		template <typename>
		friend class ::hg::engine::serialization::DataLayout;

		ACCESS_LAYOUT
		ACCESS_STRUCTURE

	protected:
		Asset(
			mref<AssetGuid> guid_,
			ref<const AssetTypeId> type_,
			mref<StringView> name_,
			mref<AssetReferenceUrl> storageUrl_,
			mref<AssetUrl> vfsUrl_
		);

	public:
		/**
		 * Destructor
		 *
		 * @author Julius
		 * @date 09.01.2021
		 */
		constexpr ~Asset() noexcept override = default;

	protected:
		/**
		 * Guid
		 */
		AssetGuid _guid;

	public:
		/**
		 * Gets the unique identifier
		 *
		 * @author Julius
		 * @date 09.01.2021
		 *
		 * @returns The unique identifier.
		 */
		[[nodiscard]] AssetGuid getAssetGuid() const noexcept;

	protected:
		/**
		 * Type Identifier
		 */
		AssetTypeId _type;

	public:
		/**
		 * Gets type identifier
		 *
		 * @author Julius
		 * @date 03.10.2021
		 *
		 * @returns The type identifier.
		 */
		[[nodiscard]] AssetTypeId getTypeId() const noexcept;

	protected:
		/**
		 * Asset Name
		 */
		AssetName _assetName;

	public:
		[[nodiscard]] ref<const AssetName> getAssetName() const noexcept;

		void setAssetName(mref<AssetName> assetName_);

	protected:
		bool _unknownData = false;

	public:
		/* Set when a load met data this build does not understand; such an asset must not be saved back. */
		[[nodiscard]] bool carriesUnknownData() const noexcept;

		void markUnknownData() noexcept;

	protected:
		// Note: The storage sub-system maps specific urls to the corresponding repository of a provider ( storage object only ).
		// Note: The asset registry uses one in-memory table to hold the Arci<...> of the assets, while maintaining
		// Note:	multiple index tables using the asset_guid, asset_type_id and virtual url.

		// The url index is unique: with a default-empty vfs url only one asset can be registered.

		AssetReferenceUrl _assetStorageUrl;
		AssetUrl _assetVfsUrl;

	public:
		[[nodiscard]] ref<const AssetReferenceUrl> getAssetStorageUrl() const noexcept;

		[[nodiscard]] ref<const AssetUrl> getAssetVfsUrl() const noexcept;

		void setAssetStorageUrl(mref<AssetReferenceUrl> assetStorageUrl_);

		void setAssetVfsUrl(mref<AssetUrl> assetVfsUrl_);
	};
}
