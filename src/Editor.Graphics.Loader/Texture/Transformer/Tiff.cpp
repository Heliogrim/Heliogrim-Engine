#include "Tiff.hpp"

#include <Engine.Common/__macro.hpp>
#include <Engine.Common/String/Utf8String.hpp>

import Engine.Asserts;
import Engine.Assets;
import Engine.Assets.System;
import Engine.Assets.Type;
import Engine.Common;
import Engine.Core;
import Engine.Logging;
import Engine.Reflect;

using namespace ::hg::editor::graphics::loader;
using namespace ::hg;

EditorTiffTextureTransformer::EditorTiffTextureTransformer() noexcept = default;

EditorTiffTextureTransformer::~EditorTiffTextureTransformer() noexcept = default;

bool EditorTiffTextureTransformer::canUse(nmpt<const engine::assets::TextureAsset> asset_) const noexcept {

	const auto registry = engine::Assets::get()->getRegistry();
	const auto asset = registry->findAssetByGuid(asset_->baseImage());

	if (asset == None) {
		return false;
	}

	/**/

	const auto* const image = Cast<engine::assets::ImageAsset>(asset.value().get());
	if (image == nullptr) {
		return false;
	}

	/**/

	for (const auto& source : image->sources()) {
		const auto name = source.path().name();
		if (not name.has_value()) {
			IM_CORE_ERROR("source name is not expressible as UTF-8");
			return false;
		}

		// /^(.+)\.(ti(f){1,2})$/gi
		if (name->ends_with(u8".tif")) {
			return true;
		}

		if (name->ends_with(u8".tiff")) {
			return true;
		}
	}

	/**/

	return false;
}

EditorTiffTextureTransformer::loader_traits::response::type EditorTiffTextureTransformer::operator()(
	mref<loader_traits::request::type> request_,
	mref<loader_traits::request::options> options_,
	cref<next_type> next_
) const {
	::hg::todo_panic();
}

EditorTiffTextureTransformer::loader_traits::stream_response::type EditorTiffTextureTransformer::operator()(
	mref<loader_traits::stream_request::type> request_,
	mref<loader_traits::stream_request::options> options_,
	cref<next_type> next_
) const {
	::hg::todo_panic();
}
