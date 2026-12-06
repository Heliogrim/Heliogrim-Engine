#pragma once

#include "../TextureTransformer.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Graphics;
#endif

namespace hg::engine::graphics {
	class Device;
}

namespace hg::engine::graphics::loader::transformer {
	[[nodiscard]] bool isValidKtx20(ref<const resource::Blob> blob_);

	void convertKtx(
		const non_owning_rptr<const assets::TextureAsset> asset_,
		mref<std::pair<ref<storage::StorageSystem>, Arci<storage::IStorage>>> src_,
		const non_owning_rptr<SparseTextureView> dst_,
		cref<sptr<Device>> device_,
		const TextureLoadOptions options_
	);

	extern void convertKtx10Gli(
		const non_owning_rptr<const engine::assets::TextureAsset> asset_,
		mref<std::pair<ref<storage::StorageSystem>, Arci<storage::IStorage>>> src_,
		const non_owning_rptr<SparseTextureView> dst_,
		cref<sptr<Device>> device_,
		const TextureLoadOptions options_
	);

	extern void convertKtx20(
		const non_owning_rptr<const engine::assets::TextureAsset> asset_,
		mref<std::pair<ref<storage::StorageSystem>, Arci<storage::IStorage>>> src_,
		const non_owning_rptr<SparseTextureView> dst_,
		cref<sptr<Device>> device_,
		const TextureLoadOptions options_
	);

	/**/

	void convertKtxPartial(
		const non_owning_rptr<const assets::TextureAsset> asset_,
		mref<std::pair<ref<storage::StorageSystem>, Arci<storage::IStorage>>> src_,
		const non_owning_rptr<SparseTextureView> dst_,
		cref<sptr<Device>> device_,
		const TextureStreamOptions options_
	);

	extern void convertKtx20Partial(
		const non_owning_rptr<const engine::assets::TextureAsset> asset_,
		mref<std::pair<ref<storage::StorageSystem>, Arci<storage::IStorage>>> src_,
		const non_owning_rptr<SparseTextureView> dst_,
		cref<sptr<Device>> device_,
		const TextureStreamOptions options_
	);

	extern void unloadPartialTmp(
		const non_owning_rptr<const engine::assets::TextureAsset> asset_,
		mref<std::pair<ref<storage::StorageSystem>, Arci<storage::IStorage>>> src_,
		const non_owning_rptr<SparseTextureView> dst_,
		cref<sptr<Device>> device_,
		const TextureStreamOptions options_
	);
}
